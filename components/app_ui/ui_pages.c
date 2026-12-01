#include "ui_internal.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app_utils.h"
#include "sdkconfig.h"

static const char *WEEKDAYS[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};

static int round_temp(float value)
{
    return (int)(value >= 0.0f ? value + 0.5f : value - 0.5f);
}

static void format_temp(float value, char *buf, size_t len)
{
    int tenths = round_temp(value * 10.0f);
    int frac = tenths % 10;
    if (frac < 0) {
        frac = -frac;
    }
    snprintf(buf, len, "%d.%dC", tenths / 10, frac);
}

bool ui_get_localtime(const app_state_t *st, struct tm *out)
{
    if (st == NULL || out == NULL || !st->time.rtc_valid) {
        return false;
    }

    time_t now = time(NULL);
    localtime_r(&now, out);
    return (out->tm_year + 1900) >= 2020;
}

const char *ui_short_condition(int code)
{
    switch (code) {
    case 0:
        return "CLEAR";
    case 1:
    case 2:
        return "CLOUDY";
    case 3:
        return "OVERCAST";
    case 45:
    case 48:
        return "FOG";
    case 51:
    case 53:
    case 55:
    case 56:
    case 57:
        return "DRIZZLE";
    case 61:
    case 63:
    case 65:
    case 66:
    case 67:
        return "RAIN";
    case 71:
    case 73:
    case 75:
    case 77:
    case 85:
    case 86:
        return "SNOW";
    case 80:
    case 81:
    case 82:
        return "SHOWERS";
    case 95:
    case 96:
    case 99:
        return "STORM";
    default:
        return "N/A";
    }
}

void ui_render_home(u8g2_t *u8g2, const app_state_t *st)
{
    char buf[32];
    struct tm tm_now;
    bool time_ok = ui_get_localtime(st, &tm_now);

    if (time_ok) {
        char hm[8];
        char sec[4];
        strftime(hm, sizeof(hm), "%H:%M", &tm_now);
        strftime(sec, sizeof(sec), "%S", &tm_now);

        u8g2_SetFont(u8g2, u8g2_font_logisoso32_tn);
        int w_hm = u8g2_GetStrWidth(u8g2, hm);
        u8g2_SetFont(u8g2, u8g2_font_6x12_tf);
        int w_sec = u8g2_GetStrWidth(u8g2, sec);
        const int gap = 3;
        int total = w_hm + gap + w_sec;

        if (total <= 126) {
            int x = (128 - total) / 2;
            u8g2_SetFont(u8g2, u8g2_font_logisoso32_tn);
            u8g2_DrawStr(u8g2, x, 32, hm);
            u8g2_SetFont(u8g2, u8g2_font_6x12_tf);
            u8g2_DrawStr(u8g2, x + w_hm + gap, 31, sec);
        } else {
            /* 空间不足时整体缩小，保证秒数不裁切 */
            strftime(buf, sizeof(buf), "%H:%M:%S", &tm_now);
            u8g2_SetFont(u8g2, u8g2_font_logisoso24_tn);
            int w = u8g2_GetStrWidth(u8g2, buf);
            u8g2_DrawStr(u8g2, (128 - w) / 2, 33, buf);
        }
    } else {
        /* 时间未同步时不使用数字字体，避免缺字 */
        const char *placeholder = "--:--";
        u8g2_SetFont(u8g2, u8g2_font_6x12_tf);
        int w = u8g2_GetStrWidth(u8g2, placeholder);
        u8g2_DrawStr(u8g2, (128 - w) / 2, 26, placeholder);
    }

    if (time_ok) {
        snprintf(buf, sizeof(buf), "%02d-%02d %s", tm_now.tm_mon + 1, tm_now.tm_mday,
                 WEEKDAYS[tm_now.tm_wday]);
    } else {
        snprintf(buf, sizeof(buf), "NO TIME");
    }
    u8g2_SetFont(u8g2, u8g2_font_6x12_tf);
    u8g2_DrawStr(u8g2, 0, 45, buf);

    ui_draw_wifi_bars(u8g2, 112, 35, st->wifi.stat == APP_WIFI_CONNECTED, st->wifi.rssi);

    int code = -1;
    if (st->weather.valid) {
        code = st->weather.code;
        format_temp(st->weather.temp_c, buf, sizeof(buf));
    } else {
        snprintf(buf, sizeof(buf), "--");
    }

    ui_draw_weather_icon(u8g2, 0, 45, 19, code);
    u8g2_SetFont(u8g2, u8g2_font_6x12_tf);
    u8g2_DrawStr(u8g2, 24, 62, buf);

    if (st->wifi.stat != APP_WIFI_CONNECTED) {
        u8g2_SetFont(u8g2, u8g2_font_5x7_tf);
        u8g2_DrawStr(u8g2, 96, 62, "OFF");
    }
}

