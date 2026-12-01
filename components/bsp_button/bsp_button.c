#include "bsp_button.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

static const char *TAG = "bsp_button";

static QueueHandle_t s_edge_q;
static bool s_ready;

static void IRAM_ATTR button_isr(void *arg)
{
    uint8_t v = 1;
    BaseType_t high_task_woken = pdFALSE;

    if (s_edge_q != NULL) {
        xQueueSendFromISR(s_edge_q, &v, &high_task_woken);
    }
    if (high_task_woken) {
        portYIELD_FROM_ISR();
    }
}

esp_err_t bsp_button_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    s_edge_q = xQueueCreate(8, sizeof(uint8_t));
    if (s_edge_q == NULL) {
        return ESP_ERR_NO_MEM;
    }

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << CONFIG_APP_BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    esp_err_t err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "install isr service failed: %s", esp_err_to_name(err));
        return err;
    }

    err = gpio_isr_handler_add(CONFIG_APP_BUTTON_GPIO, button_isr, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "add isr handler failed: %s", esp_err_to_name(err));
        return err;
    }

    s_ready = true;
    ESP_LOGI(TAG, "BOOT button ready on GPIO%d", CONFIG_APP_BUTTON_GPIO);
    return ESP_OK;
}

bool bsp_button_wait_edge(uint32_t timeout_ms)
{
    if (s_edge_q == NULL) {
        return false;
    }

    uint8_t v;
    TickType_t ticks = (timeout_ms == UINT32_MAX) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xQueueReceive(s_edge_q, &v, ticks) == pdTRUE;
}

int bsp_button_level(void)
{
    return gpio_get_level(CONFIG_APP_BUTTON_GPIO);
}

void bsp_button_flush(void)
{
    if (s_edge_q != NULL) {
        xQueueReset(s_edge_q);
    }
}
