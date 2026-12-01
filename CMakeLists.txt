cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32s3_desk_clock)

# nixy4/u8g2 的 port 源码包含 "driver/gpio.h"，但其 CMakeLists 未声明 esp_driver_gpio。
# ESP-IDF 6.x 中该头文件位于 esp_driver_gpio 组件，这里补充头文件搜索路径。
if(TARGET __idf_nixy4__u8g2)
    target_include_directories(__idf_nixy4__u8g2 PRIVATE
        "$ENV{IDF_PATH}/components/esp_driver_gpio/include")
endif()
