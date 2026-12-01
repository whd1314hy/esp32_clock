#include "app_web.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_state.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "app_web";

#define NVS_NAMESPACE "app_cfg"
#define MAX_TEXT_FRAME 512

/* 阈值默认值与允许范围，与 DHT11 有效量程一致 */
#define TH_T_MIN_DEFAULT 18
#define TH_T_MAX_DEFAULT 28
#define TH_H_MIN_DEFAULT 40
#define TH_H_MAX_DEFAULT 65
#define TH_T_LIMIT_MIN 0
#define TH_T_LIMIT_MAX 50
#define TH_H_LIMIT_MIN 20
#define TH_H_LIMIT_MAX 90

/* 内嵌的单文件页面（由 CMakeLists 的 EMBED_FILES 生成） */
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[] asm("_binary_index_html_end");

static httpd_handle_t s_server;
static SemaphoreHandle_t s_lock;
static int s_hello_fds[CONFIG_APP_WEB_MAX_CLIENTS];
static app_threshold_t s_th;
static char s_device_id[8] = "ESP32S3";

static bool threshold_valid(const app_threshold_t *t)
{
    if (t == NULL) {
        return false;
    }
    if (t->t_max > TH_T_LIMIT_MAX || t->t_min >= t->t_max) {
        return false;
    }
    if (t->h_min < TH_H_LIMIT_MIN || t->h_max > TH_H_LIMIT_MAX || t->h_min >= t->h_max) {
        return false;
    }
    return true;
}

static void threshold_defaults(app_threshold_t *t)
{
    t->t_min = TH_T_MIN_DEFAULT;
    t->t_max = TH_T_MAX_DEFAULT;
    t->h_min = TH_H_MIN_DEFAULT;
    t->h_max = TH_H_MAX_DEFAULT;
}

static void load_threshold(void)
{
    threshold_defaults(&s_th);

    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }

    uint8_t value = 0;
    if (nvs_get_u8(handle, "t_min", &value) == ESP_OK) {
        s_th.t_min = value;
    }
    if (nvs_get_u8(handle, "t_max", &value) == ESP_OK) {
        s_th.t_max = value;
    }
    if (nvs_get_u8(handle, "h_min", &value) == ESP_OK) {
        s_th.h_min = value;
    }
    if (nvs_get_u8(handle, "h_max", &value) == ESP_OK) {
        s_th.h_max = value;
    }
    nvs_close(handle);

    if (!threshold_valid(&s_th)) {
        ESP_LOGW(TAG, "stored threshold invalid, fallback to defaults");
        threshold_defaults(&s_th);
    }
    ESP_LOGI(TAG, "threshold %u~%u C, %u~%u %%", s_th.t_min, s_th.t_max, s_th.h_min,
             s_th.h_max);
}

esp_err_t app_web_threshold_get(app_threshold_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_th;
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t app_web_threshold_set(const app_threshold_t *in)
{
    if (!threshold_valid(in)) {
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(handle, "t_min", in->t_min);
    if (err == ESP_OK) {
        err = nvs_set_u8(handle, "t_max", in->t_max);
    }
    if (err == ESP_OK) {
        err = nvs_set_u8(handle, "h_min", in->h_min);
    }
    if (err == ESP_OK) {
        err = nvs_set_u8(handle, "h_max", in->h_max);
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "save threshold failed: %s", esp_err_to_name(err));
        return err;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_th = *in;
    xSemaphoreGive(s_lock);

    ESP_LOGI(TAG, "threshold updated to %u~%u C, %u~%u %%", in->t_min, in->t_max, in->h_min,
             in->h_max);
    return ESP_OK;
}

const char *app_web_device_id(void)
{
    return s_device_id;
}

static void json_add_threshold(cJSON *root, const app_threshold_t *t)
{
    cJSON *th = cJSON_AddObjectToObject(root, "th");
    if (th == NULL) {
        return;
    }
    cJSON_AddNumberToObject(th, "t_min", t->t_min);
    cJSON_AddNumberToObject(th, "t_max", t->t_max);
    cJSON_AddNumberToObject(th, "h_min", t->h_min);
    cJSON_AddNumberToObject(th, "h_max", t->h_max);
}

static char *build_hello_json(const app_threshold_t *th)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return NULL;
    }
    app_sys_info_t sys;
    app_state_get_sys(&sys);

    cJSON_AddStringToObject(root, "type", "hello");
    cJSON_AddStringToObject(root, "device", s_device_id);
    cJSON_AddStringToObject(root, "fw", esp_app_get_description()->version);
    cJSON_AddNumberToObject(root, "uptime", sys.uptime_s);
    json_add_threshold(root, th);

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return json;
}

