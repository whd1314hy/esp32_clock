#include "app_weather.h"

#include <string.h>

#include "app_state.h"
#include "app_time.h"
#include "app_weather_provider.h"
#include "app_wifi.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "app_weather";

static const app_weather_provider_t *s_provider;
static SemaphoreHandle_t s_refresh_sem;

esp_err_t app_weather_init(void)
{
    s_provider = &app_weather_openmeteo;
    s_refresh_sem = xSemaphoreCreateBinary();
    if (s_refresh_sem == NULL) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "provider=%s", s_provider->name);
    return ESP_OK;
}

esp_err_t app_weather_fetch(app_weather_info_t *out)
{
    if (s_provider == NULL || s_provider->fetch == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return s_provider->fetch(out);
}

void app_weather_request_refresh(void)
{
    if (s_refresh_sem != NULL) {
        xSemaphoreGive(s_refresh_sem);
    }
}

static uint32_t backoff_ms(uint8_t fail_streak)
{
    const uint32_t max_ms = (uint32_t)CONFIG_APP_WEATHER_BACKOFF_MAX_MIN * 60U * 1000U;
    uint32_t delay = 60U * 1000U;

    for (uint8_t i = 1; i < fail_streak && delay < max_ms; i++) {
        delay *= 2U;
    }
    return delay > max_ms ? max_ms : delay;
}

void app_weather_task(void *arg)
{
    const uint32_t period_ms = (uint32_t)CONFIG_APP_WEATHER_REFRESH_MIN * 60U * 1000U;

    ESP_LOGI(TAG, "task started, period=%d min", CONFIG_APP_WEATHER_REFRESH_MIN);

    for (;;) {
        if (!app_wifi_is_connected()) {
            xSemaphoreTake(s_refresh_sem, pdMS_TO_TICKS(5000));
            continue;
        }

        /* 等待 NTP 完成，确保天气时间戳可信；最多等 15s 后照常拉取 */
        for (int i = 0; i < 30 && !app_time_is_synced(); i++) {
            vTaskDelay(pdMS_TO_TICKS(500));
        }

        app_weather_info_t snapshot;
        app_state_get_weather(&snapshot);
        snapshot.fetching = true;
        app_state_update_weather(&snapshot);

        app_weather_info_t fresh;
        memset(&fresh, 0, sizeof(fresh));
        fresh.humidity_pct = -1;

        esp_err_t err = app_weather_fetch(&fresh);
        uint32_t wait_ms;

        if (err == ESP_OK) {
            app_state_update_weather(&fresh);
            wait_ms = period_ms;
            ESP_LOGI(TAG, "weather updated");
        } else {
            app_state_get_weather(&snapshot);
            snapshot.fetching = false;
            if (snapshot.fail_streak < UINT8_MAX) {
                snapshot.fail_streak++;
            }
            app_state_update_weather(&snapshot);
            wait_ms = backoff_ms(snapshot.fail_streak);
            ESP_LOGW(TAG, "fetch failed (%s), retry in %u s",
                     esp_err_to_name(err), (unsigned)(wait_ms / 1000U));
        }

        if (xSemaphoreTake(s_refresh_sem, pdMS_TO_TICKS(wait_ms)) == pdTRUE) {
            ESP_LOGI(TAG, "manual refresh requested");
        }
    }
}
