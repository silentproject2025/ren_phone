#!/usr/bin/env python3
# apply_music_spectrum.py -- MUS_SPECTRUM_V1
# Jalankan dari root repo:  python3 apply_music_spectrum.py   (--check = cek anchor saja)
# Visualizer app Musik: batang tipis rata-bawah (gaya referensi) yang tingginya diukur dari AUDIO YANG SEDANG DIPUTAR,
# bukan animasi sin/cos lagi.
#   * Analisis: 32 pita log 70 Hz..12 kHz, Goertzel + jendela Hann 512 sampel (header audiospec.h, ~0,5 ms/analisis)
#   * Output SPK : PCM hasil decode Helix di S3 dianalisis langsung (musspk.h -> spkWritePcm)
#   * Output BT  : CAM menganalisis PCM yang dikirim ke TWS dan menambah 32 byte di paket STATUS (23 -> 55 byte).
#                  Butuh firmware CAM/WROOM baru. Dengan CAM lama batang tetap mengikuti lagu (keras-pelan & terang-gelap
#                  dari energi + zero-crossing), tapi tanpa rincian per frekuensi.
#   * Paket STATUS tetap kompatibel dua arah (HP lama membaca 23 byte pertama, HP baru menerima CAM lama).
import os, sys
M = "MUS_SPECTRUM_V1"
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
PH = os.path.join("firmware", "phone"); CB = os.path.join("firmware", "cam_bt_coprocessor")
F_MUS = os.path.join(PH, "musicbt_renphone.ino"); F_SPK = os.path.join(PH, "musspk.h")
F_CAM = os.path.join(CB, "cam_bt_coprocessor.ino"); F_HDR = os.path.join(CB, "audiospec.h")
for p in (F_MUS, F_SPK, F_CAM):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
mus, spk, cam = rd(F_MUS), rd(F_SPK), rd(F_CAM)
if M in mus: print("sudah terpasang"); sys.exit(0)

HDR = r"""// audiospec.h -- analisis spektrum 32 pita (Goertzel, jendela Hann 512 sampel) dari PCM yang SEDANG diputar.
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
"""
BODY = r"""#include <stdint.h>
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
"""

# ================= CAM =================
cam = sub(cam, '#include "ring.h"\n', '#include "ring.h"\n#include "audiospec.h"   // MUS_SPECTRUM_V1\n', "cam include")
cam = sub(cam, 'static volatile uint32_t accSum = 0, accCnt = 0, accZc = 0;\n',
               'static volatile uint32_t accSum = 0, accCnt = 0, accZc = 0;\nstatic AudioSpec aspec;   // MUS_SPECTRUM_V1: 32 pita spektrum dari PCM yg dikirim ke TWS\n', "cam acc")
cam = sub(cam, '  // ramp gain per sample (jeda/lanjut tanpa "tek", ~6 ms) + akumulasi fitur audio\n',
               '  aspec.push((const int16_t*)fb, (int)frameCount, 2);   // MUS_SPECTRUM_V1 (sebelum gain, supaya tidak ikut ramp jeda/lanjut)\n  // ramp gain per sample (jeda/lanjut tanpa "tek", ~6 ms) + akumulasi fitur audio\n', "cam push")
cam = sub(cam, '  uint8_t b[23];\n  uint8_t fl = 0;', '  uint8_t b[55];   // MUS_SPECTRUM_V1: 23 + 32 byte spektrum\n  uint8_t fl = 0;', "cam buf")
cam = sub(cam, '  { uint32_t pe = parser.errors; b[21] = pe & 0xFF; b[22] = (pe >> 8) & 0xFF; }\n',
               '  { uint32_t pe = parser.errors; b[21] = pe & 0xFF; b[22] = (pe >> 8) & 0xFF; }\n'
               '  if ((fl & 2) && !(fl & 8)) { aspec.setRate(44100); aspec.compute(b + 23); }   // [23..54] 32 pita spektrum 0..255 (v5)\n'
               '  else memset(b + 23, 0, SPEC_NB);\n', "cam fill")
cam = sub(cam, '//  (v1 S3 cukup baca 13 byte; v2 baca 17 byte utk RYNE; v3 baca 21 byte; v4 baca 23 byte)',
               '//  [23..54] 32 pita spektrum audio yg sedang diputar, 0..255, 70 Hz..12 kHz (audiospec.h)\n'
               '//  (v1 S3 cukup baca 13 byte; v2 baca 17 byte utk RYNE; v3 baca 21 byte; v4 baca 23 byte; v5 baca 55 byte)', "cam doc")

# ================= HP: musspk.h =================
spk = sub(spk, 'using namespace libhelix;\n',
    'using namespace libhelix;\n\n// MUS_SPECTRUM_V1: analisis spektrum PCM yg diputar ke speaker (dibaca visualizer app Musik)\n' + BODY + 'static AudioSpec spkSpec EXT_RAM_BSS_ATTR;\n', "spk struct")
spk = sub(spk, '  if (!spkEnsureBuf() || !spkOpenI2S(sr)) return;\n  spkRate = sr;\n',
               '  if (!spkEnsureBuf() || !spkOpenI2S(sr)) return;\n  spkRate = sr;\n  spkSpec.setRate(sr); spkSpec.push(in, (int)frames, ch);   // MUS_SPECTRUM_V1\n', "spk push")

