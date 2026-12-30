#include "link_mock.h"
#include <stdio.h>
#include <string.h>

int huart1, huart3, huart4, huart5;
unsigned mock_duty;
MockLink link_mock;
static const char *rx;

void MockLink_Reset(LinkScenario scenario)
{
    link_mock = (MockLink){.scenario = scenario};
    rx = "";
}

uint32_t HAL_GetTick(void) { return link_mock.tick++; }
void osDelay(unsigned ms) { link_mock.tick += ms; }

HAL_StatusTypeDef HAL_UART_Receive(int *uart, uint8_t *out, int count, int timeout)
{
    (void)timeout;
    assert(count == 1);
    if (uart != &huart4) return HAL_TIMEOUT;
    if (link_mock.scenario == LINK_BAD_RX) return HAL_ERROR;
    if (!*rx) return HAL_TIMEOUT;
    *out = (uint8_t)*rx++;
    return HAL_OK;
}

static const char *accept_payload(const uint8_t *p, unsigned n)
{
    assert(n == link_mock.next && n <= 512);
    assert(link_mock.size + n <= sizeof link_mock.bytes);
    memcpy(link_mock.bytes + link_mock.size, p, n);
    link_mock.size += n;
    link_mock.next = 0;
    ++link_mock.payloads;
    if (link_mock.scenario == LINK_SLOW) link_mock.tick += 11000;
    if (link_mock.scenario == LINK_DROP_BODY && link_mock.payloads == 2)
        return "+MIPPUSH: 1,2\r\n";
    if (link_mock.scenario == LINK_UNRELATED_ACK) return "+MIPPUSH: 10,0\r\n";
    if (link_mock.scenario == LINK_BAD_ACK) return "+MIPPUSH: 1,0garbage\r\n";
    return "OK\r\n+MIPPUSH: 10,12\r\n+MIPPUSH: 1,0\r\n";
}

static const char *modem_reply(const char *cmd)
{
    LinkScenario s = link_mock.scenario;
    ++link_mock.commands;
    if (s == LINK_NO_ANSWER) return "";
    if (s == LINK_LINE_OVERFLOW)
    {
        static char line[200];
        memset(line, 'A', 180);
        strcpy(line + 180, "\r\nOK\r\n");
        return line;
    }
    if (!strcmp(cmd, "AT\r\n") || !strcmp(cmd, "ATE0\r\n")) return "\r\nOK\r\n";
    if (!strcmp(cmd, "AT+CPIN?\r\n"))
        return s == LINK_SIM_PIN ? "+CPIN: SIM PIN\r\n" : "+CPIN: READY\r\n";
    if (!strcmp(cmd, "AT+MIPCALL?\r\n"))
        return s == LINK_NEEDS_ATTACH || s == LINK_NO_PDP ?
               "+MIPCALL: 0\r\n" : "+MIPCALL: 1,127.0.0.1\r\n";
    if (!strcmp(cmd, "AT+MIPCALL=1,\"lab\"\r\n"))
    {
        ++link_mock.attaches;
        return s == LINK_NO_PDP ? "+MIPCALL: 0\r\n" : "+MIPCALL: 1,127.0.0.1\r\n";
    }
    if (!strcmp(cmd, "AT+MIPOPEN?\r\n"))
        return s == LINK_BAD_ID ? "+MIPOPEN: 17\r\n" : "+MIPOPEN: 1\r\n";
    if (!strcmp(cmd, "AT+MIPOPEN=1,,\"127.0.0.1\",8787,0\r\n"))
    {
        if (s == LINK_CME_ERROR) return "+CME ERROR: 13\r\n";
        if (s == LINK_REFUSED) return "+MIPOPEN: 1,0\r\n";
        return "OK\r\n+MIPOPEN: 10,0\r\n+MIPOPEN: 1,1\r\n";
    }
    if (sscanf(cmd, "AT+MIPSEND=1,%u", &link_mock.next) == 1)
    {
        if (s != LINK_PROMPT_TIMEOUT) return "\r\n>";
        link_mock.next = 0;
        return "unrelated > data\r\n";
    }
    if (!strcmp(cmd, "AT+MIPCLOSE=1\r\n"))
    {
        ++link_mock.closes;
        return "OK\r\n";
    }
    assert(!"unexpected modem command");
    return "";
}

HAL_StatusTypeDef HAL_UART_Transmit(int *uart, const uint8_t *p, unsigned n, int timeout)
{
    assert(timeout > 0);
    if (uart == &huart1)
    {
        FILE *fp = fopen("telemetry.json", "wb");
        assert(fp && n > 220 && n < 448 && p[n - 1] == '\n');
        assert(fwrite(p, 1, n, fp) == n);
        fclose(fp);
    }
    if (uart != &huart4) return HAL_OK;
    if (link_mock.scenario == LINK_BAD_TX) return HAL_ERROR;
    if (link_mock.next) rx = accept_payload(p, n);
    else
    {
        char cmd[160] = {0};
        assert(n < sizeof cmd);
        memcpy(cmd, p, n);
        rx = modem_reply(cmd);
    }
    return HAL_OK;
}
