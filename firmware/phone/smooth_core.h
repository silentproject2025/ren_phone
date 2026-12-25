#pragma once
// SMOOTH_LVGL_V1: logika murni (tanpa Arduino) yang meniru dua ide LVGL. Diuji di PC: tests/smooth/test_smooth.cpp
#include <stdint.h>

// ---- Saklar (bisa ditimpa lewat -D...) ----
#ifndef RP_FRAME_PACE
#define RP_FRAME_PACE 1     // ritme frame tetap saat bergerak; -DRP_FRAME_PACE=0 mematikan
#endif
#ifndef RP_VEL_HIST
#define RP_VEL_HIST 1       // kecepatan lempar dari riwayat sentuhan
#endif
#ifndef RP_BACKDROP_CACHE
#define RP_BACKDROP_CACHE 1 // latar buram dihitung sekali, lalu disalin
#endif
#ifndef RP_PIN_TE
#define RP_PIN_TE -1        // GPIO yang tersambung ke pin TE panel; -1 = tidak dipakai
#endif
#ifndef RP_RAM_BENCH
#define RP_RAM_BENCH 1      // sekali saat boot: bandingkan kecepatan gambar PSRAM vs SRAM internal
#endif

// ---- Kecepatan jari dari riwayat sentuhan (ide: vect_hist + peluruhan di lv_indev.c) ----
// Sampel digabung tiap >= 8 ms; bobot turun linear sampai 0 pada umur 100 ms. Jari diam sebelum
// dilepas -> kecepatan mengecil sendiri sampai 0.
struct RpVelHist {
  static const int N = 14;
  static const uint32_t WINDOW_MS = 100, BUCKET_MS = 8;
  float    d[N];     // jarak (px) dalam satu slot
  uint16_t dur[N];   // lama slot (ms)
  uint32_t end[N];   // waktu akhir slot
  int head, count;
  float accD; uint32_t lastMs;

  void reset(uint32_t now) { head = 0; count = 0; accD = 0; lastMs = now; }
  void add(uint32_t now, float delta) {
    accD += delta;
    uint32_t el = now - lastMs;
    if (el < BUCKET_MS) return;
    if (el > 50) el = 50;          // jeda panjang (frame berat) jangan mendominasi
    d[head] = accD; dur[head] = (uint16_t)el; end[head] = now;
    head = (head + 1) % N; if (count < N) count++;
    accD = 0; lastMs = now;
  }
  float velocity(uint32_t now) const {   // px per milidetik
    float sd = 0, st = 0;
    for (int i = 0; i < count; i++) {
      uint32_t age = now - end[i];
      if (age >= WINDOW_MS) continue;
      float w = 1.0f - (float)age / (float)WINDOW_MS;
      sd += d[i] * w; st += (float)dur[i] * w;
    }
    return st > 0 ? sd / st : 0.0f;
  }
};

// ---- Ritme frame tetap (ide: LV_DEF_REFR_PERIOD), periodenya menyesuaikan beban ----
// Naik (lebih lambat) setelah 2 frame berturut tidak muat; turun setelah 40 frame muat di tingkat bawahnya.
// PACER_V3_V1
#if defined(RP_BOARD_ACCRETION_V3)
#define RP_PACE_OVER   4    // frame berat berturut-turut sebelum turun
#define RP_PACE_UNDER  8    // frame ringan berturut-turut sebelum naik
#define RP_PACE_MAXLV  2    // paling lambat 33 ms (30 fps)
#else
#define RP_PACE_OVER   2
#define RP_PACE_UNDER  40
#define RP_PACE_MAXLV  3
#endif
struct RpPacer {
  int level = 0, over = 0, under = 0;
  static uint32_t periodUs(int lv) {
    static const uint32_t P[4] = { 16000, 25000, 33000, 50000 };
    return P[lv];
  }
  void reset() { level = 0; over = 0; under = 0; }
  // workUs = lama kerja satu frame (logika + gambar + kirim). Hasil: periode target (us).
  uint32_t feed(uint32_t workUs) {
    if (workUs > periodUs(level)) {
      under = 0;
      if (++over >= RP_PACE_OVER) { while (level < RP_PACE_MAXLV && workUs > periodUs(level)) level++; over = 0; }
    } else {
      over = 0;
      if (level > 0 && workUs + 2000 <= periodUs(level - 1)) {
        if (++under >= RP_PACE_UNDER) { level--; under = 0; }
      } else under = 0;
    }
    return periodUs(level);
  }
};
