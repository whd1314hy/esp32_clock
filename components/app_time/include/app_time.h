#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 设置时区并注册 SNTP 同步回调（不启动 SNTP） */
void app_time_init(void);

/* 启动 SNTP（幂等） */
esp_err_t app_time_start_sync(void);

/* 立即重新同步（每日校准/长按刷新） */
esp_err_t app_time_restart_sync(void);

bool app_time_is_synced(void);

#ifdef __cplusplus
}
#endif
