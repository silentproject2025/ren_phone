#pragma once
// =====================================================================
//  musEq.h -- MUS_EQ_V1: equalizer 7 band untuk pemutar SPK (musspk.h)
//
//  Jalur: Helix -> spkWritePcm() -> [EQ biquad x7 per kanal] -> volume -> I2S
//   - 7 filter peaking (RBJ), float, direct form II transposed. Koefisien dihitung
//     ulang HANYA saat slider/preset berubah atau sample rate ganti (bukan per sampel).
//   - Pre-gain otomatis turun mengikuti boost tertinggi + soft limiter, jadi tidak pecah.
//   - Semua gain 0 dB (atau EQ mati) = bypass penuh: jalur audio identik dgn sebelum EQ.
//   - Tidak berlaku utk output Bluetooth (TWS lewat CAM) -- audionya tidak lewat sini.
//
//  Thread: UI menulis eqOn/eqGain/eqPreset lalu menaikkan eqSeq; spkTask membaca eqSeq
//  dan menghitung ulang koefisien di thread-nya sendiri (tidak ada lock; tulis 1 byte).
//
//  Hanya tipe dasar di signature fungsi (aturan prototipe otomatis arduino-cli).
// =====================================================================
#include <Arduino.h>
#include <Preferences.h>
#include <math.h>
#include <string.h>

#define EQ_NB    7
#define EQ_NPRE  9
#define EQ_DBMAX 12
#define EQ_Q     1.0f

static const uint16_t EQ_FREQ[EQ_NB] = { 60, 150, 400, 1000, 2400, 6000, 15000 };
static const char* const EQ_FLBL[EQ_NB] = { "60", "150", "400", "1k", "2.4k", "6k", "15k" };
static const char* const EQ_PNAME[EQ_NPRE] = { "Flat", "Rock", "Jazz", "Pop", "Classic", "Bass", "Vocal", "Treble", "Speaker" };
static const int8_t EQ_PRE[EQ_NPRE][EQ_NB] = {
  {  0,  0,  0,  0,  0,  0,  0 },   // Flat
  {  5,  3, -1, -2,  1,  4,  5 },   // Rock
  {  3,  2,  1,  2, -2, -1,  1 },   // Jazz
  { -1,  2,  4,  4,  2, -1, -2 },   // Pop
  {  3,  2,  0,  0,  0,  2,  3 },   // Classic
  {  8,  6,  3,  0,  0,  0,  0 },   // Bass
  { -3, -2,  0,  3,  4,  3, -1 },   // Vocal
  {  0,  0,  0,  0,  2,  5,  7 },   // Treble
  { -5,  2,  3,  0,  2,  1,  0 },   // Speaker: kompensasi speaker HP kecil (bass dipotong, body & presence naik)
};

// ---- state bersama (UI menulis, spkTask membaca) ----
static volatile bool     eqOn      = false;
static volatile int8_t   eqGain[EQ_NB] = { 0, 0, 0, 0, 0, 0, 0 };   // dB, -12..+12
static volatile int      eqPreset  = 0;                              // 0..EQ_NPRE-1, -1 = custom
static volatile uint32_t eqSeq     = 1;                              // naik tiap perubahan

static inline bool eqAnyGain() {
  for (int i = 0; i < EQ_NB; i++) if (eqGain[i] != 0) return true;
  return false;
}
static inline int eqMatchPreset() {
  for (int p = 0; p < EQ_NPRE; p++) {
    bool same = true;
    for (int i = 0; i < EQ_NB; i++) if (eqGain[i] != EQ_PRE[p][i]) { same = false; break; }
    if (same) return p;
  }
  return -1;
}
static inline void eqSetGain(int band, int db) {
  if (band < 0 || band >= EQ_NB) return;
  if (db < -EQ_DBMAX) db = -EQ_DBMAX;
  if (db > EQ_DBMAX) db = EQ_DBMAX;
  eqGain[band] = (int8_t)db;
  eqPreset = eqMatchPreset();
  eqSeq++;
}
static inline void eqApplyPreset(int p) {
  if (p < 0 || p >= EQ_NPRE) return;
  for (int i = 0; i < EQ_NB; i++) eqGain[i] = EQ_PRE[p][i];
  eqPreset = p;
  eqOn = true;                       // memilih preset = menyalakan EQ
  eqSeq++;
}
static inline void eqToggle() { eqOn = !eqOn; eqSeq++; }

