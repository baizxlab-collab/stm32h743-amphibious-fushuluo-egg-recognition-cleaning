#pragma once
#include "l610.h"

/* Board adapter. Reads are short polls so AT deadlines remain in the driver. */
uint32_t L610_PortNow(void);
void L610_PortFlush(void);
L610Result L610_PortRead(uint8_t *byte);
L610Result L610_PortWrite(const void *bytes, uint16_t count);
