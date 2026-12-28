#include "aht30.h"

/* 本板 I²C1 使用 PB8/SCL、PB9/SDA。HAL 要求将 7 位地址左移一位，
 * 最低位由收发函数补上，线上写地址为 0x70，读地址为 0x71。
 * 20 ms 限制单次总线操作，传感器转换另计。 */
#define AHT30_ADDRESS       (0x38U << 1)
#define AHT30_TIMEOUT_MS    20U
/* 状态字 bit7 为 1 表示忙。本驱动要求 bit4、bit3 均置位才视为就绪。
 * 每个测量值占 20 位，归一化时除以 2 的 20 次方。 */
#define AHT30_BUSY          0x80U
#define AHT30_READY_MASK    0x18U
#define AHT30_SCALE         (1L << 20)

/* CRC-8 覆盖状态字和 5 个数据字节，不含末尾的校验字节。
 * 初值 0xFF，高位先行。每轮检查移位前的最高位，若为 1，
 * 左移后异或多项式 0x31（x^8 + x^5 + x^4 + 1 省略最高项）。 */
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

  /* 先读一次状态，仍忙时再间隔 5 ms 重试，最多 9 次。
   * 通信失败立即返回 HAL 错误，连续忙才在循环结束后返回超时。 */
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

/* 仅在状态检查未通过时尝试恢复传感器内部校准寄存器。
 * 逐个发出寄存器号和两个零，读回三个字节，再保留后两个字节写回。
 * 此流程不涉及用户测量偏差补偿。 */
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
    /* 只替换首字节为写回命令，依次得到 0xBB、0xBC、0xBE。 */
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
  /* 一次测量同时取得温度与湿度。0xAC 是触发命令，后两个字节是参数。 */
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
    /* 恢复后重新读状态。即使写入成功，也要确认芯片已就绪。 */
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
  /* 先让芯片完成大部分转换，再检查忙位，避免固定延时后直接取数。 */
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
  /* 整帧校验通过且状态有效后再计算，避免只更新温度或湿度中的一个。 */
  if (AHT30_Crc8(frame) != frame[6] || (frame[0] & AHT30_READY_MASK) != AHT30_READY_MASK)
  {
    return HAL_ERROR;
  }
  if ((frame[0] & AHT30_BUSY) != 0U)
  {
    return HAL_BUSY;
  }

  /* 7 字节帧按高位在前排列，H 为湿度，T 为温度。
   * 下标      0       1         2          3          4        5       6
   * 内容     状态   H[19:12]  H[11:4]  H[3:0]及T[19:16]  T[15:8]  T[7:0]  CRC
   * frame[3] 高四位归湿度，低四位归温度。移位前扩展到 32 位再按位或。 */
  rawHumidity = ((uint32_t)frame[1] << 12) | ((uint32_t)frame[2] << 4) | (frame[3] >> 4);
  rawTemperature = ((int32_t)(frame[3] & 0x0FU) << 16) | ((int32_t)frame[4] << 8) | frame[5];
  /* 定点换算，输出放大 10 倍，避免使用浮点数。
   * 温度 = T × 2000 / 2^20 - 500，湿度 = H × 1000 / 2^20。
   * 温度先合并偏移项再舍入。C 的有符号除法向零截断，故正数加半个分母，
   * 负数减半个分母，恰好一半时向远离零的方向取整。 */
  scaled = rawTemperature * 2000L - 500L * AHT30_SCALE;
  scaled += (scaled < 0) ? -(AHT30_SCALE / 2) : (AHT30_SCALE / 2);
  *temperature10 = (int16_t)(scaled / AHT30_SCALE);
  *humidity10 = (uint16_t)((rawHumidity * 1000U + AHT30_SCALE / 2) / AHT30_SCALE);
  return HAL_OK;
}
