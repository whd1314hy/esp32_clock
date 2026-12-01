#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* WMO 天气代码 -> 简短英文描述 */
const char *app_weather_code_text(int code);

/* RSSI -> 信号格数 0..4 */
int app_wifi_rssi_bars(int rssi);

/* 运行时长格式化："1d 02:03:04" / "02:03:04" */
void app_format_uptime(uint32_t seconds, char *buf, size_t len);

/* 判断 hour 是否落在 [start, end) 夜间区间（支持跨零点） */
bool app_is_night_hour(int hour, int start, int end);

#ifdef __cplusplus
}
#endif
