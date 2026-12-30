#pragma once
#include "usart.h"

typedef enum
{
    LINK_READY,
    LINK_NEEDS_ATTACH,
    LINK_NO_PDP,
    LINK_SIM_PIN,
    LINK_NO_ANSWER,
    LINK_BAD_RX,
    LINK_BAD_TX,
    LINK_LINE_OVERFLOW,
    LINK_BAD_ID,
    LINK_REFUSED,
    LINK_CME_ERROR,
    LINK_PROMPT_TIMEOUT,
    LINK_DROP_BODY,
    LINK_UNRELATED_ACK,
    LINK_BAD_ACK,
    LINK_SLOW
} LinkScenario;

typedef struct
{
    LinkScenario scenario;
    uint32_t tick;
    unsigned commands, closes, payloads, attaches, size, next;
    uint8_t bytes[60000];
} MockLink;

extern MockLink link_mock;
void MockLink_Reset(LinkScenario scenario);
