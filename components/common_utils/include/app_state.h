#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 事件组位：任务更新快照后置位，UI 只读并据此重绘 */
#define APP_EVT_WIFI       BIT0
#define APP_EVT_TIME_TICK  BIT1
#define APP_EVT_TIME_SYNC  BIT2
#define APP_EVT_WEATHER    BIT3
#define APP_EVT_SYS        BIT4
#define APP_EVT_NIGHT      BIT5
#define APP_EVT_ENV        BIT6
#define APP_EVT_ALL        (APP_EVT_WIFI | APP_EVT_TIME_TICK | APP_EVT_TIME_SYNC | \
                            APP_EVT_WEATHER | APP_EVT_SYS | APP_EVT_NIGHT | APP_EVT_ENV)

typedef enum {
    APP_WIFI_OFF = 0,
    APP_WIFI_CONNECTING,
    APP_WIFI_CONNECTED,
    APP_WIFI_DISCONNECTED,
} app_wifi_stat_t;

typedef struct {
    app_wifi_stat_t stat;
    bool has_ip;
    int8_t rssi;
    char ip[16];
    char ssid[33];
    uint16_t reconnect;
} app_wifi_info_t;

typedef struct {
    bool rtc_valid;             /* 系统时间可信（年份 >= 2020） */
    bool ntp_synced;            /* 本次开机成功校时过 */
    uint32_t last_sync_epoch;   /* 最近一次校时的 Unix 时间 */
    int64_t last_sync_uptime_s; /* 最近一次校时时的运行秒数 */
} app_time_info_t;

#define APP_WEATHER_DAYS 2

typedef struct {
    float tmax;
    float tmin;
    int code;               /* WMO weather code */
    int precip_prob;        /* % */
    float wind_max_kmh;
    char sunrise[6];        /* "06:31" */
    char sunset[6];         /* "16:52" */
} app_weather_day_t;

typedef struct {
    bool valid;
    bool fetching;
    uint8_t fail_streak;
    time_t updated_at;
    float temp_c;
    int code;
    float wind_kmh;
    int humidity_pct;       /* -1 表示未知 */
    app_weather_day_t days[APP_WEATHER_DAYS];
    char provider[16];
} app_weather_info_t;

typedef struct {
    uint32_t uptime_s;
    uint32_t free_heap;
    uint32_t min_free_heap;
    char fw_version[32];
    bool night_active;
} app_sys_info_t;

/* DHT11 室内温湿度：按传感器实际分辨率取整数，不虚构小数 */
typedef struct {
    bool valid;                /* 最近一次成功且范围内，且连续失败 <3 */
    int8_t temp_c;             /* 0~50 °C */
    uint8_t humidity;          /* 20~90 %RH */
    uint8_t fail_streak;       /* 连续失败次数，成功清零 */
    uint32_t updated_uptime_s; /* 最近一次成功读取的 uptime */
} app_env_info_t;

typedef struct {
    app_wifi_info_t wifi;
    app_time_info_t time;
    app_weather_info_t weather;
    app_env_info_t env;
    app_sys_info_t sys;
} app_state_t;

esp_err_t app_state_init(void);
EventGroupHandle_t app_state_events(void);

void app_state_get(app_state_t *out);
void app_state_get_wifi(app_wifi_info_t *out);
void app_state_get_time(app_time_info_t *out);
void app_state_get_weather(app_weather_info_t *out);
void app_state_get_env(app_env_info_t *out);
void app_state_get_sys(app_sys_info_t *out);

void app_state_update_wifi(const app_wifi_info_t *in);
void app_state_update_time(const app_time_info_t *in);
void app_state_update_weather(const app_weather_info_t *in);
void app_state_update_env(const app_env_info_t *in);
void app_state_update_sys(const app_sys_info_t *in);
void app_state_notify(EventBits_t bits);

#ifdef __cplusplus
}
#endif
