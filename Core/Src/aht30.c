#include "aht30.h"

#define AHT30_ADDRESS       (0x38U << 1)
#define AHT30_TIMEOUT_MS    20U
#define AHT30_BUSY          0x80U
#define AHT30_READY_MASK    0x18U
#define AHT30_SCALE         (1L << 20)

static uint8_t AHT30_Crc8(const uint8_t *frame)
{
  uint8_t crc = 0xFFU;
  uint32_t i, bit;

  for (i = 0; i < 6U; ++i)
  {
    crc ^= frame[i];
    for (bit = 0; bit < 8U; ++bit)
    {
      crc = (uint8_t)((crc << 1) ^ ((crc & 0x80U) ? 0x31U : 0U));
    }
  }
  return crc;
}

static HAL_StatusTypeDef AHT30_WaitIdle(I2C_HandleTypeDef *bus, uint8_t *status)
{
  HAL_StatusTypeDef result;
  uint32_t attempt;

  /* The HAL generates the read address byte (0x71). */
  for (attempt = 0; attempt < 9U; ++attempt)
  {
    if (attempt != 0U)
    {
      HAL_Delay(5U);
    }
    result = HAL_I2C_Master_Receive(bus, AHT30_ADDRESS, status, 1U, AHT30_TIMEOUT_MS);
    if (result != HAL_OK || (*status & AHT30_BUSY) == 0U)
    {
      return result;
    }
  }
  return HAL_TIMEOUT;
}

static HAL_StatusTypeDef AHT30_RestoreCalibration(I2C_HandleTypeDef *bus)
{
  static const uint8_t registers[] = {0x1BU, 0x1CU, 0x1EU};
  HAL_StatusTypeDef result;
  uint32_t i;
  uint8_t data[3];

  for (i = 0; i < sizeof(registers); ++i)
  {
    data[0] = registers[i];
    data[1] = 0U;
    data[2] = 0U;
    result = HAL_I2C_Master_Transmit(bus, AHT30_ADDRESS, data, 3U, AHT30_TIMEOUT_MS);
    if (result != HAL_OK)
    {
      return result;
    }
    HAL_Delay(5U);
    result = HAL_I2C_Master_Receive(bus, AHT30_ADDRESS, data, 3U, AHT30_TIMEOUT_MS);
    if (result != HAL_OK)
    {
      return result;
    }
    HAL_Delay(10U);
    /* Write back the two calibration bytes returned by the sensor. */
    data[0] = 0xB0U | registers[i];
    result = HAL_I2C_Master_Transmit(bus, AHT30_ADDRESS, data, 3U, AHT30_TIMEOUT_MS);
    if (result != HAL_OK)
    {
      return result;
    }
    HAL_Delay(5U);
  }
  HAL_Delay(10U);
  return HAL_OK;
}

HAL_StatusTypeDef AHT30_Read(I2C_HandleTypeDef *bus, int16_t *temperature10, uint16_t *humidity10)
{
  uint8_t trigger[] = {0xACU, 0x33U, 0x00U};
  uint8_t status, frame[7];
  HAL_StatusTypeDef result;
  uint32_t rawHumidity;
  int32_t rawTemperature, scaled;

  if (bus == NULL || temperature10 == NULL || humidity10 == NULL)
  {
    return HAL_ERROR;
  }

  result = AHT30_WaitIdle(bus, &status);
  if (result != HAL_OK)
  {
    return result;
  }
  if ((status & AHT30_READY_MASK) != AHT30_READY_MASK)
  {
    result = AHT30_RestoreCalibration(bus);
    if (result != HAL_OK)
    {
      return result;
    }
    result = AHT30_WaitIdle(bus, &status);
    if (result != HAL_OK)
    {
      return result;
    }
    if ((status & AHT30_READY_MASK) != AHT30_READY_MASK)
    {
      return HAL_ERROR;
    }
  }

  HAL_Delay(10U);
  result = HAL_I2C_Master_Transmit(bus, AHT30_ADDRESS, trigger, sizeof(trigger), AHT30_TIMEOUT_MS);
  if (result != HAL_OK)
  {
    return result;
  }
  HAL_Delay(80U);
  result = AHT30_WaitIdle(bus, &status);
  if (result != HAL_OK)
  {
    return result;
  }
  result = HAL_I2C_Master_Receive(bus, AHT30_ADDRESS, frame, sizeof(frame), AHT30_TIMEOUT_MS);
  if (result != HAL_OK)
  {
    return result;
  }
  if (AHT30_Crc8(frame) != frame[6] || (frame[0] & AHT30_READY_MASK) != AHT30_READY_MASK)
  {
    return HAL_ERROR;
  }
  if ((frame[0] & AHT30_BUSY) != 0U)
  {
    return HAL_BUSY;
  }

  rawHumidity = ((uint32_t)frame[1] << 12) | ((uint32_t)frame[2] << 4) | (frame[3] >> 4);
  rawTemperature = ((int32_t)(frame[3] & 0x0FU) << 16) | ((int32_t)frame[4] << 8) | frame[5];
  /* Apply the offset before rounding so negative ties round away from zero. */
  scaled = rawTemperature * 2000L - 500L * AHT30_SCALE;
  scaled += (scaled < 0) ? -(AHT30_SCALE / 2) : (AHT30_SCALE / 2);
  *temperature10 = (int16_t)(scaled / AHT30_SCALE);
  *humidity10 = (uint16_t)((rawHumidity * 1000U + AHT30_SCALE / 2) / AHT30_SCALE);
  return HAL_OK;
}
