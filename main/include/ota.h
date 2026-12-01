#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* 在独立任务中执行 HTTPS OTA；成功后自动重启 */
void app_ota_begin(const char *url);

#ifdef __cplusplus
}
#endif
