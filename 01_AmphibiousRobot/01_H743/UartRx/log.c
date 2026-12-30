#include "log.h"
#include "usart.h"
#include <stdarg.h>
#include <stdio.h>

// CubeMX 的 syscalls.c 中，_write() 逐字符调用这个函数。
int __io_putchar(int ch)
{
    uint8_t data = (uint8_t)ch;
    if (HAL_UART_Transmit(&huart1, &data, 1, 100) != HAL_OK) return EOF;
    return ch;
}

void Log_Info(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    printf("[INFO] ");
    vprintf(format, args);
    va_end(args);
    printf("\r\n");
}
