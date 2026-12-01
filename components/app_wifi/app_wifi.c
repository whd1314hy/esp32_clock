#include "app_wifi.h"

#include <stdio.h>
#include <string.h>

#include "app_state.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "app_wifi";

#define WIFI_NVS_NAMESPACE "wifi"
#define WIFI_NVS_KEY_SSID  "ssid"
#define WIFI_NVS_KEY_PASS  "pass"

static esp_netif_t *s_netif;
static bool s_initialized;
static bool s_connected;
static bool s_has_credentials;
static bool s_wifi_started;
static char s_ssid[33];
static char s_password[65];

static int8_t read_rssi(void)
{
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        return ap.rssi;
    }
    return 0;
}

static bool load_nvs_credentials(char *ssid, size_t ssid_len, char *pass, size_t pass_len)
{
    nvs_handle_t handle;
    if (nvs_open(WIFI_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }

    bool found = false;
    size_t len = ssid_len;
    if (nvs_get_str(handle, WIFI_NVS_KEY_SSID, ssid, &len) == ESP_OK && ssid[0] != '\0') {
        size_t plen = pass_len;
        if (nvs_get_str(handle, WIFI_NVS_KEY_PASS, pass, &plen) != ESP_OK) {
            pass[0] = '\0';
        }
        found = true;
    }
    nvs_close(handle);
    return found;
}

static void load_credentials(void)
{
    s_ssid[0] = '\0';
    s_password[0] = '\0';

    if (load_nvs_credentials(s_ssid, sizeof(s_ssid), s_password, sizeof(s_password))) {
        ESP_LOGI(TAG, "using NVS credentials, SSID=%s", s_ssid);
        s_has_credentials = true;
        return;
    }

    if (CONFIG_APP_WIFI_SSID[0] != '\0') {
        strlcpy(s_ssid, CONFIG_APP_WIFI_SSID, sizeof(s_ssid));
        strlcpy(s_password, CONFIG_APP_WIFI_PASSWORD, sizeof(s_password));
        ESP_LOGI(TAG, "using Kconfig credentials, SSID=%s", s_ssid);
        s_has_credentials = true;
        return;
    }

    s_has_credentials = false;
    ESP_LOGW(TAG, "no Wi-Fi credentials (NVS/Kconfig), network disabled");
}

static void publish_state(app_wifi_stat_t stat, bool has_ip)
{
    app_wifi_info_t info;
    app_state_get_wifi(&info);
    info.stat = stat;
    info.has_ip = has_ip;
    info.reconnect = 0;
    strlcpy(info.ssid, s_ssid, sizeof(info.ssid));
    if (has_ip) {
        info.rssi = read_rssi();
    } else {
        info.rssi = 0;
        info.ip[0] = '\0';
    }
    app_state_update_wifi(&info);
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            if (s_has_credentials) {
                esp_wifi_connect();
            }
            break;

        case WIFI_EVENT_STA_CONNECTED:
            ESP_LOGI(TAG, "associated with %s", s_ssid);
            publish_state(APP_WIFI_CONNECTING, false);
            break;

        case WIFI_EVENT_STA_DISCONNECTED:
            s_connected = false;
            publish_state(APP_WIFI_DISCONNECTED, false);
            ESP_LOGW(TAG, "disconnected, waiting for retry");
            break;

        default:
            break;
        }
        return;
    }

    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        s_connected = true;

        app_wifi_info_t info;
        app_state_get_wifi(&info);
        info.stat = APP_WIFI_CONNECTED;
        info.has_ip = true;
        info.rssi = read_rssi();
        info.reconnect = 0;
        strlcpy(info.ssid, s_ssid, sizeof(info.ssid));
        snprintf(info.ip, sizeof(info.ip), IPSTR, IP2STR(&event->ip_info.ip));
        app_state_update_wifi(&info);

        ESP_LOGI(TAG, "got IP %s, RSSI %d", info.ip, info.rssi);
    }
}

esp_err_t app_wifi_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_netif_init failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "event loop init failed: %s", esp_err_to_name(err));
        return err;
    }

    s_netif = esp_netif_create_default_wifi_sta();
    if (s_netif == NULL) {
        return ESP_FAIL;
    }

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                        wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                        wifi_event_handler, NULL, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    load_credentials();

    wifi_config_t wifi_cfg = {0};
    strlcpy((char *)wifi_cfg.sta.ssid, s_ssid, sizeof(wifi_cfg.sta.ssid));
    strlcpy((char *)wifi_cfg.sta.password, s_password, sizeof(wifi_cfg.sta.password));
    wifi_cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
    wifi_cfg.sta.pmf_cfg.capable = true;
    wifi_cfg.sta.pmf_cfg.required = false;
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));

    publish_state(s_has_credentials ? APP_WIFI_CONNECTING : APP_WIFI_OFF, false);

    ESP_ERROR_CHECK(esp_wifi_start());
    s_wifi_started = true;
    s_initialized = true;

    ESP_LOGI(TAG, "wifi started (credentials=%s)", s_has_credentials ? "yes" : "no");
    return ESP_OK;
}

bool app_wifi_has_credentials(void)
{
    return s_has_credentials;
}

bool app_wifi_is_connected(void)
{
    return s_connected;
}

const char *app_wifi_get_ssid(void)
{
    return s_ssid;
}

esp_err_t app_wifi_connect(void)
{
    if (!s_has_credentials) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_wifi_started) {
        return ESP_ERR_WIFI_NOT_STARTED;
    }
    return esp_wifi_connect();
}

void app_wifi_refresh_rssi(void)
{
    if (!s_connected) {
        return;
    }

    app_wifi_info_t info;
    app_state_get_wifi(&info);
    int8_t rssi = read_rssi();
    if (rssi != info.rssi) {
        info.rssi = rssi;
        app_state_update_wifi(&info);
    }
}

esp_err_t app_wifi_provision(const char *ssid, const char *password)
{
    if (ssid == NULL || ssid[0] == '\0' || strlen(ssid) > 32 ||
        password == NULL || strlen(password) > 64) {
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t handle;
    esp_err_t err = nvs_open(WIFI_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }

    err = nvs_set_str(handle, WIFI_NVS_KEY_SSID, ssid);
    if (err == ESP_OK) {
        err = nvs_set_str(handle, WIFI_NVS_KEY_PASS, password);
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "save credentials failed: %s", esp_err_to_name(err));
        return err;
    }

    strlcpy(s_ssid, ssid, sizeof(s_ssid));
    strlcpy(s_password, password, sizeof(s_password));
    s_has_credentials = true;

    if (s_wifi_started) {
        wifi_config_t wifi_cfg = {0};
        strlcpy((char *)wifi_cfg.sta.ssid, s_ssid, sizeof(wifi_cfg.sta.ssid));
        strlcpy((char *)wifi_cfg.sta.password, s_password, sizeof(wifi_cfg.sta.password));
        esp_wifi_disconnect();
        esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
        esp_wifi_connect();
    }

    ESP_LOGI(TAG, "credentials provisioned, SSID=%s", s_ssid);
    return ESP_OK;
}

esp_err_t app_wifi_erase_credentials(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(WIFI_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }

    err = nvs_erase_key(handle, WIFI_NVS_KEY_SSID);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = ESP_OK;
    }
    if (err == ESP_OK) {
        esp_err_t perr = nvs_erase_key(handle, WIFI_NVS_KEY_PASS);
        if (perr != ESP_OK && perr != ESP_ERR_NVS_NOT_FOUND) {
            err = perr;
        }
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    ESP_LOGI(TAG, "credentials erased: %s", esp_err_to_name(err));
    return err;
}
