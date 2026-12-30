#include "preview.h"
#include <stdio.h>
#include <assert.h>

int main(void)
{
    static uint8_t data[60000];
    static uint16_t pixels[PREVIEW_W * PREVIEW_H + 2];
    FILE *fp = fopen("testframe.bin", "rb");
    assert(fp);
    size_t n = fread(data, 1, sizeof data, fp);
    fclose(fp);
    assert(n > 8);
    assert(!Preview_Decode(data, 6, pixels + 1));
    pixels[0] = pixels[PREVIEW_W * PREVIEW_H + 1] = 0xbeef;
    assert(Preview_Decode(data + 6, n - 8, pixels + 1));
    assert(pixels[0] == 0xbeef && pixels[PREVIEW_W * PREVIEW_H + 1] == 0xbeef);
    assert(pixels[1 + 120 * PREVIEW_W + 160] != 0);
    puts("PASS LVGL TJpgDec JPEG to RGB565 / bad header / buffer bounds");
}
