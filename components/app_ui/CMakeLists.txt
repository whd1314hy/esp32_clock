idf_component_register(
    SRCS "app_ui.c" "ui_pages.c" "ui_icons.c"
    INCLUDE_DIRS "include"
    REQUIRES
        common_utils
        bsp_display
        bsp_button
        app_time
        app_weather
)
