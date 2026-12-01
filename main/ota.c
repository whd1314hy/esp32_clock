#include "ota.h"

#include <stdlib.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "ota";

static void ota_task(void *arg)
{
    char *url = (char *)arg;

    ESP_LOGI(TAG, "starting OTA: %s", url);

    esp_http_client_config_t http_cfg = {
        .url = url,
        .timeout_ms = 20000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = true,
    };
    esp_https_ota_config_t ota_cfg = {
        .http_config = &http_cfg,
    };

    esp_err_t err = esp_https_ota(&ota_cfg);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "firmware written, restarting");
        esp_restart();
    }

    ESP_LOGE(TAG, "OTA failed: %s", esp_err_to_name(err));
    free(url);
    vTaskDelete(NULL);
}

void app_ota_begin(const char *url)
{
    if (url == NULL || url[0] == '\0') {
        ESP_LOGW(TAG, "OTA URL is empty");
        return;
    }

    char *copy = strdup(url);
    if (copy == NULL) {
        return;
    }

    if (xTaskCreate(ota_task, "ota_task", 10240, copy, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "create ota task failed");
        free(copy);
    }
}
