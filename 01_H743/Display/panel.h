#pragma once
#include <stdbool.h>
#include <stdint.h>
bool Panel_Begin(void);
void Panel_Light(void);
bool Touch_Init(void);
bool Touch_Sample(uint16_t *x, uint16_t *y);
#define PANEL_WIDTH 1024
#define PANEL_HEIGHT 600
#ifdef PANEL_HOST
extern uint16_t panel_pixels[PANEL_WIDTH * PANEL_HEIGHT];
#define FRAMEBUFFER panel_pixels
#else
#define FRAMEBUFFER ((uint16_t *)0xC0000000u)
#endif
