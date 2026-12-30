#include "motor_bus.h"
#include "usart.h"

/* 保持单一任务拥有 USART2/6。固定长度应答，收发均有截止时间。 */
#if ROBOT_MOTOR_OUTPUT
static ZdtResult transfer(void *port, const uint8_t *tx, size_t n, uint8_t *rx, size_t len)
{
    UART_HandleTypeDef *u = port;
    __HAL_UART_CLEAR_FLAG(u, UART_CLEAR_OREF | UART_CLEAR_PEF | UART_CLEAR_NEF | UART_CLEAR_FEF);
    __HAL_UART_SEND_REQ(u, UART_RXDATA_FLUSH_REQUEST);
    HAL_StatusTypeDef st = HAL_UART_Transmit(u, (uint8_t *)tx, n, 5);
    if (st == HAL_OK) st = HAL_UART_Receive(u, rx, len, 8);
    if (st == HAL_TIMEOUT) return ZDT_TIMEOUT;
    return st == HAL_OK ? ZDT_OK : ZDT_IO;
}
static const ZdtMotor axes[] = {{transfer, &huart6, LEFT_ID},
                                {transfer, &huart6, RIGHT_ID},
                                {transfer, &huart2, YAW_ID},
                                {transfer, &huart2, PITCH_ID}};
static bool enabled;
static int16_t last_left, last_right;
#endif

bool MotorBus_Init(void)
{
#if ROBOT_MOTOR_OUTPUT
    return HAL_UARTEx_EnableFifoMode(&huart2) == HAL_OK &&
           HAL_UARTEx_EnableFifoMode(&huart6) == HAL_OK;
#else
    return true;
#endif
}

ZdtResult MotorBus_Stop(void)
{
    ZdtResult result = ZDT_OK;
#if ROBOT_MOTOR_OUTPUT
    /* 即使第一轴无应答也要尝试停止其他轴。 */
    for (unsigned i = 0; i < 4; i++)
    {
        ZdtResult r = Zdt_Stop(&axes[i]);
        if (r != ZDT_OK) result = r;
    }
    for (unsigned i = 0; i < 4; i++)
    {
        ZdtResult r = Zdt_Enable(&axes[i], false);
        if (r != ZDT_OK) result = r;
    }
    enabled = false;
    last_left = last_right = 0;
#endif
    return result;
}

ZdtResult MotorBus_HomeMove(bool backoff)
{
#if ROBOT_MOTOR_OUTPUT
    _Static_assert(HOME_DIRECTION == 1 || HOME_DIRECTION == -1, "invalid home direction");
    _Static_assert(HOME_SEEK_PULSES > 0 && HOME_RELEASE_PULSES > 0, "invalid travel");
    if (enabled) return ZDT_REJECT;
    ZdtResult r = Zdt_Enable(&axes[2], true);
    if (r != ZDT_OK) return r;
    int32_t pulses = backoff ? -HOME_RELEASE_PULSES : HOME_SEEK_PULSES;
    return Zdt_Relative(&axes[2], pulses * HOME_DIRECTION * YAW_SIGN, HOME_SEEK_RPM, MOTOR_ACC);
#else
    (void)backoff;
    return ZDT_REJECT;
#endif
}

ZdtResult MotorBus_HomeStop(void)
{
#if ROBOT_MOTOR_OUTPUT
    ZdtResult stop = Zdt_Stop(&axes[2]);
    ZdtResult off = Zdt_Enable(&axes[2], false);
    return stop != ZDT_OK ? stop : off;
#else
    return ZDT_OK;
#endif
}

ZdtResult MotorBus_HomeZero(void)
{
#if ROBOT_MOTOR_OUTPUT
    return Zdt_ResetPositionToZero(&axes[2]);
#else
    return ZDT_REJECT;
#endif
}

ZdtResult MotorBus_Apply(const Setpoint *s, bool active)
{
#if ROBOT_MOTOR_OUTPUT
    if (!active) return enabled ? MotorBus_Stop() : ZDT_OK;
    ZdtResult r = ZDT_OK;
    if (!enabled)
    {
        for (unsigned i = 0; i < 4; i++)
        {
            r = Zdt_Enable(&axes[i], true);
            if (r != ZDT_OK) goto fail;
        }
        enabled = true;
    }
    if (s->left != last_left || s->right != last_right)
    {
        r = Zdt_Speed(&axes[0], s->left * LEFT_SIGN, MOTOR_ACC);
        if (r != ZDT_OK) goto fail;
        r = Zdt_Speed(&axes[1], s->right * RIGHT_SIGN, MOTOR_ACC);
        if (r != ZDT_OK) goto fail;
        last_left = s->left;
        last_right = s->right;
    }
    if (s->step.x)
    {
        r = Zdt_Relative(&axes[2], s->step.x * YAW_SIGN, GIMBAL_RPM, MOTOR_ACC);
        if (r != ZDT_OK) goto fail;
    }
    if (s->step.y)
    {
        r = Zdt_Relative(&axes[3], s->step.y * PITCH_SIGN, GIMBAL_RPM, MOTOR_ACC);
        if (r != ZDT_OK) goto fail;
    }
    return ZDT_OK;
fail:
    (void)MotorBus_Stop();
    return r;
#else
    (void)s;
    (void)active;
    return ZDT_OK;
#endif
}
