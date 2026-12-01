idf_component_register(
    SRCS "app_time.c"
    INCLUDE_DIRS "include"
    REQUIRES
        common_utils
        lwip
        esp_timer
)
