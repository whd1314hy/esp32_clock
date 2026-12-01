#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化 DHT11 DATA 引脚（上拉输入，释放总线）
 *
 * 仅支持 3.3V 供电；模块自带上拉约 100k，内部上拉约 45k，
 * 建议外接 4.7k~10k 上拉到 3V3 以提高长线稳定性。
 *
 * @param gpio_num DATA 引脚编号
 * @return ESP_OK 成功
 */
esp_err_t bsp_dht11_init(int gpio_num);

/**
 * @brief 读取一次温湿度（DHT11 整数分辨率）
 *
 * 内部保证两次读取间隔不小于 1s。起始低电平 20ms 使用 vTaskDelay 让出 CPU，
 * 40bit 采样约 4~5ms 关闭当前核中断，应绑定到非 Wi-Fi 核调用。
 *
 * @param temp_c   输出温度，0~50 °C
 * @param humidity 输出湿度，20~90 %RH
 * @return ESP_OK；ESP_ERR_TIMEOUT（无响应/掉线）；ESP_ERR_INVALID_CRC（校验失败）；
 *         ESP_ERR_INVALID_ARG（未初始化或参数为空）
 */
esp_err_t bsp_dht11_read(int8_t *temp_c, uint8_t *humidity);

/**
 * @brief 获取最近一次读取前采样的总线空闲电平
 *
 * 用于区分硬件问题：1=总线空闲高（传感器未应答/接错脚/未供电），
 * 0=总线被拉低（短路、接反、传感器异常）。未初始化返回 -1。
 */
int bsp_dht11_bus_level(void);

#ifdef __cplusplus
}
#endif
