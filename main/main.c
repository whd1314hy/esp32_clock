#include <string.h>

#include "app_state.h"
#include "app_env.h"
#include "app_mqtt.h"
#include "app_time.h"
#include "app_ui.h"
#include "app_weather.h"
#include "app_web.h"
#include "app_wifi.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "ota.h"

static const char *TAG = "app";

#if CONFIG_APP_ENABLE_WIFI
static void net_task(void *arg)
{
    uint32_t backoff_s = 2;
    TickType_t next_attempt = 0;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));

        if (app_wifi_is_connected()) {
            backoff_s = 2;
            next_attempt = 0;
            app_wifi_refresh_rssi();
            continue;
        }

        if (!app_wifi_has_credentials()) {
            continue;
        }

        TickType_t now = xTaskGetTickCount();
        if (next_attempt != 0 && (int32_t)(now - next_attempt) < 0) {
            continue;
        }

        esp_err_t err = app_wifi_connect();
        if (err != ESP_OK) {
            ESP_LOGD(TAG, "connect request: %s", esp_err_to_name(err));
        }

        app_wifi_info_t info;
        app_state_get_wifi(&info);
        if (info.stat != APP_WIFI_CONNECTED) {
            if (info.reconnect < UINT16_MAX) {
                info.reconnect++;
            }
            app_state_update_wifi(&info);
        }

        ESP_LOGI(TAG, "wifi retry in %u s", (unsigned)backoff_s);
        next_attempt = now + pdMS_TO_TICKS(backoff_s * 1000U);
        backoff_s = backoff_s < 60U ? backoff_s * 2U : 60U;
        if (backoff_s > 60U) {
            backoff_s = 60U;
        }
    }
}
#endif

static void time_task(void *arg)
{
    TickType_t last_wake = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1000));

        app_sys_info_t sys;
        app_state_get_sys(&sys);
        sys.uptime_s = (uint32_t)(esp_timer_get_time() / 1000000);
        sys.free_heap = esp_get_free_heap_size();
        sys.min_free_heap = esp_get_minimum_free_heap_size();
        app_state_update_sys(&sys);
        app_state_notify(APP_EVT_TIME_TICK);

#if CONFIG_APP_ENABLE_WIFI
        if (app_wifi_is_connected()) {
            app_time_start_sync();

            app_time_info_t info;
            app_state_get_time(&info);
            if (info.ntp_synced &&
                sys.uptime_s > (uint32_t)info.last_sync_uptime_s + 24U * 3600U) {
                app_time_restart_sync();
                info.last_sync_uptime_s = sys.uptime_s;
                app_state_update_time(&info);
            }
        }
#endif
    }
}

#if CONFIG_APP_ENABLE_BUTTON
static void btn_task(void *arg)
{
    const int64_t long_us = (int64_t)CONFIG_APP_BUTTON_LONG_PRESS_MS * 1000;
    const int64_t hold_us = (int64_t)CONFIG_APP_BUTTON_HOLD_MS * 1000;

    esp_err_t err = bsp_button_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "button init failed: %s", esp_err_to_name(err));
        vTaskDelete(NULL);
        return;
    }

    for (;;) {
        if (!bsp_button_wait_edge(UINT32_MAX)) {
            continue;
        }

        vTaskDelay(pdMS_TO_TICKS(CONFIG_APP_BUTTON_DEBOUNCE_MS));
        if (bsp_button_level() != 0) {
            continue;
        }

        int64_t press_start = esp_timer_get_time();
        bool long_sent = false;
        bool hold_sent = false;

        while (bsp_button_level() == 0) {
            vTaskDelay(pdMS_TO_TICKS(10));
            int64_t held_us = esp_timer_get_time() - press_start;

            if (!long_sent && held_us >= long_us) {
                long_sent = true;
                app_ui_post_button(BSP_BTN_EVENT_LONG);
            }

            if (!hold_sent && held_us >= hold_us) {
                hold_sent = true;
#if CONFIG_APP_ENABLE_OTA
                if (CONFIG_APP_OTA_URL[0] != '\0') {
                    app_ui_show_toast("OTA...", 60000);
                    ESP_LOGI(TAG, "OTA triggered by long hold");
                    app_ota_begin(CONFIG_APP_OTA_URL);
                } else {
                    app_ui_show_toast("NO OTA URL", 3000);
                }
#else
                app_ui_show_toast("OTA DISABLED", 3000);
#endif
            }
        }

        vTaskDelay(pdMS_TO_TICKS(CONFIG_APP_BUTTON_DEBOUNCE_MS));

        if (!long_sent) {
            app_ui_post_button(BSP_BTN_EVENT_SHORT);
        }
        bsp_button_flush();
    }
}
#endif

void app_main(void)
{
    ESP_LOGI(TAG, "Desk clock boot, fw %s", esp_app_get_description()->version);

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    ESP_ERROR_CHECK(app_state_init());

    app_sys_info_t sys;
    app_state_get_sys(&sys);
    strlcpy(sys.fw_version, esp_app_get_description()->version, sizeof(sys.fw_version));
    sys.uptime_s = 0;
    sys.free_heap = esp_get_free_heap_size();
    sys.min_free_heap = esp_get_minimum_free_heap_size();
    app_state_update_sys(&sys);

    ESP_ERROR_CHECK(bsp_display_init());
    ESP_ERROR_CHECK(app_ui_init());

    app_time_init();

    BaseType_t created = xTaskCreate(app_ui_run, "ui_task", 4096, NULL, 4, NULL);
    if (created != pdPASS) {
        ESP_LOGE(TAG, "create ui task failed");
        return;
    }

#if CONFIG_APP_ENABLE_BUTTON
    xTaskCreate(btn_task, "btn_task", 3072, NULL, 6, NULL);
#endif

#if CONFIG_APP_ENABLE_WIFI
    ESP_ERROR_CHECK(app_wifi_init());
    xTaskCreate(net_task, "net_task", 4096, NULL, 5, NULL);
#endif

#if CONFIG_APP_ENABLE_WEB
    if (app_web_init() == ESP_OK) {
        xTaskCreate(app_web_task, "web_task", 6144, NULL, 3, NULL);
#if CONFIG_APP_ENABLE_MQTT
        if (app_mqtt_init(app_web_device_id()) == ESP_OK) {
            xTaskCreate(app_mqtt_task, "mqtt_task", 6144, NULL, 3, NULL);
        } else {
            ESP_LOGE(TAG, "mqtt init failed, remote channel disabled");
        }
#endif
    } else {
        ESP_LOGE(TAG, "web ui init failed, HTTP/WebSocket disabled");
    }
#endif

    xTaskCreate(time_task, "time_task", 3072, NULL, 3, NULL);

#if CONFIG_APP_ENABLE_DHT11
    /* DHT 采样绑定 Core 1，40bit 临界区不打断默认运行在 Core 0 的 Wi-Fi */
    if (app_env_init() == ESP_OK) {
        xTaskCreatePinnedToCore(app_env_task, "dht_task", 3072, NULL, 2, NULL, 1);
    } else {
        ESP_LOGE(TAG, "DHT11 init failed, indoor data disabled");
    }
#endif

#if CONFIG_APP_ENABLE_WEATHER
    ESP_ERROR_CHECK(app_weather_init());
    xTaskCreate(app_weather_task, "weather_task", 8192, NULL, 3, NULL);
#endif

    ESP_LOGI(TAG, "all tasks started");
}
