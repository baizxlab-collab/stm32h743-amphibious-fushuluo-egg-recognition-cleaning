#include "l610_at.h"
#include "l610_port.h"
#include <stdio.h>
#include <string.h>

enum
{
    AT_TIMEOUT_MS = 1000,
    QUERY_TIMEOUT_MS = 2500,
    ATTACH_TIMEOUT_MS = 30000,
    OPEN_TIMEOUT_MS = 45000,
    PROMPT_TIMEOUT_MS = 3000,
    PUSH_TIMEOUT_MS = 15000,
    MAX_SOCKET = 16
};

typedef enum
{
    WAIT_OK,
    WAIT_SIM,
    WAIT_PDP,
    WAIT_SOCKET,
    WAIT_OPEN,
    WAIT_PROMPT,
    WAIT_PUSH
} Response;

static const char *skip_spaces(const char *s)
{
    while (*s == ' ') ++s;
    return s;
}

/* Require a complete numeric field. A socket id of 10 must not match 1. */
static bool parse_uint(const char **field, unsigned *value)
{
    const char *p = skip_spaces(*field);
    unsigned v = 0;
    if (*p < '0' || *p > '9') return false;
    do
    {
        v = v * 10u + (unsigned)(*p++ - '0');
        if (v > 65535u) return false;
    } while (*p >= '0' && *p <= '9');
    *field = skip_spaces(p);
    *value = v;
    return true;
}

/* A line for a different operation or socket is unsolicited. Ignore it
 * without restarting the deadline. The '>' prompt has no line terminator. */
static L610Result wait_reply(Response expected, unsigned *socket_id, uint32_t timeout_ms)
{
    const uint32_t start = L610_PortNow();
    char line[160];
    size_t used = 0;
    while (L610_PortNow() - start < timeout_ms)
    {
        uint8_t c;
        L610Result io = L610_PortRead(&c);
        if (io == L610_TIMEOUT) continue;
        if (io != L610_OK) return io;
        if (c == '\r') continue;
        if (!used && expected == WAIT_PROMPT && c == '>') return L610_OK;
        if (c != '\n')
        {
            if (c == 0 || used == sizeof line - 1) return L610_BAD_RESPONSE;
            if (used || c != ' ') line[used++] = (char)c;
            continue;
        }
        if (!used) continue;
        line[used] = '\0';
        used = 0;
        if (!strcmp(line, "ERROR") || !strncmp(line, "+CME ERROR:", 11) ||
            !strncmp(line, "+CMS ERROR:", 11)) return L610_REJECTED;
        if (expected == WAIT_OK && !strcmp(line, "OK")) return L610_OK;
        if (expected == WAIT_SIM && !strncmp(line, "+CPIN:", 6))
            return !strcmp(skip_spaces(line + 6), "READY") ? L610_OK : L610_SIM_UNAVAILABLE;
        if (expected == WAIT_PDP && !strncmp(line, "+MIPCALL:", 9))
        {
            const char *p = skip_spaces(line + 9);
            if (p[0] == '0' && (p[1] == '\0' || p[1] == ',')) return L610_NO_NETWORK;
            if (p[0] != '1' || p[1] != ',') return L610_BAD_RESPONSE;
            p = skip_spaces(p + 2);
            if (*p == '"') ++p;
            return !*p || *p == '"' || !strncmp(p, "0.0.0.0", 7) ? L610_NO_NETWORK : L610_OK;
        }
        if (expected != WAIT_SOCKET && expected != WAIT_OPEN && expected != WAIT_PUSH) continue;
        const char *tag = expected == WAIT_PUSH ? "+MIPPUSH:" : "+MIPOPEN:";
        if (strncmp(line, tag, 9)) continue;
        const char *p = line + 9;
        unsigned id, result;
        if (!parse_uint(&p, &id) || id == 0 || id > MAX_SOCKET) return L610_BAD_RESPONSE;
        if (expected == WAIT_SOCKET)
        {
            if (*p == ',') continue; /* asynchronous response, not a free socket id */
            if (*p) return L610_BAD_RESPONSE;
            *socket_id = id;
            return L610_OK;
        }
        if (id != *socket_id) continue;
        if (*p != ',') return L610_BAD_RESPONSE;
        ++p;
        if (!parse_uint(&p, &result) || *p) return L610_BAD_RESPONSE;
        if (expected == WAIT_OPEN) return result == 1 ? L610_OK : L610_OPEN_FAILED;
        return result == 0 ? L610_OK : L610_SEND_FAILED;
    }
    return L610_TIMEOUT;
}

