#pragma once
#include "l610.h"

enum { L610_CHUNK_SIZE = 512 };

L610Result L610_AT_Open(const char *apn, const char *host, uint16_t port, unsigned *socket_id);
L610Result L610_AT_Send(unsigned socket_id, const void *data, uint16_t count);
L610Result L610_AT_Close(unsigned socket_id);