// ---- simpan / muat (NVS namespace "music", dipanggil dari blok prefs app Musik) ----
static inline void eqPrefsLoad(Preferences& p) {
  eqOn = p.getBool("eqon", false);
  int8_t g[EQ_NB];
  memset(g, 0, sizeof(g));
  if (p.getBytes("eqg", g, EQ_NB) == EQ_NB) {
    for (int i = 0; i < EQ_NB; i++) {
      int v = g[i];
      if (v < -EQ_DBMAX) v = -EQ_DBMAX;
      if (v > EQ_DBMAX) v = EQ_DBMAX;
      eqGain[i] = (int8_t)v;
    }
  }
  eqPreset = eqMatchPreset();
  eqSeq++;
}
static inline void eqPrefsSave(Preferences& p) {
  int8_t g[EQ_NB];
  for (int i = 0; i < EQ_NB; i++) g[i] = eqGain[i];
  p.putBool("eqon", eqOn);
  p.putBytes("eqg", g, EQ_NB);
}

// ---- DSP (hanya dipakai spkTask) ----
struct MusEqDsp {
  float    b0[EQ_NB], b1[EQ_NB], b2[EQ_NB], a1[EQ_NB], a2[EQ_NB];
  float    z1[2][EQ_NB], z2[2][EQ_NB];
  bool     act[EQ_NB];
  float    pre;
  uint32_t sr;
  uint32_t seen;
  bool     active;                 // true = ada yg diproses (EQ nyala & ada gain != 0)

  MusEqDsp() { sr = 0; seen = 0; active = false; pre = 1.f; memset(act, 0, sizeof(act)); resetState(); }
  void resetState() { memset(z1, 0, sizeof(z1)); memset(z2, 0, sizeof(z2)); }

  // hitung ulang bila perlu; true = EQ harus memproses blok ini
  bool prepare(uint32_t rate) {
    if (rate < 8000) rate = 44100;
    if (seen == eqSeq && sr == rate) return active;
    if (sr != rate) resetState();
    sr = rate; seen = eqSeq;
    bool on = eqOn;
    int8_t g[EQ_NB]; int maxBoost = 0; bool any = false;
    for (int i = 0; i < EQ_NB; i++) { g[i] = eqGain[i]; if (g[i] > maxBoost) maxBoost = g[i]; if (g[i] != 0) any = true; }
    active = on && any;
    if (!active) { for (int i = 0; i < EQ_NB; i++) act[i] = false; pre = 1.f; return false; }
    const float fs = (float)rate;
    for (int i = 0; i < EQ_NB; i++) {
      const float f = (float)EQ_FREQ[i];
      if (g[i] == 0 || f > 0.45f * fs) { act[i] = false; continue; }   // pita di atas Nyquist-ish dilewati
      const float A  = powf(10.f, (float)g[i] / 40.f);
      const float w0 = 6.2831853f * f / fs;
      const float cw = cosf(w0), sw = sinf(w0);
      const float al = sw / (2.f * EQ_Q);
      const float a0 = 1.f + al / A;
      b0[i] = (1.f + al * A) / a0;
      b1[i] = (-2.f * cw) / a0;
      b2[i] = (1.f - al * A) / a0;
      a1[i] = (-2.f * cw) / a0;
      a2[i] = (1.f - al / A) / a0;
      act[i] = true;
    }
    pre = powf(10.f, -(0.5f * (float)maxBoost) / 20.f);                 // turunkan sebagian dari boost tertinggi
    return true;
  }

  inline float run(int c, float x) {
    for (int i = 0; i < EQ_NB; i++) {
      if (!act[i]) continue;
      const float y = b0[i] * x + z1[c][i];
      z1[c][i] = b1[i] * x - a1[i] * y + z2[c][i];
      z2[c][i] = b2[i] * x - a2[i] * y;
      x = y;
    }
    return x;
  }
  static inline int32_t soft(float v) {                                  // limiter lembut di atas ~73% skala
    float a = fabsf(v);
    if (a > 24000.f) a = 24000.f + 8767.f * tanhf((a - 24000.f) / 8767.f);
    if (a > 32767.f) a = 32767.f;
    return (int32_t)(v < 0.f ? -a : a);
  }
  // buf = stereo interleaved int16 (belum kena volume); in-place; g = gain volume 0..256
  void process(int16_t* buf, size_t frames, int g) {
    for (size_t i = 0; i < frames; i++) {
      const float l = run(0, (float)buf[2 * i]     * pre);
      const float r = run(1, (float)buf[2 * i + 1] * pre);
      buf[2 * i]     = (int16_t)((soft(l) * g) >> 8);
      buf[2 * i + 1] = (int16_t)((soft(r) * g) >> 8);
    }
  }
};
