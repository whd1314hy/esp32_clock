#include "app_state.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/semphr.h"

static const char *TAG = "app_state";

static app_state_t s_state;
static SemaphoreHandle_t s_mutex;
static EventGroupHandle_t s_events;

esp_err_t app_state_init(void)
{
    if (s_mutex != NULL) {
        return ESP_OK;
    }

    s_mutex = xSemaphoreCreateMutex();
    s_events = xEventGroupCreate();
    if (s_mutex == NULL || s_events == NULL) {
        ESP_LOGE(TAG, "create sync objects failed");
        return ESP_ERR_NO_MEM;
    }

    memset(&s_state, 0, sizeof(s_state));
    s_state.wifi.stat = APP_WIFI_OFF;
    s_state.weather.humidity_pct = -1;
    s_state.weather.fail_streak = 0;
    return ESP_OK;
}

EventGroupHandle_t app_state_events(void)
{
    return s_events;
}

void app_state_get(app_state_t *out)
{
    if (out == NULL || s_mutex == NULL) {
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    *out = s_state;
    xSemaphoreGive(s_mutex);
}

void app_state_get_wifi(app_wifi_info_t *out)
{
    if (out == NULL || s_mutex == NULL) {
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    *out = s_state.wifi;
    xSemaphoreGive(s_mutex);
}

void app_state_get_time(app_time_info_t *out)
{
    if (out == NULL || s_mutex == NULL) {
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    *out = s_state.time;
    xSemaphoreGive(s_mutex);
}

void app_state_get_weather(app_weather_info_t *out)
{
    if (out == NULL || s_mutex == NULL) {
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    *out = s_state.weather;
    xSemaphoreGive(s_mutex);
}

void app_state_get_sys(app_sys_info_t *out)
{
    if (out == NULL || s_mutex == NULL) {
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    *out = s_state.sys;
    xSemaphoreGive(s_mutex);
}

void app_state_get_env(app_env_info_t *out)
{
    if (out == NULL || s_mutex == NULL) {
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    *out = s_state.env;
    xSemaphoreGive(s_mutex);
}

static void state_store(void *dst, const void *src, size_t len, EventBits_t bits)
{
    if (s_mutex == NULL) {
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    memcpy(dst, src, len);
    xSemaphoreGive(s_mutex);

    if (s_events != NULL && bits != 0) {
        xEventGroupSetBits(s_events, bits);
    }
}

void app_state_update_wifi(const app_wifi_info_t *in)
{
    if (in == NULL) {
        return;
    }
    state_store(&s_state.wifi, in, sizeof(*in), APP_EVT_WIFI);
}

void app_state_update_time(const app_time_info_t *in)
{
    if (in == NULL) {
        return;
    }
    state_store(&s_state.time, in, sizeof(*in), APP_EVT_TIME_SYNC);
}

void app_state_update_weather(const app_weather_info_t *in)
{
    if (in == NULL) {
        return;
    }
    state_store(&s_state.weather, in, sizeof(*in), APP_EVT_WEATHER);
}

void app_state_update_sys(const app_sys_info_t *in)
{
    if (in == NULL) {
        return;
    }
    state_store(&s_state.sys, in, sizeof(*in), APP_EVT_SYS);
}

void app_state_update_env(const app_env_info_t *in)
{
    if (in == NULL) {
        return;
    }
    state_store(&s_state.env, in, sizeof(*in), APP_EVT_ENV);
}

void app_state_notify(EventBits_t bits)
{
    if (s_events != NULL) {
        xEventGroupSetBits(s_events, bits);
    }
}
