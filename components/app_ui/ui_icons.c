#include "ui_internal.h"

#include "app_utils.h"

static void draw_sun(u8g2_t *u8g2, int cx, int cy, int r)
{
    static const int dx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
    static const int dy[8] = {0, 1, 1, 1, 0, -1, -1, -1};

    u8g2_DrawCircle(u8g2, cx, cy, r, U8G2_DRAW_ALL);
    for (int i = 0; i < 8; i++) {
        u8g2_DrawLine(u8g2, cx + dx[i] * (r + 1), cy + dy[i] * (r + 1),
                      cx + dx[i] * (r + 3), cy + dy[i] * (r + 3));
    }
}

static void draw_cloud(u8g2_t *u8g2, int x, int y, int size)
{
    int r1 = size * 16 / 100;
    int r2 = size * 20 / 100;
    int r3 = size * 14 / 100;

    u8g2_DrawDisc(u8g2, x + size * 33 / 100, y + size * 60 / 100, r1, U8G2_DRAW_ALL);
    u8g2_DrawDisc(u8g2, x + size * 52 / 100, y + size * 50 / 100, r2, U8G2_DRAW_ALL);
    u8g2_DrawDisc(u8g2, x + size * 70 / 100, y + size * 60 / 100, r3, U8G2_DRAW_ALL);
    u8g2_DrawBox(u8g2, x + size * 28 / 100, y + size * 60 / 100,
                 size * 45 / 100, size * 16 / 100);
}

void ui_draw_wifi_bars(u8g2_t *u8g2, int x, int y, bool connected, int rssi)
{
    int bars = connected ? app_wifi_rssi_bars(rssi) : 0;

    for (int i = 0; i < 4; i++) {
        int h = 2 + i * 2;
        int bx = x + i * 4;
        int by = y + 8 - h;
        if (i < bars) {
            u8g2_DrawBox(u8g2, bx, by, 3, h);
        } else {
            u8g2_DrawFrame(u8g2, bx, by, 3, h);
        }
    }

    if (!connected) {
        u8g2_DrawLine(u8g2, x - 1, y + 8, x + 14, y);
    }
}

void ui_draw_weather_icon(u8g2_t *u8g2, int x, int y, int size, int code)
{
    if (size < 8) {
        size = 8;
    }

    u8g2_SetDrawColor(u8g2, 1);

    if (code < 0) {
        u8g2_DrawFrame(u8g2, x + 1, y + 1, size - 2, size - 2);
        u8g2_SetFont(u8g2, u8g2_font_5x7_tf);
        u8g2_DrawStr(u8g2, x + size / 2 - 2, y + size / 2 + 3, "?");
        return;
    }

    if (code == 0) {
        draw_sun(u8g2, x + size / 2, y + size / 2, size * 22 / 100);
        return;
    }

    if (code <= 3) {
        draw_sun(u8g2, x + size * 32 / 100, y + size * 30 / 100, size * 13 / 100);
        draw_cloud(u8g2, x, y, size);
        return;
    }

    if (code == 45 || code == 48) {
        for (int i = 0; i < 3; i++) {
            int yy = y + size * (30 + i * 20) / 100;
            int inset = (i == 1) ? size / 10 : size / 5;
            u8g2_DrawHLine(u8g2, x + inset, yy, size - inset * 2);
        }
        return;
    }

    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
        draw_cloud(u8g2, x, y, size);
        for (int i = 0; i < 3; i++) {
            int dx = x + size * (30 + i * 18) / 100;
            int dy = y + size * 82 / 100;
            u8g2_DrawLine(u8g2, dx + 2, dy, dx, dy + size * 12 / 100);
        }
        return;
    }

    if ((code >= 71 && code <= 77) || code == 85 || code == 86) {
        draw_cloud(u8g2, x, y, size);
        for (int i = 0; i < 3; i++) {
            int cx = x + size * (30 + i * 18) / 100;
            int cy = y + size * 85 / 100;
            u8g2_DrawLine(u8g2, cx - 2, cy, cx + 2, cy);
            u8g2_DrawLine(u8g2, cx, cy - 2, cx, cy + 2);
        }
        return;
    }

    if (code >= 95) {
        draw_cloud(u8g2, x, y, size);
        int bx = x + size * 52 / 100;
        int by = y + size * 78 / 100;
        u8g2_DrawLine(u8g2, bx, by, bx - size / 10, by + size / 10);
        u8g2_DrawLine(u8g2, bx - size / 10, by + size / 10, bx + size / 50,
                      by + size / 10);
        u8g2_DrawLine(u8g2, bx + size / 50, by + size / 10, bx - size / 12,
                      by + size * 22 / 100);
        return;
    }

    draw_cloud(u8g2, x, y, size);
}

void ui_draw_page_dots(u8g2_t *u8g2, int page)
{
    for (int i = 0; i < 4; i++) {
        int x = 108 + i * 5;
        if (i == page) {
            u8g2_DrawBox(u8g2, x, 61, 3, 3);
        } else {
            u8g2_DrawFrame(u8g2, x, 61, 3, 3);
        }
    }
}

void ui_draw_boot_screen(u8g2_t *u8g2)
{
    u8g2_ClearBuffer(u8g2);

    u8g2_SetFont(u8g2, u8g2_font_6x12_tf);
    const char *title = "ESP32-S3 CLOCK";
    u8g2_DrawStr(u8g2, (128 - u8g2_GetStrWidth(u8g2, title)) / 2, 28, title);

    u8g2_SetFont(u8g2, u8g2_font_5x7_tf);
    const char *sub = "SHANGHAI  INIT...";
    u8g2_DrawStr(u8g2, (128 - u8g2_GetStrWidth(u8g2, sub)) / 2, 44, sub);

    u8g2_SendBuffer(u8g2);
}
