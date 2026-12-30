#include "ring_buffer.h"
#include <stdbool.h>

bool Ring_Put(RingBuffer *r, uint8_t byte)
{
    // Reject new bytes when full.
    if (r->used == RING_CAPACITY)
    {
        return false;
    }

    r->data[r->wr] = byte;

    r->wr = (r->wr + 1U) % RING_CAPACITY;

    r->used++;

    return true;
}

bool Ring_Get(RingBuffer *r, uint8_t *byte)
{
    // Return false when empty.
    if (r->used == 0U)
    {
        return false;
    }

    *byte = r->data[r->rd];

    r->rd = (r->rd + 1U) % RING_CAPACITY;

    r->used--;

    return true;
}
