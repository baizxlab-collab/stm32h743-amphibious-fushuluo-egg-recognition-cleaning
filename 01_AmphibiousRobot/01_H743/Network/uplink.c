#include "uplink.h"
#include "camera.h"
#include "protocol_parser.h"
#include "usart.h"
#include "FreeRTOS.h"
#include "task.h"
#include "cmsis_os2.h"
#include <stdio.h>

static void image_task(void *arg)
{
    (void)arg;
    for (;;)
    {
        Camera_ProcessUpload();
        osDelay(pdMS_TO_TICKS(50));
    }
}

void Network_Init(void)
{
    const osThreadAttr_t attr = {.name = "L610", .priority = osPriorityLow, .stack_size = 4096};
    if (!osThreadNew(image_task, NULL, &attr)) Error_Handler();
}

/* USART1 -> PC. UART5 -> ESP32. 8-byte reply fits in H7 UART5 FIFO.
 * PC telemetry is the only writer of USART1 while this task is running. */
void Network_Poll(const RobotStatus *s)
{
    static uint32_t sent;
    static ProtocolParser parser;
    static uint32_t last_byte;
    if (HAL_GetTick() - last_byte > REMOTE_FRAME_GAP_MS) parser.used = 0;
    uint8_t b;
    for (unsigned n = 0; n < 16 && HAL_UART_Receive(&huart5, &b, 1, 0) == HAL_OK; n++)
    {
        last_byte = HAL_GetTick();
        ProtocolMessage msg;
        if (Protocol_Feed(&parser, b, &msg))
        {
            /* Remote start requires a local operator holding KEY1. */
            if ((msg.cmd != CMD_RUN && msg.cmd != CMD_HOME) ||
                HAL_GPIO_ReadPin(KEY1_GPIO_Port, KEY1_Pin) == GPIO_PIN_RESET)
                Robot_Post(msg.cmd, msg.value);
        }
    }
    if (HAL_GetTick() - sent < TELEMETRY_PERIOD_MS) return;
    sent = HAL_GetTick();
    char line[TELEMETRY_LINE_BYTES];
    int len = snprintf(
        line, sizeof line,
        "{\"mode\":%u,\"mm\":%u,\"light\":%u,\"rpm\":%d,\"out\":%u,\"fault\":%u,"
        "\"disinfection\":%u,\"disinfection_capable\":%u,\"run_blocked\":%u,"
        "\"target\":%u,\"home\":%u,\"homed\":%u,\"homing\":%u,\"home_fault\":%u,"
        "\"home_ms\":%lu,\"hall\":%u,\"home_error\":%u,\"key1\":%u,"
        "\"capture_id\":%lu,\"sent_bytes\":%lu,\"sent_ms\":%lu,"
        "\"upload_state\":%u,\"upload_ok\":%u,\"photo_error\":%u,\"modem_error\":%u}\n",
        (unsigned)s->mode, (unsigned)s->distance_mm, (unsigned)s->light, (int)s->request.left,
        (unsigned)s->output_enabled, (unsigned)s->link,
        (unsigned)s->disinfection, (unsigned)s->disinfection_capable, (unsigned)s->run_blocked,
        (unsigned)s->target,
        (unsigned)s->home_state, (unsigned)s->homed, (unsigned)s->homing, (unsigned)s->home_fault,
        (unsigned long)s->home_elapsed_ms, (unsigned)s->hall, (unsigned)s->home_error,
        (unsigned)s->key1, (unsigned long)s->capture_id, (unsigned long)s->photo_size,
        (unsigned long)s->photo_age_ms, (unsigned)s->upload_state, (unsigned)s->last_upload_ok,
        (unsigned)s->photo_error, (unsigned)s->modem_error);
    if (len < 1 || (size_t)len >= sizeof line) return;
    HAL_UART_Transmit(&huart5, (uint8_t *)line, len, 50);
    HAL_UART_Transmit(&huart1, (uint8_t *)line, len, 50);
}
