// perf_conf.h -- LIBS_PERF_UI_V1
// RP_LIBS_PROFILE disuntik workflow (-DRP_LIBS_PROFILE=n) hanya bila library kustom terpasang:
//   0 = library bawaan core   1 = hemat-ram   2 = high-performance   3 = custom
#pragma once
#ifndef RP_LIBS_PROFILE
#define RP_LIBS_PROFILE 0
#endif
#define RP_PERF          (RP_LIBS_PROFILE == 2)
#define RP_PERF_COL      0xFA60      // oranye-api  (RGB565 ~ 255,76,0)
#define RP_PERF_COL2     0xFD20      // amber       (RGB565 ~ 255,164,0)
#define RP_PERF_SYM      'R'         // simbol ikon "api" (icon pack aktif; bawaan Phosphor "fire")

static inline const char* rpLibsProfileName() {
#if RP_LIBS_PROFILE == 1
  return "Hemat RAM";
#elif RP_LIBS_PROFILE == 2
  return "High Performance";
#elif RP_LIBS_PROFILE == 3
  return "Kustom";
#else
  return "Bawaan core";
#endif
}
