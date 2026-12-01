#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BSP_BTN_EVENT_SHORT = 0,
    BSP_BTN_EVENT_LONG,
    BSP_BTN_EVENT_HOLD,
} bsp_btn_event_t;

esp_err_t bsp_button_init(void);

/* 阻塞等待一次电平边沿（供 btn_task 消抖使用），timeout_ms 用 UINT32_MAX 表示永久 */
bool bsp_button_wait_edge(uint32_t timeout_ms);

/* 当前电平：0 = 按下 */
int bsp_button_level(void);

/* 清空抖动残留边沿 */
void bsp_button_flush(void);

#ifdef __cplusplus
}
#endif
