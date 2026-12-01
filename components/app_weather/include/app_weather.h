#pragma once

#include "app_state.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t app_weather_init(void);

/* 调用当前 provider 拉取一次天气 */
esp_err_t app_weather_fetch(app_weather_info_t *out);

/* 请求天气任务立即刷新（长按触发） */
void app_weather_request_refresh(void);

/* 天气任务：周期刷新 + 失败指数退避 */
void app_weather_task(void *arg);

#ifdef __cplusplus
}
#endif
