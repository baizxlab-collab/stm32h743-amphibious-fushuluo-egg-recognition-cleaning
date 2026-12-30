/* STM32H743 J3 RGB565 panel and U3 W9825G6KH-6 SDRAM.
 * Keep SDRAM, LTDC and touch in this module; CubeMX owns clocks and serial GPIO.
 * Board assumption: HSE 25 MHz, FMC kernel 200 MHz, SDRAM 100 MHz. */
#include "panel.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>
static void af(GPIO_TypeDef *port, uint16_t mask, uint32_t alt)
{
    GPIO_InitTypeDef p = {
        .Pin = mask, .Mode = GPIO_MODE_AF_PP, .Speed = GPIO_SPEED_FREQ_VERY_HIGH, .Alternate = alt};
    HAL_GPIO_Init(port, &p);
}
static bool sdcmd(uint32_t value)
{
    FMC_Bank5_6_R->SDCMR = value | (1u << 4);
    uint32_t start = HAL_GetTick();
    while (FMC_Bank5_6_R->SDSR & (1u << 5))
        if (HAL_GetTick() - start > 10) return false;
    return true;
}
static bool sdram(void)
{
    __HAL_RCC_FMC_CLK_ENABLE();
    af(GPIOC, 0x000d, 12);
    af(GPIOD, 0xc703, 12);
    af(GPIOE, 0xff83, 12);
    af(GPIOF, 0xf83f, 12);
    af(GPIOG, 0x8137, 12);
    /* 9 columns, 13 rows, 16 bits, 4 banks, CAS3, HCLK/2. */
    FMC_Bank5_6_R->SDCR[0] =
        1u | (2u << 2) | (1u << 4) | (1u << 6) | (3u << 7) | (2u << 10) | (1u << 12) | (1u << 13);
    /* tMRD=2 tXSR=8 tRAS=5 tRC=8 tWR=3 tRP=3 tRCD=3. */
    FMC_Bank5_6_R->SDTR[0] =
        1u | (7u << 4) | (4u << 8) | (7u << 12) | (2u << 16) | (2u << 20) | (2u << 24);
    FMC_Bank1_R->BTCR[0] |= FMC_BCR1_FMCEN;
    if (!sdcmd(1)) return false;
    HAL_Delay(2);
    if (!sdcmd(2) || !sdcmd(3 | (7u << 5)) || !sdcmd(4 | (0x230u << 9))) return false;
    FMC_Bank5_6_R->SDRTR = 760u << 1;
    MPU_Region_InitTypeDef region = {.Enable = MPU_REGION_ENABLE,
                                     .Number = MPU_REGION_NUMBER2,
                                     .BaseAddress = 0xc0000000,
                                     .Size = MPU_REGION_SIZE_32MB,
                                     .TypeExtField = MPU_TEX_LEVEL1,
                                     .AccessPermission = MPU_REGION_FULL_ACCESS,
                                     .DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE,
                                     .IsShareable = MPU_ACCESS_SHAREABLE,
                                     .IsCacheable = MPU_ACCESS_NOT_CACHEABLE,
                                     .IsBufferable = MPU_ACCESS_NOT_BUFFERABLE};
    taskENTER_CRITICAL();
    HAL_MPU_Disable();
    HAL_MPU_ConfigRegion(&region);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
    taskEXIT_CRITICAL();
    volatile uint32_t *p = (volatile uint32_t *)FRAMEBUFFER;
    p[0] = 0x55aa55aa;
    p[1] = 0xaa55aa55;
    p[1 << 20] = 0xfedcba98;
    __DSB();
    return p[0] == 0x55aa55aa && p[1] == 0xaa55aa55 && p[1 << 20] == 0xfedcba98;
}
bool Panel_Begin(void)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();
    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_GPIOI_CLK_ENABLE();
    GPIO_InitTypeDef bl = {.Pin = GPIO_PIN_5, .Mode = GPIO_MODE_OUTPUT_PP};
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_5, GPIO_PIN_RESET);
    HAL_GPIO_Init(GPIOB, &bl);
    if (!sdram()) return false;
    RCC_PeriphCLKInitTypeDef clk = {.PeriphClockSelection = RCC_PERIPHCLK_LTDC};
    clk.PLL3.PLL3M = 5;
    clk.PLL3.PLL3N = 160;
    clk.PLL3.PLL3P = 2;
    clk.PLL3.PLL3Q = 4;
    clk.PLL3.PLL3R = 20;
    clk.PLL3.PLL3RGE = RCC_PLL3VCIRANGE_2;
    clk.PLL3.PLL3VCOSEL = RCC_PLL3VCOWIDE;
    if (HAL_RCCEx_PeriphCLKConfig(&clk) != HAL_OK) return false;
    af(GPIOF, 0x0400, 14);
    af(GPIOG, 0x08c0, 14);
    af(GPIOH, 0xfe00, 14);
    af(GPIOI, 0x06f7, 14);
    __HAL_RCC_LTDC_CLK_ENABLE();
    memset(FRAMEBUFFER, 0, 2 * PANEL_WIDTH * PANEL_HEIGHT);
    /* ATK-MD0700R-1024600 vendor H743 example. H 20/140/1024/160, V 3/20/600/12. */
    LTDC->GCR = 0; /* IPC: non-inverted pixel clock, syncs and DE active low. */
    LTDC->SSCR = (19u << 16) | 2;
    LTDC->BPCR = (159u << 16) | 22;
    LTDC->AWCR = (1183u << 16) | 622;
    LTDC->TWCR = (1343u << 16) | 634;
    LTDC->BCCR = 0;
    LTDC_Layer1->WHPCR = (1183u << 16) | 160;
    LTDC_Layer1->WVPCR = (622u << 16) | 23;
    LTDC_Layer1->PFCR = 2;
    LTDC_Layer1->CACR = 255;
    LTDC_Layer1->BFCR = (4u << 8) | 5u;
    LTDC_Layer1->CFBAR = (uint32_t)FRAMEBUFFER;
    LTDC_Layer1->CFBLR = (2048u << 16) | 2051u;
    LTDC_Layer1->CFBLNR = 600;
    LTDC_Layer1->CR = LTDC_LxCR_LEN;
    LTDC->SRCR = LTDC_SRCR_IMR;
    LTDC->GCR |= LTDC_GCR_LTDCEN;
    return true;
}
void Panel_Light(void) { HAL_GPIO_WritePin(GPIOB, GPIO_PIN_5, GPIO_PIN_SET); }