static L610Result command(const char *text, Response expected, unsigned *id, uint32_t timeout)
{
    L610Result rc = L610_PortWrite(text, (uint16_t)strlen(text));
    return rc == L610_OK ? wait_reply(expected, id, timeout) : rc;
}

static bool fits(int n, size_t capacity)
{
    return n > 0 && (size_t)n < capacity;
}

L610Result L610_AT_Open(const char *apn, const char *host, uint16_t port, unsigned *socket_id)
{
    if (!apn || !host || !port || !socket_id || !*apn || !*host ||
        strpbrk(apn, "\"\r\n") || strpbrk(host, "\"\r\n")) return L610_BAD_ARGUMENT;
    *socket_id = 0;
    L610_PortFlush();
    L610Result rc = command("AT\r\n", WAIT_OK, NULL, AT_TIMEOUT_MS);
    if (rc != L610_OK) return rc;
    rc = command("ATE0\r\n", WAIT_OK, NULL, AT_TIMEOUT_MS);
    if (rc != L610_OK) return rc;
    rc = command("AT+CPIN?\r\n", WAIT_SIM, NULL, QUERY_TIMEOUT_MS);
    if (rc != L610_OK) return rc;

    char cmd[128];
    rc = command("AT+MIPCALL?\r\n", WAIT_PDP, NULL, QUERY_TIMEOUT_MS);
    if (rc == L610_NO_NETWORK)
    {
        int n = snprintf(cmd, sizeof cmd, "AT+MIPCALL=1,\"%s\"\r\n", apn);
        if (!fits(n, sizeof cmd)) return L610_BAD_ARGUMENT;
        rc = command(cmd, WAIT_PDP, NULL, ATTACH_TIMEOUT_MS);
    }
    if (rc != L610_OK) return rc;

    unsigned id = 0;
    rc = command("AT+MIPOPEN?\r\n", WAIT_SOCKET, &id, QUERY_TIMEOUT_MS);
    if (rc != L610_OK) return rc;
    int n = snprintf(cmd, sizeof cmd, "AT+MIPOPEN=%u,,\"%s\",%u,0\r\n", id, host, (unsigned)port);
    if (!fits(n, sizeof cmd)) return L610_BAD_ARGUMENT;
    rc = command(cmd, WAIT_OPEN, &id, OPEN_TIMEOUT_MS);
    if (rc == L610_OK) *socket_id = id;
    return rc;
}

L610Result L610_AT_Send(unsigned id, const void *data, uint16_t count)
{
    if (!id || id > MAX_SOCKET || !data || !count || count > L610_CHUNK_SIZE)
        return L610_BAD_ARGUMENT;
    char cmd[40];
    int n = snprintf(cmd, sizeof cmd, "AT+MIPSEND=%u,%u\r\n", id, (unsigned)count);
    if (!fits(n, sizeof cmd)) return L610_BAD_ARGUMENT;
    L610Result rc = command(cmd, WAIT_PROMPT, NULL, PROMPT_TIMEOUT_MS);
    if (rc != L610_OK) return rc;
    rc = L610_PortWrite(data, count);
    return rc == L610_OK ? wait_reply(WAIT_PUSH, &id, PUSH_TIMEOUT_MS) : rc;
}

L610Result L610_AT_Close(unsigned id)
{
    if (!id || id > MAX_SOCKET) return L610_BAD_ARGUMENT;
    char cmd[32];
    int n = snprintf(cmd, sizeof cmd, "AT+MIPCLOSE=%u\r\n", id);
    if (!fits(n, sizeof cmd)) return L610_BAD_ARGUMENT;
    return command(cmd, WAIT_OK, NULL, AT_TIMEOUT_MS);
}
