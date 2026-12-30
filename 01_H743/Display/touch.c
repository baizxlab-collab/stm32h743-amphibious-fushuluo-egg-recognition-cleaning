/* J3 35=PI8 /RESET, 36=PI3 SDA, 38=PH6 SCL, 39=PH7 INT.
 * Independent open-drain bus. GT911/GT1151 or FT5x26. Single point only. */
#include "panel.h"
#include "main.h"
#define SDA(x) HAL_GPIO_WritePin(GPIOI, GPIO_PIN_3, (x) ? GPIO_PIN_SET : GPIO_PIN_RESET)
#define SCL(x) HAL_GPIO_WritePin(GPIOH, GPIO_PIN_6, (x) ? GPIO_PIN_SET : GPIO_PIN_RESET)
static uint8_t addr;
static bool goodix;
static void delay(void)
{
    for (volatile uint32_t i = 0; i < SystemCoreClock / 1200000u; i++)
        __NOP();
}
static void start(void)
{
    SDA(1);
    SCL(1);
    delay();
    SDA(0);
    delay();
    SCL(0);
}
static void stop(void)
{
    SCL(0);
    SDA(0);
    delay();
    SCL(1);
    delay();
    SDA(1);
    delay();
}
static unsigned bitio(int out)
{
    SDA(out);
    delay();
    SCL(1);
    delay();
    unsigned r = HAL_GPIO_ReadPin(GPIOI, GPIO_PIN_3);
    SCL(0);
    delay();
    return r;
}
static bool put(uint8_t v)
{
    for (int i = 7; i >= 0; i--)
        bitio((v >> i) & 1);
    return bitio(1) == 0;
}
static bool readreg(uint16_t reg, uint8_t *p, unsigned n)
{
    start();
    bool ok = put(addr << 1) && (!goodix || put(reg >> 8)) && put((uint8_t)reg);
    if (ok)
    {
        start();
        ok = put((addr << 1) | 1);
    }
    for (unsigned i = 0; ok && i < n; i++)
    {
        unsigned b = 0;
        for (int j = 0; j < 8; j++)
            b = (b << 1) | bitio(1);
        p[i] = b;
        bitio(i + 1 == n);
    }
    stop();
    return ok;
}
static bool writebyte(uint16_t reg, uint8_t v)
{
    start();
    bool ok = put(addr << 1) && (!goodix || put(reg >> 8)) && put((uint8_t)reg) && put(v);
    stop();
    return ok;
}
bool Touch_Init(void)
{
    GPIO_InitTypeDef pin = {.Pin = GPIO_PIN_8, .Mode = GPIO_MODE_OUTPUT_PP};
    HAL_GPIO_Init(GPIOI, &pin);
    HAL_GPIO_WritePin(GPIOI, GPIO_PIN_8, GPIO_PIN_RESET);
    pin.Pin = GPIO_PIN_7;
    pin.Mode = GPIO_MODE_OUTPUT_OD;
    HAL_GPIO_Init(GPIOH, &pin);
    HAL_GPIO_WritePin(GPIOH, GPIO_PIN_7, GPIO_PIN_RESET);
    pin.Pin = GPIO_PIN_6;
    pin.Pull = GPIO_PULLUP;
    SCL(1);
    HAL_GPIO_Init(GPIOH, &pin);
    pin.Pin = GPIO_PIN_3;
    SDA(1);
    HAL_GPIO_Init(GPIOI, &pin);
    HAL_Delay(20);
    HAL_GPIO_WritePin(GPIOI, GPIO_PIN_8, GPIO_PIN_SET);
    HAL_Delay(60);
    pin.Pin = GPIO_PIN_7;
    pin.Mode = GPIO_MODE_INPUT;
    HAL_GPIO_Init(GPIOH, &pin);
    HAL_Delay(150);
    uint8_t id[4];
    goodix = true;
    for (int i = 0; i < 2; i++)
    {
        addr = i ? 0x14 : 0x5d;
        if (readreg(0x8140, id, 4) && id[0] >= '0' && id[0] <= '9') return true;
    }
    goodix = false;
    addr = 0x38;
    if (readreg(0xa3, id, 1) && writebyte(0, 0) && writebyte(0xa4, 0)) return true;
    addr = 0;
    return false;
}
bool Touch_Sample(uint16_t *x, uint16_t *y)
{
    static uint16_t px, py;
    static uint32_t last;
    static bool down;
    uint8_t b[5];
    if (!addr) return false;
    if (goodix)
    {
        if (!readreg(0x814e, b, 1))
        {
            down = false;
            return false;
        }
        if (!(b[0] & 0x80))
        {
            *x = px;
            *y = py;
            return down && HAL_GetTick() - last < 90;
        }
        down = (b[0] & 15) == 1 && readreg(0x8150, b, 4);
        if (!writebyte(0x814e, 0) || !down)
        {
            down = false;
            return false;
        }
        px = b[0] | (b[1] << 8);
        py = b[2] | (b[3] << 8);
    }
    else
    {
        if (!readreg(2, b, 5) || (b[0] & 15) != 1 || (b[1] >> 6) == 1) return false;
        px = ((b[1] & 15) << 8) | b[2];
        py = ((b[3] & 15) << 8) | b[4];
    }
    *x = px;
    *y = py;
    last = HAL_GetTick();
    down = px < PANEL_WIDTH && py < PANEL_HEIGHT;
    return down;
}
