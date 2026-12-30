#include "i2c.h"
#include "vl53l1_api.h"
#include "robot_tasks.h"
#include "cmsis_os2.h"
#include "FreeRTOS.h"
#include <string.h>

/* Only this task owns I2C1. PB8=SCL, PB9=SDA. Pull up both lines to 3.3 V.
 * The front VL53L1X must be calibrated with its installed cover glass. */
static VL53L1_Dev_t dev;
static VL53L1_RangingMeasurementData_t sample;

static bool start(void)
{
    memset(&dev, 0, sizeof dev);
    dev.I2cHandle = &hi2c1;
    dev.I2cDevAddr = 0x29u << 1;
    dev.comms_type = 1;
    dev.comms_speed_khz = 100;
    dev.new_data_ready_poll_duration_ms = 1;
    uint16_t model = 0;
    return VL53L1_WaitDeviceBooted(&dev) == 0 && VL53L1_RdWord(&dev, 0x010f, &model) == 0 &&
           model == 0xeacc && VL53L1_DataInit(&dev) == 0 && VL53L1_StaticInit(&dev) == 0 &&
           VL53L1_SetDistanceMode(&dev, VL53L1_DISTANCEMODE_LONG) == 0 &&
           VL53L1_SetMeasurementTimingBudgetMicroSeconds(&dev, 50000) == 0 &&
           VL53L1_SetInterMeasurementPeriodMilliSeconds(&dev, 65) == 0 &&
           VL53L1_StartMeasurement(&dev) == 0;
}
void Task_ToF(void *arg)
{
    (void)arg;
    for (;;)
    {
        Robot_UpdateRange(0);
        if (start())
        {
            uint32_t last = HAL_GetTick();
            bool warmup = true;
            for (;;)
            {
                uint8_t ready = 0;
                osDelay(pdMS_TO_TICKS(8));
                if (HAL_GetTick() - last >= RANGE_AGE_MS ||
                    VL53L1_GetMeasurementDataReady(&dev, &ready) != 0)
                    break;
                if (!ready) continue;
                if (VL53L1_GetRangingMeasurementData(&dev, &sample) != 0 ||
                    VL53L1_ClearInterruptAndStartMeasurement(&dev) != 0)
                    break;
                last = HAL_GetTick();
                int32_t mm = sample.RangeMilliMeter;
                bool valid = !warmup && sample.RangeStatus == 0 && mm >= 40 && mm <= 4000;
                warmup = false;
                Robot_UpdateRange(valid ? (uint16_t)mm : 0);
            }
            Robot_UpdateRange(0);
            (void)VL53L1_StopMeasurement(&dev);
        }
        /* Reconnect the sensor, never automatically restart motion. */
        osDelay(pdMS_TO_TICKS(600));
    }
}
