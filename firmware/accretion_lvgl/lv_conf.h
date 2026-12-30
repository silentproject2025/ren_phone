/* lv_conf.h - preset HIGH PERFORMANCE Accretion v3 (LVGL 9.2). Sisanya pakai default LVGL.
   Workflow menyalin berkas ini ke folder libraries/ (sejajar folder lvgl). */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16

#define LV_USE_STDLIB_MALLOC  LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING  LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#define LV_DEF_REFR_PERIOD 16          /* target 60 fps */
#define LV_DPI_DEF 160

#define LV_DRAW_SW_SHADOW_CACHE_SIZE 32
#define LV_DRAW_SW_CIRCLE_CACHE_SIZE 16

#define LV_THEME_DEFAULT_GROW 0        /* tanpa efek membesar saat ditekan */
#define LV_THEME_DEFAULT_TRANSITION_TIME 60

#define LV_USE_SYSMON 1
#define LV_USE_PERF_MONITOR 1
#define LV_USE_PERF_MONITOR_POS LV_ALIGN_TOP_RIGHT

#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_28 1

#define LV_BUILD_EXAMPLES 0

#endif
