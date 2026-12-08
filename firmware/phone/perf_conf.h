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

// PROFILE_SWITCH_V1: ikon profil di logo boot (perf = api, hemat = daun)
#define RP_PROF_ICON   (RP_LIBS_PROFILE == 1 || RP_LIBS_PROFILE == 2)
#if RP_LIBS_PROFILE == 1
#define RP_PROF_COL     0x3E4B      // hijau daun  (RGB565 ~ 60,200,90)
#define RP_PROF_COL2    0xAF2B      // hijau muda  (RGB565 ~ 170,230,90)
#define RP_PROF_SYM     '%'         // ikon daun bawaan (Phosphor "leaf" fill)
#define RP_PROF_USEPACK 0           // daun selalu dari tabel bawaan, bukan Icon Pack
#else
#define RP_PROF_COL     RP_PERF_COL
#define RP_PROF_COL2    RP_PERF_COL2
#define RP_PROF_SYM     RP_PERF_SYM
#define RP_PROF_USEPACK 1
#endif

// PROFILE_SWITCH_V1: penanda profil di image, tepat setelah esp_app_desc_t (offset 288),
// supaya app Update bisa membaca profil firmware di slot OTA lain.
struct RpProfDesc { uint32_t magic; uint8_t prof; uint8_t rsv[3]; };
#define RP_PROF_MAGIC 0x46505052UL   // "RPPF"
__attribute__((used, section(".rodata_custom_desc")))
static const RpProfDesc rpProfDesc = { RP_PROF_MAGIC, (uint8_t)RP_LIBS_PROFILE, {0,0,0} };
static inline const char* rpProfName(int p) {
  return p == 1 ? "Hemat RAM" : p == 2 ? "High Performance" : p == 3 ? "Kustom" : "Bawaan core";
}
