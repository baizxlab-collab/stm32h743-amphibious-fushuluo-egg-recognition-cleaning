#include "camera.h"
#include "l610.h"
#include "protocol.h"
#include "usart.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

/* USART3 is shared between coordinate frames and requested JPEGs. */
__attribute__((section(".jpeg_data"), aligned(32))) static uint8_t jpeg[CAMERA_JPEG_LIMIT];
__attribute__((section(".jpeg_data"), aligned(32))) static uint8_t preview[CAMERA_JPEG_LIMIT];
static volatile uint32_t preview_size;
static volatile CameraUploadState state;
static uint32_t size, pos, started;
static uint8_t head[6], tail[2];
static volatile CameraError error;
static L610Result modem_error;
static uint32_t sent_at, capture_id;

uint32_t Camera_Preview(const uint8_t **bytes)
{
    if (!bytes) return 0;
    uint32_t n = preview_size;
    __DMB();
    *bytes = preview;
    return n;
}

void Camera_ReleasePreview(void)
{
    __DMB();
    preview_size = 0;
}

bool Camera_Busy(void)
{
    return state == CAMERA_RECEIVING || state == CAMERA_READY || state == CAMERA_UPLOADING;
}

static void camera_failed(CameraError why)
{
    error = why;
    state = CAMERA_FAILED;
}

void Camera_Reset(void)
{
    if (state == CAMERA_RECEIVING) camera_failed(PHOTO_UART);
}

void Camera_CheckTimeout(void)
{
    if (state == CAMERA_RECEIVING && HAL_GetTick() - started >= CAMERA_RX_TIMEOUT_MS)
        camera_failed(PHOTO_TIMEOUT);
}

bool Camera_Request(void)
{
    if (state != CAMERA_FREE && state != CAMERA_FAILED) return false;
    uint8_t request[] = {'S', 'N', 'A', 'P', '\n'};
    pos = 0;
    size = 0;
    started = HAL_GetTick();
    /* Distinguish consecutive captures even on the same tick. Zero means no image. */
    uint32_t next = started ? started : 1u;
    if (next == capture_id) next = next == UINT32_MAX ? 1u : next + 1u;
    capture_id = next;
    error = PHOTO_OK;
    modem_error = L610_OK;
    state = CAMERA_RECEIVING;
    if (HAL_UART_Transmit(&huart3, request, sizeof request, 6) == HAL_OK) return true;
    Camera_Reset();
    return false;
}

bool Camera_Consume(uint8_t b)
{
    if (state != CAMERA_RECEIVING) return false;
    if (pos < 6)
    {
        if (pos == 0 && b != 'J') return true;
        if (pos == 1 && b != 'P')
        {
            pos = (b == 'J');
            return true;
        }
        head[pos++] = b;
        if (pos == 6)
        {
            size = head[2] | (head[3] << 8);
            if (size < 4 || size > CAMERA_JPEG_LIMIT ||
                Protocol_Crc16(head, 4) != (head[4] | (head[5] << 8)))
                pos = 0;
        }
    }
    else if (pos < 6 + size)
    {
        jpeg[pos++ - 6] = b;
    }
    else
    {
        tail[pos++ - 6 - size] = b;
        if (pos == 8 + size)
        {
            bool ok = jpeg[0] == 0xff && jpeg[1] == 0xd8 && jpeg[size - 2] == 0xff &&
                      jpeg[size - 1] == 0xd9 &&
                      Protocol_Crc16(jpeg, size) == (tail[0] | (tail[1] << 8));
            __DMB();
            if (ok)
                state = CAMERA_READY;
            else
                camera_failed(PHOTO_JPEG);
        }
    }
    return true;
}

/* Keep blocking modem I/O outside the scheduler critical section. */
void Camera_ProcessUpload(void)
{
    taskENTER_CRITICAL();
    bool ready = state == CAMERA_READY;
    if (ready) state = CAMERA_UPLOADING;
    taskEXIT_CRITICAL();
    if (!ready) return;
    __DMB();
    /* The display is optional. It cannot stall the modem or modify its bytes. */
    if (!preview_size)
    {
        __DMB();
        memcpy(preview, jpeg, size);
        __DMB();
        preview_size = size;
    }
    L610Result result = L610_PostImage(jpeg, size, capture_id);
    taskENTER_CRITICAL();
    modem_error = result;
    if (result == L610_OK)
    {
        sent_at = HAL_GetTick();
        state = CAMERA_FREE; /* Only the modem has acknowledged this image. */
    }
    else
        camera_failed(result == L610_NOT_CONFIGURED ? PHOTO_CONFIG : PHOTO_MODEM);
    taskEXIT_CRITICAL();
}

void Camera_GetInfo(CameraInfo *info, uint32_t now)
{
    taskENTER_CRITICAL();
    bool sent = state == CAMERA_FREE && capture_id != 0;
    *info = (CameraInfo){.state = state,
                         .modem_error = (uint8_t)modem_error,
                         .error = error,
                         .id = capture_id,
                         .last_ok = sent,
                         .size = sent ? size : 0,
                         .age_ms = sent ? now - sent_at : 0};
    taskEXIT_CRITICAL();
}
