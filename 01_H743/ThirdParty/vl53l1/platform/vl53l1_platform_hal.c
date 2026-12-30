#include "vl53l1_platform.h"
#include "i2c.h"

#include <string.h>

#define VL53L1_I2C_TIMEOUT_MS  25U

static uint8_t dwt_ready;

static void platform_dwt_init(void)
{
  if (dwt_ready == 0U)
  {
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    /* Do not reset the system cycle counter. */
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    dwt_ready = 1U;
  }
}

static HAL_StatusTypeDef write_registers(VL53L1_DEV dev, uint16_t reg,
                                         uint8_t *data, uint16_t count)
{
  return HAL_I2C_Mem_Write(dev->I2cHandle, dev->I2cDevAddr, reg,
                           I2C_MEMADD_SIZE_16BIT, data, count,
                           VL53L1_I2C_TIMEOUT_MS);
}

static HAL_StatusTypeDef read_registers(VL53L1_DEV dev, uint16_t reg,
                                        uint8_t *data, uint16_t count)
{
  return HAL_I2C_Mem_Read(dev->I2cHandle, dev->I2cDevAddr, reg,
                          I2C_MEMADD_SIZE_16BIT, data, count,
                          VL53L1_I2C_TIMEOUT_MS);
}

VL53L1_Error VL53L1_CommsInitialise(VL53L1_Dev_t *pdev,
                                    uint8_t comms_type,
                                    uint16_t comms_speed_khz)
{
  (void)comms_type;
  (void)comms_speed_khz;
  return (pdev->I2cHandle != NULL) ? VL53L1_ERROR_NONE : VL53L1_ERROR_CONTROL_INTERFACE;
}

VL53L1_Error VL53L1_CommsClose(VL53L1_Dev_t *pdev)
{
  (void)pdev;
  return VL53L1_ERROR_NONE;
}

VL53L1_Error VL53L1_WriteMulti(VL53L1_DEV Dev, uint16_t index,
                               uint8_t *pdata, uint32_t count)
{
  if ((count == 0U) || (count > 0xFFFFU)) return VL53L1_ERROR_INVALID_PARAMS;
  return (write_registers(Dev, index, pdata, (uint16_t)count) == HAL_OK) ?
         VL53L1_ERROR_NONE : VL53L1_ERROR_CONTROL_INTERFACE;
}

VL53L1_Error VL53L1_ReadMulti(VL53L1_DEV Dev, uint16_t index,
                              uint8_t *pdata, uint32_t count)
{
  if ((count == 0U) || (count > 0xFFFFU)) return VL53L1_ERROR_INVALID_PARAMS;
  return (read_registers(Dev, index, pdata, (uint16_t)count) == HAL_OK) ?
         VL53L1_ERROR_NONE : VL53L1_ERROR_CONTROL_INTERFACE;
}

VL53L1_Error VL53L1_WrByte(VL53L1_DEV Dev, uint16_t index, uint8_t data)
{
  return VL53L1_WriteMulti(Dev, index, &data, 1U);
}

VL53L1_Error VL53L1_WrWord(VL53L1_DEV Dev, uint16_t index, uint16_t data)
{
  uint8_t bytes[2];
  bytes[0] = (uint8_t)(data >> 8);
  bytes[1] = (uint8_t)data;
  return VL53L1_WriteMulti(Dev, index, bytes, 2U);
}

VL53L1_Error VL53L1_WrDWord(VL53L1_DEV Dev, uint16_t index, uint32_t data)
{
  uint8_t bytes[4];
  bytes[0] = (uint8_t)(data >> 24);
  bytes[1] = (uint8_t)(data >> 16);
  bytes[2] = (uint8_t)(data >> 8);
  bytes[3] = (uint8_t)data;
  return VL53L1_WriteMulti(Dev, index, bytes, 4U);
}

VL53L1_Error VL53L1_UpdateByte(VL53L1_DEV Dev, uint16_t index,
                               uint8_t AndData, uint8_t OrData)
{
  uint8_t value;
  VL53L1_Error status = VL53L1_RdByte(Dev, index, &value);
  if (status != VL53L1_ERROR_NONE) return status;
  value = (uint8_t)((value & AndData) | OrData);
  return VL53L1_WrByte(Dev, index, value);
}

VL53L1_Error VL53L1_RdByte(VL53L1_DEV Dev, uint16_t index, uint8_t *data)
{
  return VL53L1_ReadMulti(Dev, index, data, 1U);
}

VL53L1_Error VL53L1_RdWord(VL53L1_DEV Dev, uint16_t index, uint16_t *data)
{
  uint8_t bytes[2];
  VL53L1_Error status = VL53L1_ReadMulti(Dev, index, bytes, 2U);
  if (status == VL53L1_ERROR_NONE) *data = (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
  return status;
}

VL53L1_Error VL53L1_RdDWord(VL53L1_DEV Dev, uint16_t index, uint32_t *data)
{
  uint8_t bytes[4];
  VL53L1_Error status = VL53L1_ReadMulti(Dev, index, bytes, 4U);
  if (status == VL53L1_ERROR_NONE)
  {
    *data = ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
            ((uint32_t)bytes[2] << 8) | bytes[3];
  }
  return status;
}

VL53L1_Error VL53L1_GetTickCount(uint32_t *ptick_count_ms)
{
  *ptick_count_ms = HAL_GetTick();
  return VL53L1_ERROR_NONE;
}

VL53L1_Error VL53L1_GetTimerFrequency(int32_t *ptimer_freq_hz)
{
  *ptimer_freq_hz = 1000;
  return VL53L1_ERROR_NONE;
}

VL53L1_Error VL53L1_WaitMs(VL53L1_Dev_t *pdev, int32_t wait_ms)
{
  (void)pdev;
  if (wait_ms > 0) HAL_Delay((uint32_t)wait_ms);
  return VL53L1_ERROR_NONE;
}

VL53L1_Error VL53L1_WaitUs(VL53L1_Dev_t *pdev, int32_t wait_us)
{
  uint32_t start;
  uint32_t cycles;
  (void)pdev;
  if (wait_us <= 0) return VL53L1_ERROR_NONE;
  platform_dwt_init();
  start = DWT->CYCCNT;
  cycles = (SystemCoreClock / 1000000U) * (uint32_t)wait_us;
  while ((uint32_t)(DWT->CYCCNT - start) < cycles) { }
  return VL53L1_ERROR_NONE;
}

VL53L1_Error VL53L1_WaitValueMaskEx(VL53L1_Dev_t *pdev,
                                    uint32_t timeout_ms, uint16_t index,
                                    uint8_t value, uint8_t mask,
                                    uint32_t poll_delay_ms)
{
  uint32_t start = HAL_GetTick();
  uint8_t current = 0U;
  VL53L1_Error status;

  do
  {
    status = VL53L1_RdByte(pdev, index, &current);
    if (status != VL53L1_ERROR_NONE) return status;
    if ((current & mask) == value) return VL53L1_ERROR_NONE;
    if (poll_delay_ms != 0U) HAL_Delay(poll_delay_ms);
  } while ((HAL_GetTick() - start) < timeout_ms);

  return VL53L1_ERROR_TIME_OUT;
}
