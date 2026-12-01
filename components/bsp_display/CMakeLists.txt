idf_component_register(
    SRCS "bsp_display.c"
    INCLUDE_DIRS "include"
    REQUIRES nixy4__u8g2 esp_driver_i2c esp_driver_spi esp_driver_gpio
)
