#pragma once

#include <stdint.h>

#include "bsp_button.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t app_ui_init(void);

/* UI 任务入口 */
void app_ui_run(void *arg);

/* 按键事件（来自 btn_task） */
void app_ui_post_button(bsp_btn_event_t ev);

/* 屏幕 Toast 提示 */
void app_ui_show_toast(const char *text, uint32_t duration_ms);

#ifdef __cplusplus
}
#endif
