idf_component_register(
    SRCS "main.c" "ota.c"
    INCLUDE_DIRS "include"
    REQUIRES
        common_utils
        bsp_display
        bsp_button
        app_wifi
        app_time
        app_weather
        app_env
        app_web
        app_mqtt
        app_ui
        esp_app_format
        esp_https_ota
        app_update
        esp_http_client
        mbedtls
        nvs_flash
)
