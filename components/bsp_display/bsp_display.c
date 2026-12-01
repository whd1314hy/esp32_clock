#include "bsp_display.h"

#include <string.h>

#include "driver/i2c_master.h"
#include "esp32_hw_i2c.h"
#include "esp32_hw_spi.h"
#include "esp_log.h"

static const char *TAG = "bsp_display";

static u8g2_t s_u8g2;
static bool s_ready;

#if !CONFIG_APP_DISPLAY_IFACE_SPI
static u8g2_esp32_i2c_ctx_t s_i2c_ctx;
#endif

#if CONFIG_APP_DISPLAY_IFACE_SPI
static u8g2_esp32_spi_ctx_t s_spi_ctx;
#endif

#if !CONFIG_APP_DISPLAY_IFACE_SPI
/*
 * 开机探测 OLED 地址。SSD1306 的 I2C 地址由 DC/SA0 电平决定：
 * 0x3C（DC=0）或 0x3D（DC=1）。探测失败时打印接线排查提示。
 */
static uint8_t probe_display_address(uint8_t preferred)
{
    uint8_t alternate = preferred;
    if (preferred == 0x3C) {
        alternate = 0x3D;
    } else if (preferred == 0x3D) {
        alternate = 0x3C;
    }

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = CONFIG_APP_DISPLAY_I2C_PORT,
        .sda_io_num = CONFIG_APP_DISPLAY_SDA_GPIO,
        .scl_io_num = CONFIG_APP_DISPLAY_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .intr_priority = 0,
        .trans_queue_depth = 0,
        .flags.enable_internal_pullup = 1,
        .flags.allow_pd = 0,
    };

    i2c_master_bus_handle_t bus = NULL;
    esp_err_t err = i2c_new_master_bus(&bus_cfg, &bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "临时 I2C 总线创建失败: %s", esp_err_to_name(err));
        return preferred;
    }

    bool preferred_ok = i2c_master_probe(bus, preferred, 50) == ESP_OK;
    bool alternate_ok = false;
    if (!preferred_ok && alternate != preferred) {
        alternate_ok = i2c_master_probe(bus, alternate, 50) == ESP_OK;
    }
    i2c_del_master_bus(bus);

    if (preferred_ok) {
        ESP_LOGI(TAG, "OLED 应答地址 0x%02X", preferred);
        return preferred;
    }
    if (alternate_ok) {
        ESP_LOGW(TAG, "0x%02X 无应答，改用 0x%02X（DC/SA0 电平不同）", preferred, alternate);
        return alternate;
    }

    ESP_LOGE(TAG, "OLED 无应答（0x%02X/0x%02X）：请检查 VCC=3V3、GND、SDA=GPIO%d、SCL=GPIO%d；"
                  "7 针模块需切到 I2C 模式，CS 接 GND、DC 固定电平、RES 上拉到 3V3；"
                  "必要时加 4.7k 上拉或把 I2C 降到 100kHz",
             preferred, alternate, CONFIG_APP_DISPLAY_SDA_GPIO, CONFIG_APP_DISPLAY_SCL_GPIO);
    return preferred;
}
#endif

esp_err_t bsp_display_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    esp_err_t err = ESP_OK;

#if CONFIG_APP_DISPLAY_IFACE_SPI
    memset(&s_spi_ctx, 0, sizeof(s_spi_ctx));
    s_spi_ctx.cfg.host = CONFIG_APP_DISPLAY_SPI_HOST;
    s_spi_ctx.cfg.sclk_pin = CONFIG_APP_DISPLAY_SPI_SCLK_GPIO;
    s_spi_ctx.cfg.mosi_pin = CONFIG_APP_DISPLAY_SPI_MOSI_GPIO;
    s_spi_ctx.cfg.miso_pin = U8G2_ESP32_PIN_UNUSED;
    s_spi_ctx.cfg.cs_pin = CONFIG_APP_DISPLAY_SPI_CS_GPIO;
    s_spi_ctx.cfg.dc_pin = CONFIG_APP_DISPLAY_SPI_DC_GPIO;
    s_spi_ctx.cfg.reset_pin = CONFIG_APP_DISPLAY_SPI_RESET_GPIO;
    s_spi_ctx.cfg.spi_mode = 0;
    s_spi_ctx.cfg.clock_hz = CONFIG_APP_DISPLAY_SPI_CLK_HZ;
    s_spi_ctx.cfg.queue_size = 1;

    err = u8g2_esp32_spi_set_default_context(&s_spi_ctx);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "set spi context failed: %s", esp_err_to_name(err));
        return err;
    }

    u8g2_Setup_ssd1306_128x64_noname_f(&s_u8g2, U8G2_R0,
                                       u8x8_byte_esp32_hw_spi,
                                       u8x8_gpio_and_delay_esp32_spi);
