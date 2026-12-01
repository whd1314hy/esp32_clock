#pragma once

#include <stdbool.h>
#include <time.h>

#include "app_state.h"
#include "u8g2.h"

#ifdef __cplusplus
extern "C" {
#endif

void ui_draw_boot_screen(u8g2_t *u8g2);
void ui_draw_page_dots(u8g2_t *u8g2, int page);
void ui_draw_wifi_bars(u8g2_t *u8g2, int x, int y, bool connected, int rssi);
void ui_draw_weather_icon(u8g2_t *u8g2, int x, int y, int size, int code);

void ui_render_home(u8g2_t *u8g2, const app_state_t *st);
void ui_render_weather(u8g2_t *u8g2, const app_state_t *st);
void ui_render_indoor(u8g2_t *u8g2, const app_state_t *st);
void ui_render_system(u8g2_t *u8g2, const app_state_t *st);

bool ui_get_localtime(const app_state_t *st, struct tm *out);
const char *ui_short_condition(int code);

#ifdef __cplusplus
}
#endif
