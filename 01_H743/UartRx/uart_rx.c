/* USART1 循环 DMA 接收服务，沿用 stm32h7_robot_VSCode 的环形缓冲。
 * IDLE/HT/TC 回调只上报写位置，任务负责提取字节、解析帧及错误恢复。
 * USART3 的接收错误由主控任务处理，避免破坏图像帧边界。 */
#include "uart_rx.h"
#include "robot_tasks.h"
#include "protocol.h"
#include "ring_buffer.h"
#include "protocol_parser.h"
#include "main.h"
#include "stm32h7xx_hal_def.h"
#include "stm32h7xx_hal_uart_ex.h"
#include "usart.h"
#include "cmsis_os2.h"
#include "FreeRTOS.h"
#include "task.h"
#include "log.h"
#include <stdint.h>

#define RX_CAPACITY 256U
#define RX_GAP_TICKS pdMS_TO_TICKS(1000U)
__attribute__((section(".uart_rx_dma"), aligned(32))) static uint8_t rxBuf[RX_CAPACITY];

// Only UartRxTask accesses ring and oldPos.
static RingBuffer ring;
static ProtocolParser parser;
static ProtocolMessage lastMessage;
static uint16_t oldPos;
static uint32_t ringDrops;
static uint32_t consumed;
static uint32_t byteSum;

typedef struct
{
    uint16_t pos; // HAL write position, 1..256, not a delta
    HAL_UART_RxEventTypeTypeDef type;
} RxEvent;

static osMessageQueueId_t rxQueue;
static osThreadId_t rxTask;
static volatile uint32_t rxDropped;
static volatile uint32_t uartControlRejected;
// Written by UART/DMA callbacks at the same IRQ priority, read by UartRxTask.
static volatile uint32_t restartRequested;
static volatile struct
{
    uint32_t ore, fe, ne, pe, dma, restart, failed, ringFault, discarded;
} faults;
static struct
{
    uint32_t idle, half, full;
    uint32_t ok, crcError, invalid, timeouts;
    uint8_t pending;
    ProtocolMessage lastMessage;
    uint32_t bytes, sum, lost;
    uint16_t wr, rd, used;
    uint16_t pos;
    uint8_t last;
} stats;

static void StartUartRxTask(void *argument);

void UartRx_Init(void)
{
    static const osThreadAttr_t attr = {
        .name = "UartRxTask", .priority = osPriorityAboveNormal, .stack_size = 512U * 4U};
    rxQueue = osMessageQueueNew(16, sizeof(RxEvent), NULL);
    if (rxQueue == NULL) Error_Handler();
    rxTask = osThreadNew(StartUartRxTask, NULL, &attr);
    if (rxTask == NULL) Error_Handler();
}

// Consume the two spans, if any, before DMA overwrites them.
static void Rx_Extract(uint16_t pos)
{
    if (pos == oldPos)
    {
        return;
    }

    uint16_t n;

    if (pos > oldPos)
    {
        n = pos - oldPos;
    }
    else
    {
        n = RX_CAPACITY - oldPos + pos;
    }

    for (uint16_t i = 0; i < n; i++)
    {
        uint16_t index = (oldPos + i) % RX_CAPACITY;
        if (!Ring_Put(&ring, rxBuf[index]))
        {
            ringDrops++;
        }
    }

    oldPos = pos;
}

// Discard untrusted data but preserve counters and the last valid command.
static inline void Rx_DiscardPartial(void)
{
    faults.discarded += ring.used;
    ring.rd = ring.wr;
    ring.used = 0;
    parser.used = 0;
}

// Keep state across DMA events. Only UartRxTask owns parser.

static void Rx_Consume(void)
{
    uint8_t byte;

    while (Ring_Get(&ring, &byte))
    {
        consumed++;
        byteSum += byte;

        ProtocolMessage msg;

        if (!Protocol_Feed(&parser, byte, &msg)) continue;

        lastMessage = msg;

        /* Serial and LVGL share the same validated command sink. */
        if (!Robot_Post(msg.cmd, msg.value))
        {
            uartControlRejected++;
        }
    }
}

static inline void Rx_Record(const RxEvent *e)
{
    if (e->pos == 0U || e->pos > RX_CAPACITY) return;
    // Circular HAL may report an empty IDLE as Size=capacity after RX restart.
    // A real full lap has HT first, or a TC event of its own.
    if (oldPos == 0U && e->type == HAL_UART_RXEVENT_IDLE && e->pos == RX_CAPACITY) return;

    uint32_t before = ringDrops;
    Rx_Extract(e->pos);
    if (ringDrops != before)
    {
        faults.ringFault++;
        Robot_Post(CMD_HALT, 0);
        Rx_DiscardPartial();
    }
    else
    {
        Rx_Consume();
    }

    uint8_t last = rxBuf[e->pos - 1U];
    taskENTER_CRITICAL();
    switch (e->type)
    {
    case HAL_UART_RXEVENT_IDLE:
        stats.idle++;
        break;
    case HAL_UART_RXEVENT_HT:
        stats.half++;
        break;
    case HAL_UART_RXEVENT_TC:
        stats.full++;
        break;
    default:
        break;
    }
    stats.pos = e->pos;
    stats.last = last;
    stats.bytes = consumed;
    stats.sum = byteSum;
    stats.lost = ringDrops;
    stats.wr = ring.wr;
    stats.rd = ring.rd;
    stats.used = ring.used;
    stats.ok = parser.ok;
    stats.crcError = parser.crcError;
    stats.invalid = parser.invalid;
    stats.pending = parser.used;
    stats.lastMessage = lastMessage;
    taskEXIT_CRITICAL();
}

