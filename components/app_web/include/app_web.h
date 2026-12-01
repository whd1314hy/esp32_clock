#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 报警阈值：温度 0~50°C，湿度 20~90%RH，且 min < max */
typedef struct {
    uint8_t t_min;
    uint8_t t_max;
    uint8_t h_min;
    uint8_t h_max;
} app_threshold_t;

/* 启动 HTTP 服务：/ 返回内嵌页面，/ws 提供实时数据与阈值下发 */
esp_err_t app_web_init(void);

/* 周期推送任务：每 CONFIG_APP_WEB_PUSH_MS 向所有 WebSocket 客户端推送 env */
void app_web_task(void *arg);

/* 阈值读写：写入前校验并持久化到 NVS */
esp_err_t app_web_threshold_get(app_threshold_t *out);
esp_err_t app_web_threshold_set(const app_threshold_t *in);

/* 设备标识：Wi-Fi STA MAC 后 3 字节，6 位十六进制 */
const char *app_web_device_id(void);

/* 构造 env / ack 消息（调用方 free）：WebSocket 与 MQTT 共用同一份字段 */
char *app_web_build_env_json(void);
char *app_web_build_ack_json(bool ok, const char *error);

#ifdef __cplusplus
}
#endif
