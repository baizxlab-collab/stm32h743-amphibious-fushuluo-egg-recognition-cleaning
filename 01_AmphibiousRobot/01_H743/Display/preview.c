#include "preview.h"
#include "src/extra/libs/sjpg/tjpgd.h"

/* Only called from the LVGL thread. Baseline JPEG, 1/1 to 1/8 scale.
 * Decode into an off-screen surface so a failed frame can't replace the last one. */
typedef struct
{
    const uint8_t *data;
    size_t left;
    uint16_t *pixels;
    unsigned x, y;
} Frame;

static size_t read_bytes(JDEC *jd, uint8_t *dest, size_t count)
{
    Frame *f = jd->device;
    if (count > f->left) count = f->left;
    if (dest) memcpy(dest, f->data, count);
    f->data += count;
    f->left -= count;
    return count;
}

static int write_rgb(JDEC *jd, void *data, JRECT *rect)
{
    Frame *f = jd->device;
    uint8_t *p = data;
    if (f->x + rect->right >= PREVIEW_W || f->y + rect->bottom >= PREVIEW_H) return 0;
    for (unsigned y = rect->top; y <= rect->bottom; y++)
    {
        uint16_t *dst = f->pixels + (f->y + y) * PREVIEW_W + f->x + rect->left;
        for (unsigned x = rect->left; x <= rect->right; x++, p += 3)
            *dst++ = (uint16_t)(((p[0] & 0xf8) << 8) | ((p[1] & 0xfc) << 3) | (p[2] >> 3));
    }
    return 1;
}

bool Preview_Decode(const uint8_t *src, size_t length, uint16_t *rgb565)
{
    static uint32_t pool[1152];
    JDEC decoder;
    Frame f = {.data = src, .left = length, .pixels = rgb565};
    if (!src || !length || !rgb565 ||
        jd_prepare(&decoder, read_bytes, pool, sizeof pool, &f) != JDR_OK || decoder.width > 1920 ||
        decoder.height > 1080)
        return false;
    unsigned scale = 0;
    while (scale < 3 &&
           (decoder.width > (PREVIEW_W << scale) || decoder.height > (PREVIEW_H << scale)))
        ++scale;
    unsigned w = decoder.width >> scale, h = decoder.height >> scale;
    if (!w || !h || w > PREVIEW_W || h > PREVIEW_H) return false;
    f.x = (PREVIEW_W - w) / 2;
    f.y = (PREVIEW_H - h) / 2;
    memset(rgb565, 0, PREVIEW_W * PREVIEW_H * sizeof *rgb565);
    return jd_decomp(&decoder, write_rgb, scale) == JDR_OK;
}
