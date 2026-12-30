/* HTTP gateway on a private APN. Never send a production token over plaintext. */
#include "l610.h"
#include "l610_at.h"
#include "l610_port.h"
#include <stdio.h>
#include <string.h>

#if !defined(L610_TEST) && __has_include("lab_config.h")
#include "lab_config.h"
#endif
#ifndef LAB_IPV4
#define LAB_IPV4 "192.0.2.10"
#endif
#ifndef LAB_PORT
#define LAB_PORT 8787
#endif
#ifndef LAB_APN
#define LAB_APN ""
#endif
#ifndef LAB_IMAGE_TOKEN
#define LAB_IMAGE_TOKEN ""
#endif

enum { MAX_JPEG_BYTES = 48u * 1024u, SEND_WINDOW_MS = 60000u };

static bool valid_ipv4(const char *p)
{
    for (unsigned octet = 0; octet < 4; ++octet)
    {
        unsigned value = 0, digits = 0;
        while (*p >= '0' && *p <= '9')
        {
            if (++digits > 3) return false;
            value = value * 10u + (unsigned)(*p++ - '0');
        }
        if (!digits || value > 255 || (octet == 0 && value == 0)) return false;
        if (octet < 3 && *p++ != '.') return false;
    }
    return *p == '\0';
}

bool L610_Configured(void)
{
    const char *apn = LAB_APN, *token = LAB_IMAGE_TOKEN;
    if (!*apn || strlen(apn) > 79 || strlen(token) < 24 || strlen(token) > 160 ||
        LAB_PORT < 1 || LAB_PORT > 65535 || !valid_ipv4(LAB_IPV4) ||
        !strcmp(LAB_IPV4, "192.0.2.10")) return false;
    const char *allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_";
    if (apn[strspn(apn, allowed)]) return false;
    for (; *token; ++token)
        if ((unsigned char)*token < 33 || (unsigned char)*token > 126) return false;
    return true;
}

L610Result L610_PostImage(const uint8_t *jpeg, uint32_t size, uint32_t capture_id)
{
    if (!jpeg || size < 4 || size > MAX_JPEG_BYTES || !capture_id ||
        jpeg[0] != 0xff || jpeg[1] != 0xd8 || jpeg[size - 2] != 0xff || jpeg[size - 1] != 0xd9)
        return L610_BAD_ARGUMENT;
    if (!L610_Configured()) return L610_NOT_CONFIGURED;

    char header[448];
    int n = snprintf(header, sizeof header,
                     "POST /v1/image HTTP/1.1\r\nHost: %s:%u\r\nAuthorization: Bearer %s\r\n"
                     "X-Capture-Id: %lu\r\nContent-Type: image/jpeg\r\nContent-Length: "
                     "%lu\r\nConnection: close\r\n\r\n",
                     LAB_IPV4, (unsigned)LAB_PORT, LAB_IMAGE_TOKEN, (unsigned long)capture_id,
                     (unsigned long)size);
    if (n <= 0 || (size_t)n >= sizeof header) return L610_NOT_CONFIGURED;

    unsigned socket_id;
    L610Result rc = L610_AT_Open(LAB_APN, LAB_IPV4, (uint16_t)LAB_PORT, &socket_id);
    if (rc != L610_OK) return rc;

    /* Do not retry a partial POST. A late modem acknowledgement does not
     * tell us which bytes the gateway has already consumed. */
    uint32_t start = L610_PortNow();
    rc = L610_AT_Send(socket_id, header, (uint16_t)n);
    for (uint32_t offset = 0; rc == L610_OK && offset < size;)
    {
        if (L610_PortNow() - start >= SEND_WINDOW_MS)
        {
            rc = L610_TIMEOUT;
            break;
        }
        uint32_t left = size - offset;
        uint16_t count = (uint16_t)(left > L610_CHUNK_SIZE ? L610_CHUNK_SIZE : left);
        rc = L610_AT_Send(socket_id, jpeg + offset, count);
        offset += count;
    }
    /* Cleanup cannot roll back an already acknowledged body. */
    (void)L610_AT_Close(socket_id);
    return rc;
}
