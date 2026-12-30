#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef enum { HAL_OK, HAL_ERROR, HAL_BUSY, HAL_TIMEOUT } HAL_StatusTypeDef;
typedef struct { const char *name; int priority, stack_size; } osThreadAttr_t;
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)
#define __DMB() ((void)0)
#define __HAL_UART_SEND_REQ(h, k) ((void)0)
#define __HAL_UART_CLEAR_FLAG(h, flags) ((void)0)
#define HAL_GPIO_ReadPin(p, q) GPIO_PIN_RESET
#define GPIO_PIN_RESET 0
#define pdMS_TO_TICKS(n) (n)
#define osPriorityLow 1
#define osThreadNew(fn, arg, attr) ((void)fn, (void)attr, 1)
#define Error_Handler() assert(0)

extern int huart1, huart3, huart4, huart5;
uint32_t HAL_GetTick(void);
void osDelay(unsigned ms);
HAL_StatusTypeDef HAL_UART_Receive(int *uart, uint8_t *data, int count, int timeout);
HAL_StatusTypeDef HAL_UART_Transmit(int *uart, const uint8_t *data, unsigned count, int timeout);
