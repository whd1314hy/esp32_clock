idf_component_register(
    SRCS "app_web.c"
    INCLUDE_DIRS "include"
    EMBED_FILES "web/index.html"
    REQUIRES
        common_utils
        esp_http_server
        esp_timer
        esp_app_format
        espressif__cjson
        nvs_flash
)
