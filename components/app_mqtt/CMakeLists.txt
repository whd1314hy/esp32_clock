idf_component_register(
    SRCS "app_mqtt.c"
    INCLUDE_DIRS "include"
    REQUIRES
        app_web
        app_wifi
        espressif__cjson
        mbedtls
        mqtt
)