static char *build_env_json(const app_threshold_t *th)
{
    app_env_info_t env;
    app_state_get_env(&env);
    app_sys_info_t sys;
    app_state_get_sys(&sys);

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return NULL;
    }
    cJSON_AddStringToObject(root, "type", "env");
    cJSON_AddStringToObject(root, "device", s_device_id);
    cJSON_AddStringToObject(root, "fw", esp_app_get_description()->version);
    cJSON_AddBoolToObject(root, "valid", env.valid);
    if (env.valid) {
        cJSON_AddNumberToObject(root, "temp", env.temp_c);
        cJSON_AddNumberToObject(root, "hum", env.humidity);
    }
    cJSON_AddNumberToObject(root, "uptime", sys.uptime_s);
    json_add_threshold(root, th);

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return json;
}

static char *build_ack_json(bool ok, const char *error, const app_threshold_t *th)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return NULL;
    }
    cJSON_AddStringToObject(root, "type", "ack");
    cJSON_AddBoolToObject(root, "ok", ok);
    if (!ok && error != NULL) {
        cJSON_AddStringToObject(root, "err", error);
    }
    json_add_threshold(root, th);

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return json;
}

char *app_web_build_env_json(void)
{
    app_threshold_t th;
    app_web_threshold_get(&th);
    return build_env_json(&th);
}

char *app_web_build_ack_json(bool ok, const char *error)
{
    app_threshold_t th;
    app_web_threshold_get(&th);
    return build_ack_json(ok, error, &th);
}

static esp_err_t send_text_sync(httpd_req_t *req, const char *json)
{
    httpd_ws_frame_t frame = {
        .type = HTTPD_WS_TYPE_TEXT,
        .payload = (uint8_t *)json,
        .len = strlen(json),
    };
    return httpd_ws_send_frame(req, &frame);
}

static esp_err_t send_text_async(int fd, const char *json)
{
    httpd_ws_frame_t frame = {
        .type = HTTPD_WS_TYPE_TEXT,
        .payload = (uint8_t *)json,
        .len = strlen(json),
    };
    return httpd_ws_send_frame_async(s_server, fd, &frame);
}

static bool hello_fd_seen(int fd)
{
    for (int i = 0; i < CONFIG_APP_WEB_MAX_CLIENTS; i++) {
        if (s_hello_fds[i] == fd) {
            return true;
        }
    }
    return false;
}

static void hello_fd_mark(int fd)
{
    for (int i = 0; i < CONFIG_APP_WEB_MAX_CLIENTS; i++) {
        if (s_hello_fds[i] == fd) {
            return;
        }
    }
    for (int i = 0; i < CONFIG_APP_WEB_MAX_CLIENTS; i++) {
        if (s_hello_fds[i] < 0) {
            s_hello_fds[i] = fd;
            return;
        }
    }
    s_hello_fds[0] = fd;
}

static void hello_fd_prune(const int *fds, size_t count)
{
    for (int i = 0; i < CONFIG_APP_WEB_MAX_CLIENTS; i++) {
        if (s_hello_fds[i] < 0) {
            continue;
        }
        bool alive = false;
        for (size_t j = 0; j < count; j++) {
            if (fds[j] == s_hello_fds[i]) {
                alive = true;
                break;
            }
        }
        if (!alive) {
            s_hello_fds[i] = -1;
        }
    }
}

/*
 * IDF 6.x 在 WebSocket 握手时直接回 101，不调用 URI handler，
 * 因此不能依赖握手回调登记客户端；这里每轮遍历服务端会话列表。
 */
