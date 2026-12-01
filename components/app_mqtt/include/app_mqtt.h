#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * MQTT over TLS 远程通道（与局域网 WebSocket 并行）。
 * 主题：<prefix>/<device_id>/{env,threshold/set,ack,status}
 * 必须在 device_id 有效时调用；连接要等 SNTP 校时成功后才发起。
 */
esp_err_t app_mqtt_init(const char *device_id);

/* 管理任务：等待 Wi-Fi 与校时，启动客户端并周期上报 */
void app_mqtt_task(void *arg);

#ifdef __cplusplus
}
#endif
