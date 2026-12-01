#include "bsp_dht11.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bsp_dht11";

/* 起始信号低电平 18~20ms；释放后传感器 20~40us 内响应 */
#define DHT11_START_LOW_MS 20

/* 响应与每个 bit 的超时上限（响应 20~40us，单段 20~90us） */
#define DHT11_EDGE_TIMEOUT_US 100
#define DHT11_RESPONSE_TIMEOUT_US 200

/* 高电平 26~28us 为 0，70us 为 1，50us 作为判决门限 */
#define DHT11_BIT_THRESHOLD_US 50

/* 两次读取最小间隔，DHT11 要求 ≥1s */
#define DHT11_MIN_INTERVAL_US 1000000

static int s_gpio = -1;
static int s_idle_level = -1;
static int64_t s_last_read_us;
static portMUX_TYPE s_timing_mux = portMUX_INITIALIZER_UNLOCKED;

/* 等待引脚到达指定电平，超时返回 -1（仅在关闭中断的临界区内调用） */
static int wait_level(int level, int64_t timeout_us)
{
    int64_t start = esp_timer_get_time();

    while (gpio_get_level(s_gpio) != level) {
        if (esp_timer_get_time() - start > timeout_us) {
            return -1;
        }
    }
    return 0;
}

esp_err_t bsp_dht11_init(int gpio_num)
{
    if (gpio_num < 0 || gpio_num >= GPIO_NUM_MAX) {
        return ESP_ERR_INVALID_ARG;
    }

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << gpio_num,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gpio%d config failed: %s", gpio_num, esp_err_to_name(err));
        return err;
    }

    s_gpio = gpio_num;
    s_last_read_us = 0;
    s_idle_level = gpio_get_level(gpio_num);
    ESP_LOGI(TAG, "ready on GPIO%d, idle bus=%d", gpio_num, s_idle_level);
    return ESP_OK;
}

int bsp_dht11_bus_level(void)
{
    return s_idle_level;
}

esp_err_t bsp_dht11_read(int8_t *temp_c, uint8_t *humidity)
{
    if (s_gpio < 0 || temp_c == NULL || humidity == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 传感器两次采样至少间隔 1s，不足则补齐，避免连续请求导致不应答 */
    int64_t now_us = esp_timer_get_time();
    if (s_last_read_us != 0 && now_us - s_last_read_us < DHT11_MIN_INTERVAL_US) {
        uint32_t wait_ms =
            (uint32_t)((DHT11_MIN_INTERVAL_US - (now_us - s_last_read_us)) / 1000) + 1;
        vTaskDelay(pdMS_TO_TICKS(wait_ms));
    }
    s_last_read_us = esp_timer_get_time();

    /* 记录驱动前的总线空闲电平，便于日志区分硬件问题 */
    s_idle_level = gpio_get_level(s_gpio);

    /* 起始信号：推挽拉低 20ms；随后在临界区内推挽拉高 30us 再切回输入。
     * 不使用开漏释放，避免 100k∥45k 弱上拉导致释放沿过缓、传感器识别不到起始信号。 */
    gpio_set_pull_mode(s_gpio, GPIO_PULLUP_ONLY);
    gpio_set_direction(s_gpio, GPIO_MODE_OUTPUT);
    gpio_set_level(s_gpio, 0);
    vTaskDelay(pdMS_TO_TICKS(DHT11_START_LOW_MS));

    uint8_t data[5] = {0};
    esp_err_t err = ESP_ERR_TIMEOUT;

    portENTER_CRITICAL(&s_timing_mux);

    gpio_set_level(s_gpio, 1);
    esp_rom_delay_us(30);
    gpio_set_direction(s_gpio, GPIO_MODE_INPUT);

    /* 响应：拉低 80us -> 拉高 80us -> 拉低 80us，随后进入 40bit 数据 */
    if (wait_level(0, DHT11_RESPONSE_TIMEOUT_US) == 0 &&
        wait_level(1, DHT11_EDGE_TIMEOUT_US) == 0 &&
        wait_level(0, DHT11_EDGE_TIMEOUT_US) == 0) {
        err = ESP_OK;

        for (int i = 0; i < 40; i++) {
            /* 每 bit 以 50us 低电平开始，高电平宽度决定 0/1 */
            if (wait_level(1, DHT11_EDGE_TIMEOUT_US) != 0) {
                err = ESP_ERR_TIMEOUT;
                break;
            }

            int64_t high_start = esp_timer_get_time();
            if (wait_level(0, DHT11_EDGE_TIMEOUT_US) != 0) {
                err = ESP_ERR_TIMEOUT;
                break;
            }

            data[i / 8] <<= 1;
            if (esp_timer_get_time() - high_start > DHT11_BIT_THRESHOLD_US) {
                data[i / 8] |= 1;
            }
        }
    }

    portEXIT_CRITICAL(&s_timing_mux);

    if (err != ESP_OK) {
        return err;
    }

    uint8_t checksum = (uint8_t)(data[0] + data[1] + data[2] + data[3]);
    if (checksum != data[4]) {
        return ESP_ERR_INVALID_CRC;
    }

    /* data[0]=湿度整数, data[1]=湿度小数(DHT11 恒 0),
     * data[2]=温度整数, data[3]=温度小数(DHT11 恒 0) */
    *humidity = data[0];
    *temp_c = (int8_t)data[2];
    return ESP_OK;
}
