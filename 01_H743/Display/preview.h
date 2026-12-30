#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
enum
{
    PREVIEW_W = 320,
    PREVIEW_H = 240
};
bool Preview_Decode(const uint8_t *src, size_t length, uint16_t *rgb565);
