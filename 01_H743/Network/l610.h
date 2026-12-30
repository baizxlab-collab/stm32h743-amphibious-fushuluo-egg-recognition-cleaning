#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Values are transmitted as modem_error. Keep Cloud/device.py in sync.
 * Single owner: the upload task. A successful send acknowledges the modem
 * only. Match X-Capture-Id at the server before reporting receipt. */
typedef enum
{
    L610_OK = 0,
    L610_BAD_ARGUMENT = 1,
    L610_NOT_CONFIGURED = 2,
    L610_UART_ERROR = 3,
    L610_TIMEOUT = 4,
    L610_BAD_RESPONSE = 5,
    L610_REJECTED = 6,
    L610_SIM_UNAVAILABLE = 7,
    L610_NO_NETWORK = 8,
    L610_OPEN_FAILED = 9,
    L610_SEND_FAILED = 10
} L610Result;

bool L610_Configured(void);
L610Result L610_PostImage(const uint8_t *jpeg, uint32_t size, uint32_t capture_id);

/* Retain the original boolean API for existing callers. */
static inline bool L610_Post(const uint8_t *jpeg, uint32_t size, uint32_t capture_id)
{
    return L610_PostImage(jpeg, size, capture_id) == L610_OK;
}
