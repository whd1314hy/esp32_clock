#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t app_wifi_init(void);
bool app_wifi_has_credentials(void);
bool app_wifi_is_connected(void);
const char *app_wifi_get_ssid(void);

/* 触发一次连接（由 net_task 的退避逻辑调用） */
esp_err_t app_wifi_connect(void);

/* 刷新 RSSI 到状态快照 */
void app_wifi_refresh_rssi(void);

/* 写入/清除 NVS 凭据（命名空间 wifi），写入后立即生效 */
esp_err_t app_wifi_provision(const char *ssid, const char *password);
esp_err_t app_wifi_erase_credentials(void);

#ifdef __cplusplus
}
#endif
