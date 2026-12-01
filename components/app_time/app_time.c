#include "app_time.h"

#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

#include "app_state.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "esp_timer.h"

static const char *TAG = "app_time";

/* 2020-01-01 00:00:00 UTC，早于该时间视为 RTC 不可信 */
#define TIME_VALID_EPOCH 1577836800

static bool s_started;

static bool time_is_valid(void)
{
    return time(NULL) >= TIME_VALID_EPOCH;
}

static void time_sync_cb(struct timeval *tv)
{
    app_time_info_t info;
    app_state_get_time(&info);

    info.rtc_valid = true;
    info.ntp_synced = true;
    info.last_sync_epoch = (uint32_t)tv->tv_sec;
    info.last_sync_uptime_s = esp_timer_get_time() / 1000000;

    app_state_update_time(&info);
    ESP_LOGI(TAG, "SNTP synced, epoch=%u", (unsigned)info.last_sync_epoch);
}

void app_time_init(void)
{
    setenv("TZ", CONFIG_APP_TIMEZONE, 1);
    tzset();

    esp_sntp_set_time_sync_notification_cb(time_sync_cb);

    app_time_info_t info;
    app_state_get_time(&info);
    info.rtc_valid = time_is_valid();
    info.ntp_synced = false;
    app_state_update_time(&info);
}

esp_err_t app_time_start_sync(void)
{
    if (s_started) {
        return ESP_OK;
    }

    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, CONFIG_APP_NTP_SERVER);
    esp_sntp_init();

    s_started = true;
    ESP_LOGI(TAG, "SNTP started, server=%s", CONFIG_APP_NTP_SERVER);
    return ESP_OK;
}

esp_err_t app_time_restart_sync(void)
{
    if (!s_started) {
        return app_time_start_sync();
    }

    esp_sntp_restart();
    ESP_LOGI(TAG, "SNTP restart requested");
    return ESP_OK;
}

bool app_time_is_synced(void)
{
    app_time_info_t info;
    app_state_get_time(&info);
    return info.ntp_synced;
}
