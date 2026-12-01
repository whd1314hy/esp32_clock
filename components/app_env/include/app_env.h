#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 初始化 DHT11 DATA 引脚（读取 CONFIG_APP_DHT11_GPIO） */
esp_err_t app_env_init(void);

/* 周期采样任务：读取、范围判定、失败计数、写 app_state */
void app_env_task(void *arg);

#ifdef __cplusplus
}
#endif
