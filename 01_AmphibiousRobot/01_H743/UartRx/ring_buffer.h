#pragma once
#include <stdbool.h>
#include <stdint.h>

#define RING_CAPACITY 512U

// Zero-initialize before use. Both operations belong to UartRxTask.
typedef struct
{
    uint8_t data[RING_CAPACITY];
    uint16_t wr;
    uint16_t rd;
    uint16_t used;
} RingBuffer;

bool Ring_Put(RingBuffer *r, uint8_t byte);
bool Ring_Get(RingBuffer *r, uint8_t *byte);