static void broadcast_json(const char *json)
{
    if (s_server == NULL || json == NULL) {
        return;
    }

    int fds[CONFIG_APP_WEB_MAX_CLIENTS + 3];
    size_t count = sizeof(fds) / sizeof(fds[0]);
    if (httpd_get_client_list(s_server, &count, fds) != ESP_OK) {
        return;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    hello_fd_prune(fds, count);
    int sent = 0;
    for (size_t i = 0; i < count && sent < CONFIG_APP_WEB_MAX_CLIENTS; i++) {
        int fd = fds[i];
        if (httpd_ws_get_fd_info(s_server, fd) != HTTPD_WS_CLIENT_WEBSOCKET) {
            continue;
        }
        sent++;
        if (!hello_fd_seen(fd)) {
            char *hello = build_hello_json(&s_th);
            if (hello != NULL) {
                send_text_async(fd, hello);
                free(hello);
            }
            hello_fd_mark(fd);
            ESP_LOGI(TAG, "ws client ready, fd=%d", fd);
        }
        send_text_async(fd, json);
    }
    xSemaphoreGive(s_lock);
}

static bool parse_threshold(const cJSON *root, app_threshold_t *out)
{
    const cJSON *t_min = cJSON_GetObjectItemCaseSensitive(root, "t_min");
    const cJSON *t_max = cJSON_GetObjectItemCaseSensitive(root, "t_max");
    const cJSON *h_min = cJSON_GetObjectItemCaseSensitive(root, "h_min");
    const cJSON *h_max = cJSON_GetObjectItemCaseSensitive(root, "h_max");

    if (!cJSON_IsNumber(t_min) || !cJSON_IsNumber(t_max) || !cJSON_IsNumber(h_min) ||
        !cJSON_IsNumber(h_max)) {
        return false;
    }

    const int values[4] = {t_min->valueint, t_max->valueint, h_min->valueint, h_max->valueint};
    for (int i = 0; i < 4; i++) {
        if (values[i] < 0 || values[i] > 100) {
            return false;
        }
    }

    out->t_min = (uint8_t)values[0];
    out->t_max = (uint8_t)values[1];
    out->h_min = (uint8_t)values[2];
    out->h_max = (uint8_t)values[3];
    return true;
}

static void reply_ack(httpd_req_t *req, bool ok, const char *error, const app_threshold_t *th)
{
    char *json = build_ack_json(ok, error, th);
    if (json == NULL) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    send_text_sync(req, json);
    xSemaphoreGive(s_lock);
    free(json);
}

static void handle_text_frame(httpd_req_t *req, const char *data, size_t len)
{
    cJSON *root = cJSON_ParseWithLength(data, len);
    if (root == NULL) {
        return;
    }

    const cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "type");
    if (cJSON_IsString(type) && strcmp(type->valuestring, "set_threshold") == 0) {
        app_threshold_t next;
        app_threshold_t current;
        app_web_threshold_get(&current);
        if (parse_threshold(root, &next) && threshold_valid(&next)) {
            esp_err_t err = app_web_threshold_set(&next);
            reply_ack(req, err == ESP_OK, err == ESP_OK ? NULL : "save_failed", &next);
        } else {
            reply_ack(req, false, "invalid_threshold", &current);
        }
    } else if (cJSON_IsString(type) && strcmp(type->valuestring, "get") == 0) {
        app_threshold_t current;
        app_web_threshold_get(&current);
        char *json = build_env_json(&current);
        if (json != NULL) {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            send_text_sync(req, json);
            xSemaphoreGive(s_lock);
            free(json);
        }
    }

    cJSON_Delete(root);
}

static esp_err_t ws_handler(httpd_req_t *req)
{
    if (req->method == HTTP_GET) {
        /* 握手由 httpd 核心完成，本分支通常不会进入；客户端登记在周期任务中完成 */
        return ESP_OK;
    }

    httpd_ws_frame_t frame = {.type = HTTPD_WS_TYPE_TEXT};
    esp_err_t err = httpd_ws_recv_frame(req, &frame, 0);
    if (err != ESP_OK) {
        return err;
    }
    if (frame.len == 0 || frame.type != HTTPD_WS_TYPE_TEXT) {
        return ESP_OK;
    }
    if (frame.len > MAX_TEXT_FRAME) {
        ESP_LOGW(TAG, "frame too large: %u", (unsigned)frame.len);
        return ESP_ERR_INVALID_SIZE;
    }

    char *buffer = calloc(1, frame.len + 1);
    if (buffer == NULL) {
        return ESP_ERR_NO_MEM;
    }
    frame.payload = (uint8_t *)buffer;
    err = httpd_ws_recv_frame(req, &frame, frame.len);
    if (err == ESP_OK) {
        handle_text_frame(req, buffer, frame.len);
    }
    free(buffer);
    return err;
}

static esp_err_t index_handler(httpd_req_t *req)
{
    size_t len = (size_t)(index_html_end - index_html_start);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *)index_html_start, len);
}

static void make_device_id(void)
{
    uint8_t mac[6] = {0};
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
        snprintf(s_device_id, sizeof(s_device_id), "%02X%02X%02X", mac[3], mac[4], mac[5]);
    }
}

esp_err_t app_web_init(void)
{
    if (s_server != NULL) {
        return ESP_OK;
    }

    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    for (int i = 0; i < CONFIG_APP_WEB_MAX_CLIENTS; i++) {
        s_hello_fds[i] = -1;
    }

    make_device_id();
    load_threshold();

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = CONFIG_APP_WEB_PORT;
    config.max_open_sockets = CONFIG_APP_WEB_MAX_CLIENTS + 3;
    config.lru_purge_enable = true;
    config.stack_size = 8192;
    config.uri_match_fn = httpd_uri_match_wildcard;

    esp_err_t err = httpd_start(&s_server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd start failed: %s", esp_err_to_name(err));
        s_server = NULL;
        return err;
    }

    httpd_uri_t root = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = index_handler,
    };
    httpd_register_uri_handler(s_server, &root);

    httpd_uri_t ws = {
        .uri = "/ws",
        .method = HTTP_GET,
        .handler = ws_handler,
        .is_websocket = true,
        .handle_ws_control_frames = true,
    };
    httpd_register_uri_handler(s_server, &ws);

    ESP_LOGI(TAG, "web ui ready: http://<ip>:%d/  device=%s", CONFIG_APP_WEB_PORT, s_device_id);
    return ESP_OK;
}

void app_web_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(CONFIG_APP_WEB_PUSH_MS);

    for (;;) {
        char *json = app_web_build_env_json();
        broadcast_json(json);
        free(json);

        vTaskDelayUntil(&last_wake, period);
    }
}
