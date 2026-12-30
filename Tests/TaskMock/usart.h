#pragma once
/* Minimal queue, pins and clock for the main control task integration test.
 * These headers are not on the include path of either target build. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
typedef int UART_HandleTypeDef;
static UART_HandleTypeDef huart3;
static uint32_t ticks;
static uint32_t HAL_GetTick(void) { return ticks; }
#define HAL_OK 0
#define GPIO_PIN_RESET 0
#define GPIO_PIN_SET 1
#define HAL_GPIO_ReadPin(p, n) GPIO_PIN_RESET
#define HAL_GPIO_WritePin(p, n, b) ((void)(b))
#define HAL_UART_Receive_IT(u, p, n) ((void)(p), HAL_OK)
#define HAL_UART_AbortReceive(u) ((void)(u))
#define __HAL_UART_SEND_REQ(u, k) ((void)(u))
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)
#define Error_Handler() assert(0)
#define pdMS_TO_TICKS(n) (n)
#define osDelay(n) (ticks += (n))
#define osOK 0
typedef struct { uint8_t bytes[12][8]; unsigned count; } Queue;
typedef Queue *osMessageQueueId_t;
static Queue command_queue, vision_queue;
#define osMessageQueueNew(n, size, attr) ((size) == 1 ? &vision_queue : &command_queue)
#define osMessageQueueReset(q) ((q)->count = 0)
static int osMessageQueuePut(Queue *q, const void *p, unsigned priority, unsigned timeout)
{
    (void)priority;
    (void)timeout;
    if (q->count == 12) return 1;
    memcpy(q->bytes[q->count++], p, q == &vision_queue ? 1 : 8);
    return osOK;
}
static int osMessageQueueGet(Queue *q, void *p, void *priority, unsigned timeout)
{
    (void)priority;
    (void)timeout;
    if (!q->count) return 1;
    memcpy(p, q->bytes[0], q == &vision_queue ? 1 : 8);
    --q->count;
    memmove(q->bytes, q->bytes + 1, q->count * 8);
    return osOK;
}
