#ifndef LV_CONF_H
#define LV_CONF_H
#include <stdint.h>
#define LV_COLOR_DEPTH 16
#define LV_USE_SJPG 1
#ifndef PANEL_HOST
#define LV_MEM_ADR 0xC0400000u
#endif
#define LV_MEM_SIZE (160u * 1024u)
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_32 1
#define LV_FONT_MONTSERRAT_48 1
#define LV_DISP_DEF_REFR_PERIOD 25
#define LV_INDEV_DEF_READ_PERIOD 15
#define LV_USE_LOG 0
#define LV_USE_THEME_DEFAULT 1
#define LV_USE_PERF_MONITOR 0
#endif
