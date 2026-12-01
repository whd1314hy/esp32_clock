idf_component_register(
    SRCS "app_env.c"
    INCLUDE_DIRS "include"
    REQUIRES
        common_utils
        bsp_dht11
        esp_timer
)