// Called by LogTask only, never inside an ISR.
void UartRx_PrintStats(void)
{
    taskENTER_CRITICAL();
    uint32_t idle = stats.idle, ht = stats.half, tc = stats.full;
    uint32_t dropped = rxDropped;
    uint32_t rejected = uartControlRejected;
    unsigned pos = stats.pos, last = stats.last;
    unsigned wr = stats.wr, rd = stats.rd, used = stats.used;
    uint32_t bytes = stats.bytes, sum = stats.sum, lost = stats.lost;
    uint32_t ok = stats.ok, crc = stats.crcError, invalid = stats.invalid;
    unsigned pending = stats.pending;
    uint32_t timeouts = stats.timeouts;
    ProtocolMessage msg = stats.lastMessage;
    uint32_t ore = faults.ore, fe = faults.fe, ne = faults.ne, pe = faults.pe;
    uint32_t dma = faults.dma, restart = faults.restart, failed = faults.failed;
    uint32_t overflow = faults.ringFault, discarded = faults.discarded;
    taskEXIT_CRITICAL();
    Log_Info("ERR ore=%lu fe=%lu ne=%lu pe=%lu dma=%lu restart=%lu fail=%lu ring=%lu discard=%lu",
             (unsigned long)ore, (unsigned long)fe, (unsigned long)ne, (unsigned long)pe,
             (unsigned long)dma, (unsigned long)restart, (unsigned long)failed,
             (unsigned long)overflow, (unsigned long)discarded);
    Log_Info("RX1 idle=%lu HT=%lu TC=%lu pos=%u last=%02X drop=%lu ctrlReject=%lu",
             (unsigned long)idle, (unsigned long)ht, (unsigned long)tc, pos, last,
             (unsigned long)dropped, (unsigned long)rejected);
    Log_Info("RING bytes=%lu sum=%lu wr=%u rd=%u used=%u lost=%lu", (unsigned long)bytes,
             (unsigned long)sum, wr, rd, used, (unsigned long)lost);
    Log_Info("PROTO ok=%lu crc=%lu invalid=%lu pending=%u timeout=%lu last=%02X/%u/%u",
             (unsigned long)ok, (unsigned long)crc, (unsigned long)invalid, pending,
             (unsigned long)timeouts, (unsigned)msg.cmd, (unsigned)msg.id, (unsigned)msg.value);
}

// Only UartRxTask owns parser. Keep all counters and the last valid message.
static inline void Rx_ExpirePartial(void)
{
    if (parser.used == 0U) return;
    parser.used = 0U;
    taskENTER_CRITICAL();
    stats.pending = 0U;
    stats.timeouts++;
    taskEXIT_CRITICAL();
}

// Task only. Stop RX, not UART TX used by LogTask.
static inline void Rx_Restart(void)
{
    for (;;)
    {
        if (HAL_UART_AbortReceive(&huart1) == HAL_OK && huart1.hdmarx->State == HAL_DMA_STATE_READY)
        {
            if (osMessageQueueReset(rxQueue) != osOK) Error_Handler();
            Rx_DiscardPartial();
            oldPos = 0;
            taskENTER_CRITICAL();
            stats.pending = 0;
            stats.pos = 0;
            stats.last = 0;
            stats.used = 0;
            stats.rd = ring.rd;
            stats.wr = ring.wr;
            restartRequested = 0;
            taskEXIT_CRITICAL();
            __HAL_UART_CLEAR_FLAG(&huart1, UART_CLEAR_PEF | UART_CLEAR_FEF | UART_CLEAR_NEF |
                                               UART_CLEAR_OREF | UART_CLEAR_IDLEF);
            __HAL_UART_SEND_REQ(&huart1, UART_RXDATA_FLUSH_REQUEST);
            if (HAL_UARTEx_ReceiveToIdle_DMA(&huart1, rxBuf, RX_CAPACITY) == HAL_OK)
            {
                faults.restart++;
                return;
            }
        }
        faults.failed++;
        osDelay(pdMS_TO_TICKS(100));
    }
}

static void StartUartRxTask(void *argument)
{
    (void)argument;

    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart1, rxBuf, RX_CAPACITY) != HAL_OK)
    {
        Error_Handler();
    }
    RxEvent event;

    for (;;)
    {
        uint32_t wait;

        if (parser.used > 0)
        {
            wait = RX_GAP_TICKS;
        }
        else
        {
            wait = osWaitForever;
        }

        osStatus_t status;

        status = osMessageQueueGet(rxQueue, &event, NULL, wait);

        if (restartRequested)
        {
            Robot_Post(CMD_HALT, 0);
            Rx_Restart();
            continue;
        }
        if (status == osOK)
        {
            Rx_Record(&event);
        }
        else if (status == osErrorTimeout)
        {
            Rx_ExpirePartial();
        }
        else
        {
            Error_Handler();
        }
    }
}

void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    if (huart != &huart1) return;

    RxEvent event = {.pos = Size, .type = HAL_UARTEx_GetRxEventType(huart)};

    if (osMessageQueuePut(rxQueue, &event, 0, 0) != osOK)
    {
        rxDropped++;
        restartRequested = 1U;
    }
}

// An error can stop DMA while the task is waiting on an empty queue.
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart == &huart3)
    {
        Robot_VisionErrorISR();
        return;
    }
    if (huart != &huart1) return;

    uint32_t err = HAL_UART_GetError(huart);

    if (err & HAL_UART_ERROR_ORE) faults.ore++;
    if (err & HAL_UART_ERROR_FE) faults.fe++;
    if (err & HAL_UART_ERROR_NE) faults.ne++;
    if (err & HAL_UART_ERROR_PE) faults.pe++;
    if (err & HAL_UART_ERROR_DMA) faults.dma++;

    restartRequested = 1U;

    RxEvent wake = {0};
    (void)osMessageQueuePut(rxQueue, &wake, 0, 0);
}
