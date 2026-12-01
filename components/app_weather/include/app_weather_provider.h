#pragma once

#include "app_state.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 天气源抽象：新增数据源只需实现 fetch 并在 app_weather 中选择 */
typedef struct {
    const char *name;
    esp_err_t (*fetch)(app_weather_info_t *out);
} app_weather_provider_t;

extern const app_weather_provider_t app_weather_openmeteo;

#ifdef __cplusplus
}
#endif