#else
    uint8_t addr7 = probe_display_address((uint8_t)CONFIG_APP_DISPLAY_I2C_ADDR);

    memset(&s_i2c_ctx, 0, sizeof(s_i2c_ctx));
    s_i2c_ctx.cfg.i2c_port = CONFIG_APP_DISPLAY_I2C_PORT;
    s_i2c_ctx.cfg.sda_pin = CONFIG_APP_DISPLAY_SDA_GPIO;
    s_i2c_ctx.cfg.scl_pin = CONFIG_APP_DISPLAY_SCL_GPIO;
    s_i2c_ctx.cfg.clk_hz = CONFIG_APP_DISPLAY_I2C_CLK_HZ;
    s_i2c_ctx.cfg.dev_addr_7bit = addr7;
    s_i2c_ctx.cfg.timeout_ms = 1000;
    s_i2c_ctx.cfg.reset_pin = CONFIG_APP_DISPLAY_RESET_GPIO;

    err = u8g2_esp32_i2c_set_default_context(&s_i2c_ctx);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "set i2c context failed: %s", esp_err_to_name(err));
        return err;
    }

    u8g2_Setup_ssd1306_i2c_128x64_noname_f(&s_u8g2, U8G2_R0,
                                           u8x8_byte_esp32_hw_i2c,
                                           u8x8_gpio_and_delay_esp32_i2c);
    /* u8g2 使用 8 位地址（7 位左移 1 位） */
    u8x8_SetI2CAddress(&s_u8g2.u8x8, (uint8_t)(addr7 << 1));
#endif

    u8g2_InitDisplay(&s_u8g2);
    u8g2_SetPowerSave(&s_u8g2, 0);
    u8g2_ClearBuffer(&s_u8g2);
    u8g2_SendBuffer(&s_u8g2);

    s_ready = true;

#if CONFIG_APP_DISPLAY_IFACE_SPI
    ESP_LOGI(TAG, "SSD1306 SPI ready (host=%d SCLK=%d MOSI=%d CS=%d DC=%d RES=%d %dHz)",
             CONFIG_APP_DISPLAY_SPI_HOST, CONFIG_APP_DISPLAY_SPI_SCLK_GPIO,
             CONFIG_APP_DISPLAY_SPI_MOSI_GPIO, CONFIG_APP_DISPLAY_SPI_CS_GPIO,
             CONFIG_APP_DISPLAY_SPI_DC_GPIO, CONFIG_APP_DISPLAY_SPI_RESET_GPIO,
             CONFIG_APP_DISPLAY_SPI_CLK_HZ);
#else
    ESP_LOGI(TAG, "SSD1306 I2C ready (SDA=%d SCL=%d addr=0x%02X reset=%d)",
             CONFIG_APP_DISPLAY_SDA_GPIO, CONFIG_APP_DISPLAY_SCL_GPIO,
             addr7, CONFIG_APP_DISPLAY_RESET_GPIO);
#endif
    return ESP_OK;
}

u8g2_t *bsp_display_u8g2(void)
{
    return &s_u8g2;
}

void bsp_display_flush(void)
{
    if (s_ready) {
        u8g2_SendBuffer(&s_u8g2);
    }
}

void bsp_display_power(bool on)
{
    if (s_ready) {
        u8g2_SetPowerSave(&s_u8g2, on ? 0 : 1);
    }
}
