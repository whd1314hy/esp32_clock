idf_component_register(
    SRCS "app_weather.c" "provider_openmeteo.c"
    INCLUDE_DIRS "include"
    REQUIRES
        common_utils
        app_wifi
        app_time
        esp_http_client
        mbedtls
)
