/* UART4: PC10 TX, PC11 RX, 115200 8N1. */
#include "l610_port.h"
#include "usart.h"
#include "FreeRTOS.h"
#include "cmsis_os2.h"

uint32_t L610_PortNow(void)
{
    return HAL_GetTick();
}

void L610_PortFlush(void)
{
    __HAL_UART_CLEAR_FLAG(&huart4, UART_CLEAR_OREF | UART_CLEAR_FEF | UART_CLEAR_NEF);
    __HAL_UART_SEND_REQ(&huart4, UART_RXDATA_FLUSH_REQUEST);
}

L610Result L610_PortRead(uint8_t *byte)
{
    HAL_StatusTypeDef status = HAL_UART_Receive(&huart4, byte, 1, 2);
    if (status == HAL_OK) return L610_OK;
    if (status != HAL_TIMEOUT) return L610_UART_ERROR;
    osDelay(pdMS_TO_TICKS(1));
    return L610_TIMEOUT;
}

L610Result L610_PortWrite(const void *bytes, uint16_t count)
{
    /* 10 bits per byte, rounded up, plus a scheduling margin. */
    uint32_t timeout = 50u + (10000u * count + 115199u) / 115200u;
    HAL_StatusTypeDef status = HAL_UART_Transmit(&huart4, (uint8_t *)bytes, count, timeout);
    if (status == HAL_TIMEOUT) return L610_TIMEOUT;
    return status == HAL_OK ? L610_OK : L610_UART_ERROR;
}
