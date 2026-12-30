#include "link_mock.h"
#include "l610.h"
#include "l610_at.h"
#include <stdio.h>
#include <string.h>

static uint8_t jpeg[48u * 1024u] = {0xff, 0xd8};

static L610Result post(LinkScenario scenario)
{
    MockLink_Reset(scenario);
    link_mock.tick = UINT32_MAX - 70u;
    return L610_PostImage(jpeg, sizeof jpeg, 23);
}

int main(void)
{
    jpeg[sizeof jpeg - 2] = 0xff;
    jpeg[sizeof jpeg - 1] = 0xd9;
#ifndef LAB_APN
    assert(!L610_Configured());
    assert(post(LINK_READY) == L610_NOT_CONFIGURED && !link_mock.commands);
    puts("PASS blank APN and token cannot transmit");
#else
    assert(L610_Configured());
    assert(L610_PostImage(NULL, 12, 1) == L610_BAD_ARGUMENT);
    assert(L610_PostImage(jpeg, sizeof jpeg + 1, 1) == L610_BAD_ARGUMENT);
    assert(!L610_Post(jpeg, 4, 1));
    assert(L610_AT_Send(1, jpeg, 513) == L610_BAD_ARGUMENT);
    unsigned id = 0;
    assert(L610_AT_Open("x\r\n", "127.0.0.1", 80, &id) == L610_BAD_ARGUMENT);
    assert(!link_mock.commands);
    assert(post(LINK_BAD_RX) == L610_UART_ERROR);
    assert(post(LINK_BAD_TX) == L610_UART_ERROR);
    assert(post(LINK_NO_ANSWER) == L610_TIMEOUT && link_mock.tick < 1100);
    assert(post(LINK_LINE_OVERFLOW) == L610_BAD_RESPONSE);
    assert(post(LINK_SIM_PIN) == L610_SIM_UNAVAILABLE);
    assert(post(LINK_NO_PDP) == L610_NO_NETWORK && link_mock.attaches == 1);
    assert(post(LINK_BAD_ID) == L610_BAD_RESPONSE);
    assert(post(LINK_REFUSED) == L610_OPEN_FAILED);
    assert(post(LINK_CME_ERROR) == L610_REJECTED);
    assert(post(LINK_PROMPT_TIMEOUT) == L610_TIMEOUT && !link_mock.payloads);
    assert(link_mock.closes == 1);
    assert(post(LINK_UNRELATED_ACK) == L610_TIMEOUT && link_mock.closes == 1);
    assert(post(LINK_BAD_ACK) == L610_BAD_RESPONSE && link_mock.payloads == 1);
    assert(post(LINK_DROP_BODY) == L610_SEND_FAILED && link_mock.payloads == 2);
    assert(link_mock.closes == 1);
    assert(post(LINK_SLOW) == L610_TIMEOUT && link_mock.payloads < 10);
    assert(link_mock.closes == 1);
    assert(post(LINK_NEEDS_ATTACH) == L610_OK && link_mock.attaches == 1);
    assert(link_mock.payloads == 97 && link_mock.closes == 1);
    assert(!memcmp(link_mock.bytes + link_mock.size - sizeof jpeg, jpeg, sizeof jpeg));
    puts("PASS L610 UART errors / SIM / PDP / socket / malformed ACK / timeout wrap / 48 KiB");
#endif
    return 0;
}