void ui_render_weather(u8g2_t *u8g2, const app_state_t *st)
{
    char buf[40];

    u8g2_SetFont(u8g2, u8g2_font_6x12_tf);
    u8g2_DrawStr(u8g2, 0, 10, "WEATHER");

    if (st->weather.valid) {
        bool stale = st->weather.fail_streak > 0 ||
                     st->wifi.stat != APP_WIFI_CONNECTED;
        if (st->weather.updated_at >= 1577836800) {
            struct tm up;
            localtime_r(&st->weather.updated_at, &up);
            snprintf(buf, sizeof(buf), "%02d:%02d%s", up.tm_hour, up.tm_min, stale ? "*" : "");
        } else {
            snprintf(buf, sizeof(buf), "--:--%s", stale ? "*" : "");
        }
        u8g2_DrawStr(u8g2, 128 - u8g2_GetStrWidth(u8g2, buf), 10, buf);
    }

    u8g2_DrawHLine(u8g2, 0, 13, 128);

    if (!st->weather.valid) {
        u8g2_DrawStr(u8g2, 0, 27, "NO DATA");
        u8g2_DrawStr(u8g2, 0, 41, st->weather.fetching ? "FETCHING..." : "RETRY LATER");
        if (st->wifi.stat != APP_WIFI_CONNECTED) {
            u8g2_DrawStr(u8g2, 0, 55, "OFFLINE");
        }
        return;
    }

    char temp[10];
    format_temp(st->weather.temp_c, temp, sizeof(temp));
    ui_draw_weather_icon(u8g2, 0, 15, 14, st->weather.code);
    snprintf(buf, sizeof(buf), "NOW %s %s", temp, ui_short_condition(st->weather.code));
    u8g2_DrawStr(u8g2, 17, 27, buf);

    const app_weather_day_t *today = &st->weather.days[0];
    const app_weather_day_t *tomorrow = &st->weather.days[1];

    snprintf(buf, sizeof(buf), "TD %d/%d %d%% %d", round_temp(today->tmax),
             round_temp(today->tmin), today->precip_prob, round_temp(today->wind_max_kmh));
    u8g2_DrawStr(u8g2, 0, 40, buf);

    snprintf(buf, sizeof(buf), "TM %d/%d %d%% %d", round_temp(tomorrow->tmax),
             round_temp(tomorrow->tmin), tomorrow->precip_prob,
             round_temp(tomorrow->wind_max_kmh));
    u8g2_DrawStr(u8g2, 0, 52, buf);

    snprintf(buf, sizeof(buf), "SUN %s-%s", today->sunrise, today->sunset);
    u8g2_DrawStr(u8g2, 0, 63, buf);
}

