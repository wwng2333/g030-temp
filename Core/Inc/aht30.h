#ifndef AHT30_H
#define AHT30_H

#include "stm32g0xx_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Call from the main loop after the 150 ms power-up delay.
 * HAL_OK updates both outputs in tenths of degrees Celsius and tenths of %RH.
 * On failure both outputs retain their previous values.
 */
HAL_StatusTypeDef AHT30_Read(I2C_HandleTypeDef *bus, int16_t *temperature10, uint16_t *humidity10);

#ifdef __cplusplus
}
#endif

#endif /* AHT30_H */
