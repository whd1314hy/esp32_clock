#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "u8g2.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t bsp_display_init(void);
u8g2_t *bsp_display_u8g2(void);
void bsp_display_flush(void);
void bsp_display_power(bool on);

#ifdef __cplusplus
}
#endif
