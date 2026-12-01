#include "app_mqtt.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_state.h"
#include "app_web.h"
#include "app_wifi.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mqtt_client.h"

static const char *TAG = "app_mqtt";

#define TOPIC_MAX_LEN 128

static esp_mqtt_client_handle_t s_client;
static volatile bool s_connected;
static char s_client_id[24];
static char s_topic_env[TOPIC_MAX_LEN];
static char s_topic_set[TOPIC_MAX_LEN];
static char s_topic_ack[TOPIC_MAX_LEN];
static char s_topic_status[TOPIC_MAX_LEN];

static void publish_env(void)
{
    if (!s_connected || s_client == NULL) {
        return;
    }
    char *json = app_web_build_env_json();
    if (json == NULL) {
        return;
    }
    esp_mqtt_client_publish(s_client, s_topic_env, json, 0, 0, 1);
    free(json);
}

static void publish_ack(bool ok, const char *error)
{
    if (!s_connected || s_client == NULL) {
        return;
    }
    char *json = app_web_build_ack_json(ok, error);
    if (json == NULL) {
        return;
    }
    esp_mqtt_client_publish(s_client, s_topic_ack, json, 0, 1, 0);
    free(json);
}

/*
 * 阈值下发载荷兼容两种写法：{"th":{...}} 或直接平铺四个字段，
 * 与浏览器 localStorage 的本地副本结构一致。
 */
static void handle_set(const char *data, int len)
{
    cJSON *root = cJSON_ParseWithLength(data, (size_t)len);
    if (root == NULL) {
        ESP_LOGW(TAG, "threshold payload is not valid json");
        publish_ack(false, "invalid_json");
        return;
    }

    const cJSON *th = cJSON_GetObjectItemCaseSensitive(root, "th");
    const cJSON *src = cJSON_IsObject(th) ? th : root;
    const cJSON *t_min = cJSON_GetObjectItemCaseSensitive(src, "t_min");
    const cJSON *t_max = cJSON_GetObjectItemCaseSensitive(src, "t_max");
    const cJSON *h_min = cJSON_GetObjectItemCaseSensitive(src, "h_min");
    const cJSON *h_max = cJSON_GetObjectItemCaseSensitive(src, "h_max");

    if (!cJSON_IsNumber(t_min) || !cJSON_IsNumber(t_max) || !cJSON_IsNumber(h_min) ||
        !cJSON_IsNumber(h_max)) {
        cJSON_Delete(root);
        publish_ack(false, "invalid_threshold");
        return;
    }

    const int values[4] = {t_min->valueint, t_max->valueint, h_min->valueint, h_max->valueint};
    for (int i = 0; i < 4; i++) {
        if (values[i] < 0 || values[i] > 100) {
            cJSON_Delete(root);
            publish_ack(false, "invalid_threshold");
            return;
        }
    }

    app_threshold_t next = {
        .t_min = (uint8_t)values[0],
        .t_max = (uint8_t)values[1],
        .h_min = (uint8_t)values[2],
        .h_max = (uint8_t)values[3],
    };
    esp_err_t err = app_web_threshold_set(&next);
    cJSON_Delete(root);

    if (err == ESP_OK) {
        ESP_LOGI(TAG, "threshold updated via mqtt: %u~%u C, %u~%u %%", next.t_min, next.t_max,
                 next.h_min, next.h_max);
        publish_ack(true, NULL);
        publish_env();
    } else {
        ESP_LOGW(TAG, "threshold save failed: %s", esp_err_to_name(err));
        publish_ack(false, "save_failed");
    }
}

static void mqtt_event_handler(void *args, esp_event_base_t base, int32_t event_id,
                               void *event_data)
{
    (void)args;
    (void)base;
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_CONNECTED:
            s_connected = true;
            ESP_LOGI(TAG, "connected to %s", CONFIG_APP_MQTT_URI);
            esp_mqtt_client_publish(event->client, s_topic_status, "online", 0, 1, 1);
            esp_mqtt_client_subscribe(event->client, s_topic_set, 1);
            publish_env();
            break;

        case MQTT_EVENT_DISCONNECTED:
            s_connected = false;
            ESP_LOGW(TAG, "disconnected, auto reconnect enabled");
            break;

        case MQTT_EVENT_DATA:
            if (event->topic_len == (int)strlen(s_topic_set) &&
                memcmp(event->topic, s_topic_set, (size_t)event->topic_len) == 0) {
                handle_set(event->data, event->data_len);
            }
            break;

        case MQTT_EVENT_ERROR:
            if (event->error_handle != NULL) {
                ESP_LOGE(TAG, "mqtt error type=%d", event->error_handle->error_type);
            }
            break;

        default:
            break;
    }
}

static esp_err_t start_client(void)
{
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = CONFIG_APP_MQTT_URI,
        .broker.verification.crt_bundle_attach = esp_crt_bundle_attach,
        .credentials.client_id = s_client_id,
        .credentials.username = CONFIG_APP_MQTT_USERNAME,
        .credentials.authentication.password = CONFIG_APP_MQTT_PASSWORD,
        .session.keepalive = CONFIG_APP_MQTT_KEEPALIVE,
        .session.last_will.topic = s_topic_status,
        .session.last_will.msg = "offline",
        .session.last_will.msg_len = 7,
        .session.last_will.qos = 1,
        .session.last_will.retain = 1,
        .network.reconnect_timeout_ms = 5000,
        .buffer.size = 1024,
        .buffer.out_size = 1536,
    };

    s_client = esp_mqtt_client_init(&cfg);
    if (s_client == NULL) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID,
                                                   mqtt_event_handler, NULL);
    if (err == ESP_OK) {
        err = esp_mqtt_client_start(s_client);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "client start failed: %s", esp_err_to_name(err));
        esp_mqtt_client_destroy(s_client);
        s_client = NULL;
    }
    return err;
}

esp_err_t app_mqtt_init(const char *device_id)
{
    if (device_id == NULL || device_id[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }

    snprintf(s_client_id, sizeof(s_client_id), "espclock-%s", device_id);
    snprintf(s_topic_env, sizeof(s_topic_env), "%s/%s/env", CONFIG_APP_MQTT_TOPIC_PREFIX,
             device_id);
    snprintf(s_topic_set, sizeof(s_topic_set), "%s/%s/threshold/set",
             CONFIG_APP_MQTT_TOPIC_PREFIX, device_id);
    snprintf(s_topic_ack, sizeof(s_topic_ack), "%s/%s/ack", CONFIG_APP_MQTT_TOPIC_PREFIX,
             device_id);
    snprintf(s_topic_status, sizeof(s_topic_status), "%s/%s/status",
             CONFIG_APP_MQTT_TOPIC_PREFIX, device_id);

    ESP_LOGI(TAG, "mqtt ready: %s client=%s topic=%s", CONFIG_APP_MQTT_URI, s_client_id,
             s_topic_env);
    return ESP_OK;
}

void app_mqtt_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(CONFIG_APP_MQTT_PUBLISH_MS);
    bool started = false;

    for (;;) {
        if (!started) {
            app_time_info_t tm;
            app_state_get_time(&tm);
            /* TLS 证书校验依赖正确时间，必须等 SNTP 校时成功后再连 */
            if (app_wifi_is_connected() && tm.rtc_valid) {
                if (start_client() == ESP_OK) {
                    started = true;
                }
            }
        }

        if (started && s_connected) {
            publish_env();
        }

        vTaskDelayUntil(&last_wake, period);
    }
}