# ================= HP: musicbt_renphone.ino =================
mus = sub(mus, 'static volatile bool musOutSpk = false;     // true = output ke speaker MAX98357A (bukan Bluetooth/CAM); disimpan di NVS "spk"\n',
r"""static volatile bool musOutSpk = false;     // true = output ke speaker MAX98357A (bukan Bluetooth/CAM); disimpan di NVS "spk"
// MUS_SPECTRUM_V1: spektrum dari CAM (mode BT). Puncak sejak digambar terakhir, supaya transien 40 ms tidak terlewat.
#define MUS_NB 32
static volatile uint8_t  musBandPk[MUS_NB];
static volatile uint32_t musBandAt = 0;                       // millis() status berspektrum terakhir (0 = CAM lama / belum ada)
static volatile float    musLoudNow = 0.f, musBrightNow = 0.f; // cadangan utk CAM lama: energi & kecerahan 0..1
static volatile uint32_t musLoudAt = 0;
""", "mus statics")
mus = sub(mus, 'static float    musEq[16];', 'static float    musEq[MUS_NB];', "mus eq")
mus = sub(mus, '            if (P.len >= 23) { musCamRxErr = (uint32_t)P.payload[21] | ((uint32_t)P.payload[22] << 8); musCamRxErrOk = true; }   // status v4\n',
r"""            if (P.len >= 23) { musCamRxErr = (uint32_t)P.payload[21] | ((uint32_t)P.payload[22] << 8); musCamRxErrOk = true; }   // status v4
            if (P.len >= 23 + MUS_NB) {                // status v5 (MUS_SPECTRUM_V1): 32 pita spektrum
              for (int i = 0; i < MUS_NB; i++) { uint8_t v = P.payload[23 + i]; if (v > musBandPk[i]) musBandPk[i] = v; }
              musBandAt = millis() | 1u;
            }
""", "mus parse")
mus = sub(mus, '                ryne->onAudio(loud, br, pl, millis());',
               '                musLoudNow = loud; musBrightNow = br; musLoudAt = millis() | 1u;   // MUS_SPECTRUM_V1 (cadangan CAM lama)\n                ryne->onAudio(loud, br, pl, millis());', "mus loud")
a = mus.index('static void musDrawEq(LGFX_Sprite& s, bool playing) {')
b = mus.index('\n}\n\nstatic bool ryvChipRect', a)
NEW = r"""static void musDrawEq(LGFX_Sprite& s, bool playing) {   // MUS_SPECTRUM_V1: batang tipis rata-bawah, tinggi = spektrum audio yg sedang diputar
  if (mEqH <= 0) return;
  const int n = MUS_NB;
  int pitch = mEqW / n; if (pitch < 2) pitch = 2;
  int gap = pitch / 2; if (gap < 1) gap = 1;
  int bw = pitch - gap; if (bw < 1) bw = 1;
  int x0 = mEqX + (mEqW - (n * pitch - gap)) / 2;
  uint8_t raw[MUS_NB]; bool have = false;
  uint32_t now = millis();
  if (playing) {
    if (musOutSpk) {                                                    // speaker: PCM Helix di S3
      if (spkSpec.ready) { spkSpec.compute(raw); have = true; }
    } else if (musBandAt && (uint32_t)(now - musBandAt) < 400) {        // BT: spektrum dari CAM (puncak sejak gambar terakhir)
      for (int i = 0; i < n; i++) { raw[i] = musBandPk[i]; musBandPk[i] = 0; }
      have = true;
    } else if (musLoudAt && (uint32_t)(now - musLoudAt) < 600) {        // CAM lama: hanya energi + kecerahan -> bentuk miring sesuai lagu
      float ld = musLoudNow, br = musBrightNow;
      for (int i = 0; i < n; i++) {
        float x = (float)i / (float)(n - 1);
        float v = ld * 1.3f * ((1.f - x) * (1.f - br) + x * br * 1.4f + 0.15f);
        raw[i] = (uint8_t)(v < 0.f ? 0 : v > 1.f ? 255 : v * 255.f);
      }
      have = true;
    }
  }
  uint16_t col = musAcc();
  uint16_t dim = blend565(T().bg, T().text, 40);
  for (int i = 0; i < n; i++) {
    float tgt = have ? (float)raw[i] * (1.f / 255.f) : 0.f;
    musEq[i] += (tgt - musEq[i]) * (tgt > musEq[i] ? 0.8f : 0.35f);    // naik cepat, turun pelan
    int h = (int)(musEq[i] * (float)mEqH + 0.5f);
    int x = x0 + i * pitch;
    s.fillRect(x, mEqY + mEqH - 1, bw, 1, dim);                         // garis titik di dasar
    if (h > 1) s.fillRect(x, mEqY + mEqH - h, bw, h, col);
  }"""
mus = mus[:a] + NEW + mus[b:]

if CHECK: print("OK: semua anchor ditemukan"); sys.exit(0)
wr(F_HDR, HDR); wr(F_CAM, cam); wr(F_SPK, spk); wr(F_MUS, mus)
print("terpasang: " + M)
