#ifndef AHT30_H
#define AHT30_H

#include "stm32g0xx_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 阻塞读取一组温湿度。上电至少等待本工程预留的 150 ms 后在主循环调用。
 * @param bus 已初始化的 I²C 句柄，本板传入 &hi2c1。
 * @param temperature10 温度输出，单位 0.1 °C，例如 -35 表示 -3.5 °C。
 * @param humidity10 相对湿度输出，单位 0.1 %RH，例如 658 表示 65.8 %RH。
 * @return HAL_OK 表示两个输出均有效。出错、忙或超时时不改写输出，调用方应检查返回值。
 * @note 内部调用 HAL_Delay 并轮询传感器，不能在显示中断中调用。
 */
HAL_StatusTypeDef AHT30_Read(I2C_HandleTypeDef *bus, int16_t *temperature10, uint16_t *humidity10);

#ifdef __cplusplus
}
#endif

#endif /* AHT30_H */
