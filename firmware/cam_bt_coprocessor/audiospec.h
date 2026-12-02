// audiospec.h -- analisis spektrum 32 pita (Goertzel, jendela Hann 512 sampel) dari PCM yang SEDANG diputar.
// Header-only, tanpa dependensi (Arduino maupun host). ~0,5 ms per analisis di ESP32 @240 MHz.
#pragma once
#include <stdint.h>
#include <math.h>
#define SPEC_NB 32
#define SPEC_N  512
struct AudioSpec {
  int16_t  ring[SPEC_N];          // sampel mono terakhir (melingkar); ditulis dari callback audio
  volatile uint32_t wp;
  float    coef[SPEC_NB];
  float    win[SPEC_N];
  uint32_t sr;
  bool     ready;
  static float bandFreq(int i) {  // pusat pita, log 70 Hz .. 12 kHz
    return 70.f * powf(12000.f / 70.f, (float)i / (float)(SPEC_NB - 1));
  }
  void setRate(uint32_t rate) {
    if (rate < 8000) rate = 44100;
    if (ready && rate == sr) return;
    sr = rate;
    for (int i = 0; i < SPEC_NB; i++) {
      float f = bandFreq(i); if (f > 0.45f * (float)sr) f = 0.45f * (float)sr;
      coef[i] = 2.f * cosf(6.2831853f * f / (float)sr);
    }
    if (!ready) for (int n = 0; n < SPEC_N; n++) win[n] = 0.5f - 0.5f * cosf(6.2831853f * (float)n / (float)(SPEC_N - 1));
    ready = true;
  }
  void clear() { for (int i = 0; i < SPEC_N; i++) ring[i] = 0; wp = 0; }
  // dipanggil dari callback audio: ch = 1 (mono) atau 2 (L,R berselang-seling)
  inline void push(const int16_t* pcm, int frames, int ch) {
    uint32_t w = wp;
    if (ch >= 2) for (int i = 0; i < frames; i++) ring[w++ & (SPEC_N - 1)] = (int16_t)(((int)pcm[2 * i] + (int)pcm[2 * i + 1]) >> 1);
    else         for (int i = 0; i < frames; i++) ring[w++ & (SPEC_N - 1)] = pcm[i];
    wp = w;
  }
  // hasil: 32 byte, 0..255 (skala dB: -62..-6 dBFS + kemiringan +12 dB ke arah treble)
  void compute(uint8_t* out) {
    if (!ready) setRate(44100);
    float x[SPEC_N];
    uint32_t w = wp;
    for (int n = 0; n < SPEC_N; n++) x[n] = (float)ring[(w + n) & (SPEC_N - 1)] * (1.f / 32768.f) * win[n];
    for (int b = 0; b < SPEC_NB; b++) {
      float c = coef[b], s1 = 0.f, s2 = 0.f;
      for (int n = 0; n < SPEC_N; n++) { float s0 = x[n] + c * s1 - s2; s2 = s1; s1 = s0; }
      float p = s1 * s1 + s2 * s2 - c * s1 * s2; if (p < 1e-12f) p = 1e-12f;
      float amp = sqrtf(p) * (4.f / (float)SPEC_N);          // 1.0 = sinus skala penuh
      float db = 20.f * log10f(amp) + 12.f * (float)b / (float)(SPEC_NB - 1);
      float v = (db + 62.f) * (1.f / 56.f);
      if (v < 0.f) v = 0.f; if (v > 1.f) v = 1.f;
      out[b] = (uint8_t)(v * 255.f + 0.5f);
    }
  }
};
