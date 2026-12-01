#include "app_env.h"

#include <stdbool.h>
#include <stdint.h>

#include "app_state.h"
#include "bsp_dht11.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "app_env";

/* 连续失败达到该次数判定传感器无效 */
#define DHT_FAIL_INVALID 3

/* 失败日志限频 */
#define FAIL_LOG_INTERVAL_US (10 * 1000 * 1000)

/* DHT11 有效范围 */
#define TEMP_MIN_C 0
#define TEMP_MAX_C 50
#define HUM_MIN_PCT 20
#define HUM_MAX_PCT 90

static uint32_t uptime_now_s(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000);
}

static bool reading_in_range(int temp_c, int humidity)
{
    return temp_c >= TEMP_MIN_C && temp_c <= TEMP_MAX_C &&
           humidity >= HUM_MIN_PCT && humidity <= HUM_MAX_PCT;
}

esp_err_t app_env_init(void)
{
    return bsp_dht11_init(CONFIG_APP_DHT11_GPIO);
}

void app_env_task(void *arg)
{
    (void)arg;

    const TickType_t period =
        pdMS_TO_TICKS((uint32_t)CONFIG_APP_DHT11_INTERVAL_S * 1000U);
    TickType_t last_wake = xTaskGetTickCount();
    int64_t last_fail_log_us = 0;

    ESP_LOGI(TAG, "task started, GPIO%d, period=%ds", CONFIG_APP_DHT11_GPIO,
             CONFIG_APP_DHT11_INTERVAL_S);

    /* 上电后给传感器 1s 稳定时间，再开始首读 */
    vTaskDelay(pdMS_TO_TICKS(1000));
    last_wake = xTaskGetTickCount();

    for (;;) {
        int8_t temp_c = 0;
        uint8_t humidity = 0;
        esp_err_t err = bsp_dht11_read(&temp_c, &humidity);

        app_env_info_t env;
        app_state_get_env(&env);

        if (err == ESP_OK && reading_in_range(temp_c, humidity)) {
            env.valid = true;
            env.temp_c = temp_c;
            env.humidity = humidity;
            env.fail_streak = 0;
            env.updated_uptime_s = uptime_now_s();
            app_state_update_env(&env);

            ESP_LOGI(TAG, "DHT11 %dC %u%%", (int)temp_c, (unsigned)humidity);
            last_fail_log_us = 0;
        } else {
            if (env.fail_streak < UINT8_MAX) {
                env.fail_streak++;
            }
            if (env.fail_streak >= DHT_FAIL_INVALID) {
                env.valid = false;
            }
            app_state_update_env(&env);

            int64_t now_us = esp_timer_get_time();
            if (last_fail_log_us == 0 || now_us - last_fail_log_us >= FAIL_LOG_INTERVAL_US) {
                if (err == ESP_OK) {
                    ESP_LOGW(TAG, "DHT11 out of range: %dC %u%% (streak %u)", (int)temp_c,
                             (unsigned)humidity, (unsigned)env.fail_streak);
                } else {
                    ESP_LOGW(TAG, "DHT11 read failed: %s (streak %u, bus=%d)",
                             esp_err_to_name(err), (unsigned)env.fail_streak,
                             bsp_dht11_bus_level());
                }
                last_fail_log_us = now_us;
            }
        }

        vTaskDelayUntil(&last_wake, period);
    }
}