void ui_render_indoor(u8g2_t *u8g2, const app_state_t *st)
{
    char buf[16];

    u8g2_SetFont(u8g2, u8g2_font_6x12_tf);
    u8g2_DrawStr(u8g2, 0, 10, "INDOOR");

    /* 右上角显示距上次成功读取的秒数，便于判断数据新鲜度 */
    if (st->env.valid) {
        uint32_t age = st->sys.uptime_s >= st->env.updated_uptime_s
                           ? st->sys.uptime_s - st->env.updated_uptime_s
                           : 0;
        if (age >= 3600U) {
            snprintf(buf, sizeof(buf), "%uh", (unsigned)(age / 3600U));
        } else if (age >= 60U) {
            snprintf(buf, sizeof(buf), "%um", (unsigned)(age / 60U));
        } else {
            snprintf(buf, sizeof(buf), "%us", (unsigned)age);
        }
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    u8g2_SetFont(u8g2, u8g2_font_5x7_tf);
    u8g2_DrawStr(u8g2, 128 - u8g2_GetStrWidth(u8g2, buf), 9, buf);

    u8g2_DrawHLine(u8g2, 0, 13, 128);

    if (!st->env.valid) {
        u8g2_SetFont(u8g2, u8g2_font_6x12_tf);
        u8g2_DrawStr(u8g2, 6, 42, "-- C");
        u8g2_DrawStr(u8g2, 66, 42, "-- %");

        u8g2_SetFont(u8g2, u8g2_font_5x7_tf);
        u8g2_DrawStr(u8g2, 0, 62, "SENSOR ERR");
        return;
    }

    int w;

    snprintf(buf, sizeof(buf), "%d", (int)st->env.temp_c);
    u8g2_SetFont(u8g2, u8g2_font_logisoso32_tn);
    w = u8g2_GetStrWidth(u8g2, buf);
    u8g2_DrawStr(u8g2, 6, 47, buf);
    u8g2_SetFont(u8g2, u8g2_font_6x12_tf);
    u8g2_DrawStr(u8g2, 6 + w + 2, 36, "C");

    snprintf(buf, sizeof(buf), "%u", (unsigned)st->env.humidity);
    u8g2_SetFont(u8g2, u8g2_font_logisoso32_tn);
    w = u8g2_GetStrWidth(u8g2, buf);
    u8g2_DrawStr(u8g2, 68, 47, buf);
    u8g2_SetFont(u8g2, u8g2_font_6x12_tf);
    u8g2_DrawStr(u8g2, 68 + w + 2, 36, "%");

    const char *comfort;
    if (st->env.temp_c < 18) {
        comfort = "COOL";
    } else if (st->env.temp_c > 28) {
        comfort = "WARM";
    } else if (st->env.humidity < 40) {
        comfort = "DRY";
    } else if (st->env.humidity > 65) {
        comfort = "WET";
    } else {
        comfort = "COMFORT";
    }
    u8g2_SetFont(u8g2, u8g2_font_5x7_tf);
    u8g2_DrawStr(u8g2, 0, 62, comfort);
}

void ui_render_system(u8g2_t *u8g2, const app_state_t *st)
{
    char buf[40];
    char uptime[16];

    u8g2_SetFont(u8g2, u8g2_font_5x7_tf);

    snprintf(buf, sizeof(buf), "SYSTEM %s", st->sys.fw_version);
    u8g2_DrawStr(u8g2, 0, 8, buf);

    if (st->wifi.has_ip) {
        snprintf(buf, sizeof(buf), "IP   %s", st->wifi.ip);
    } else {
        snprintf(buf, sizeof(buf), "IP   --");
    }
    u8g2_DrawStr(u8g2, 0, 17, buf);

    if (st->wifi.stat == APP_WIFI_CONNECTED) {
        snprintf(buf, sizeof(buf), "RSSI %d dBm", st->wifi.rssi);
    } else {
        snprintf(buf, sizeof(buf), "RSSI --");
    }
    u8g2_DrawStr(u8g2, 0, 26, buf);

    app_format_uptime(st->sys.uptime_s, uptime, sizeof(uptime));
    snprintf(buf, sizeof(buf), "UP   %s", uptime);
    u8g2_DrawStr(u8g2, 0, 35, buf);

    snprintf(buf, sizeof(buf), "HEAP %uK/%uK", (unsigned)(st->sys.free_heap / 1024U),
             (unsigned)(st->sys.min_free_heap / 1024U));
    u8g2_DrawStr(u8g2, 0, 44, buf);

    if (st->time.ntp_synced) {
        uint32_t age = st->sys.uptime_s > (uint32_t)st->time.last_sync_uptime_s
                           ? st->sys.uptime_s - (uint32_t)st->time.last_sync_uptime_s
                           : 0;
        if (age >= 3600U) {
            snprintf(buf, sizeof(buf), "NTP OK %uh", (unsigned)(age / 3600U));
        } else if (age >= 60U) {
            snprintf(buf, sizeof(buf), "NTP OK %um", (unsigned)(age / 60U));
        } else {
            snprintf(buf, sizeof(buf), "NTP OK %us", (unsigned)age);
        }
    } else if (st->time.rtc_valid) {
        snprintf(buf, sizeof(buf), "NTP RTC");
    } else {
        snprintf(buf, sizeof(buf), "NTP --");
    }
    u8g2_DrawStr(u8g2, 0, 53, buf);

#if CONFIG_APP_ENABLE_DHT11
    snprintf(buf, sizeof(buf), "DHT GPIO%d %s", CONFIG_APP_DHT11_GPIO,
             st->env.valid ? "OK" : "ERR");
#else
    snprintf(buf, sizeof(buf), "DHT --");
#endif
    u8g2_DrawStr(u8g2, 0, 62, buf);
}
