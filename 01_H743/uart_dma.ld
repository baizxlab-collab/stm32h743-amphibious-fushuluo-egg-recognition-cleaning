/* Match CubeMX MPU region 1. DMA1 cannot access DTCM. */
SECTIONS
{
  .uart_rx_dma 0x24000000 (NOLOAD) :
  {
    KEEP(*(.uart_rx_dma))
  } > RAM
  .jpeg_data 0x24001000 (NOLOAD) : { KEEP(*(.jpeg_data)) } > RAM
}
ASSERT(SIZEOF(.uart_rx_dma) == 256, "USART1 DMA buffer must match non-cacheable MPU region")

