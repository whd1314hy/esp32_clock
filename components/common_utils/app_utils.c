#include "app_utils.h"

#include <stdio.h>

const char *app_weather_code_text(int code)
{
    switch (code) {
    case 0:
        return "CLEAR";
    case 1:
        return "MOSTLY CLR";
    case 2:
        return "PARTLY CLD";
    case 3:
        return "OVERCAST";
    case 45:
    case 48:
        return "FOG";
    case 51:
    case 53:
    case 55:
        return "DRIZZLE";
    case 56:
    case 57:
        return "FRZ DRIZZLE";
    case 61:
    case 63:
    case 65:
        return "RAIN";
    case 66:
    case 67:
        return "FRZ RAIN";
    case 71:
    case 73:
    case 75:
        return "SNOW";
    case 77:
        return "SNOW GRAINS";
    case 80:
    case 81:
    case 82:
        return "SHOWERS";
    case 85:
    case 86:
        return "SNOW SHWR";
    case 95:
        return "THUNDER";
    case 96:
    case 99:
        return "THUNDER HAIL";
    default:
        return "N/A";
    }
}

int app_wifi_rssi_bars(int rssi)
{
    if (rssi > -55) {
        return 4;
    }
    if (rssi > -65) {
        return 3;
    }
    if (rssi > -75) {
        return 2;
    }
    if (rssi > -85) {
        return 1;
    }
    return 0;
}

void app_format_uptime(uint32_t seconds, char *buf, size_t len)
{
    if (buf == NULL || len == 0) {
        return;
    }

    uint32_t days = seconds / 86400U;
    uint32_t rem = seconds % 86400U;
    uint32_t hours = rem / 3600U;
    uint32_t minutes = (rem % 3600U) / 60U;
    uint32_t secs = rem % 60U;

    if (days > 0) {
        snprintf(buf, len, "%ud %02u:%02u:%02u", (unsigned)days, (unsigned)hours,
                 (unsigned)minutes, (unsigned)secs);
    } else {
        snprintf(buf, len, "%02u:%02u:%02u", (unsigned)hours, (unsigned)minutes,
                 (unsigned)secs);
    }
}

bool app_is_night_hour(int hour, int start, int end)
{
    if (start == end) {
        return false;
    }
    if (start < end) {
        return hour >= start && hour < end;
    }
    return hour >= start || hour < end;
}
