#include "app_ui.h"

#include <string.h>

#include "app_state.h"
#include "app_utils.h"
#include "bsp_display.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "ui_internal.h"

#if CONFIG_APP_ENABLE_WEATHER
#include "app_weather.h"
#endif

#if CONFIG_APP_ENABLE_WIFI
#include "app_time.h"
#endif

static const char *TAG = "app_ui";

#define UI_PAGE_COUNT 4

static u8g2_t *s_lcd;
static QueueHandle_t s_btn_q;
static int s_page;
static bool s_powered = true;
static int64_t s_wake_until_us;
static int64_t s_toast_until_us;
static char s_toast[24];

static void draw_toast(void)
{
    if (s_toast[0] == '\0' || esp_timer_get_time() >= s_toast_until_us) {
        return;
    }

    u8g2_SetDrawColor(s_lcd, 0);
    u8g2_DrawBox(s_lcd, 4, 50, 120, 13);
    u8g2_SetDrawColor(s_lcd, 1);
    u8g2_DrawFrame(s_lcd, 4, 50, 120, 13);

    u8g2_SetFont(s_lcd, u8g2_font_6x12_tf);
    int w = u8g2_GetStrWidth(s_lcd, s_toast);
    u8g2_DrawStr(s_lcd, (128 - w) / 2, 60, s_toast);
}

static void render(const app_state_t *st)
{
    u8g2_ClearBuffer(s_lcd);

    switch (s_page) {
    case 0:
        ui_render_home(s_lcd, st);
        break;
    case 1:
        ui_render_weather(s_lcd, st);
        break;
    case 2:
        ui_render_indoor(s_lcd, st);
        break;
    default:
        ui_render_system(s_lcd, st);
        break;
    }

    ui_draw_page_dots(s_lcd, s_page);
    draw_toast();
    bsp_display_flush();
}

static void handle_button(bsp_btn_event_t ev)
{
    s_wake_until_us = esp_timer_get_time() +
                      (int64_t)CONFIG_APP_NIGHT_WAKE_SECONDS * 1000000;

    switch (ev) {
    case BSP_BTN_EVENT_SHORT:
        s_page = (s_page + 1) % UI_PAGE_COUNT;
        ESP_LOGI(TAG, "page %d/%d", s_page + 1, UI_PAGE_COUNT);
        break;

    case BSP_BTN_EVENT_LONG:
        s_page = 0;
        app_ui_show_toast("REFRESH", 2000);
#if CONFIG_APP_ENABLE_WEATHER
        app_weather_request_refresh();
#endif
#if CONFIG_APP_ENABLE_WIFI
        app_time_restart_sync();
#endif
        ESP_LOGI(TAG, "long press: refresh and go home");
        break;

    default:
        break;
    }
}

static bool night_time_active(const app_state_t *st)
{
#if CONFIG_APP_NIGHT_MODE_ENABLE
    struct tm tm_now;
    if (!ui_get_localtime(st, &tm_now)) {
        return false;
    }
    return app_is_night_hour(tm_now.tm_hour, CONFIG_APP_NIGHT_START_HOUR,
                             CONFIG_APP_NIGHT_END_HOUR);
#else
    (void)st;
    return false;
#endif
}

esp_err_t app_ui_init(void)
{
    s_lcd = bsp_display_u8g2();
    if (s_lcd == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    s_btn_q = xQueueCreate(8, sizeof(bsp_btn_event_t));
    if (s_btn_q == NULL) {
        return ESP_ERR_NO_MEM;
    }

    s_page = 0;
    s_powered = true;
    s_wake_until_us = 0;
    s_toast_until_us = 0;
    s_toast[0] = '\0';

    ui_draw_boot_screen(s_lcd);
    ESP_LOGI(TAG, "ui ready");
    return ESP_OK;
}

void app_ui_run(void *arg)
{
    EventGroupHandle_t events = app_state_events();

    for (;;) {
        bsp_btn_event_t ev;
        while (xQueueReceive(s_btn_q, &ev, 0) == pdTRUE) {
            handle_button(ev);
        }

        app_state_t st;
        app_state_get(&st);

        bool night = night_time_active(&st);
        bool awake = esp_timer_get_time() < s_wake_until_us;
        bool on = (!night) || awake;

        if (on != s_powered) {
            bsp_display_power(on);
            s_powered = on;
            ESP_LOGI(TAG, "display %s", on ? "on" : "off (night)");
        }

        if (on) {
            render(&st);
        }

        if (events != NULL) {
            xEventGroupWaitBits(events, APP_EVT_ALL, pdTRUE, pdFALSE, pdMS_TO_TICKS(500));
        } else {
            vTaskDelay(pdMS_TO_TICKS(500));
        }
    }
}

void app_ui_post_button(bsp_btn_event_t ev)
{
    if (s_btn_q != NULL) {
        xQueueSend(s_btn_q, &ev, 0);
    }
}

void app_ui_show_toast(const char *text, uint32_t duration_ms)
{
    if (text == NULL) {
        return;
    }
    strlcpy(s_toast, text, sizeof(s_toast));
    s_toast_until_us = esp_timer_get_time() + (int64_t)duration_ms * 1000;
    s_wake_until_us = esp_timer_get_time() +
                      (int64_t)CONFIG_APP_NIGHT_WAKE_SECONDS * 1000000;
}
