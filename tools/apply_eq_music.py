#!/usr/bin/env python3
"""MUS_EQ_V1: equalizer 7 band + preset untuk app Musik (output SPK).
Jalankan dari root repo:  python3 tools/apply_eq_music.py
Aman dijalankan ulang (lewati yang sudah terpasang). Gagal keras jika teks sumber tidak cocok.

Yang dipasang:
  - firmware/phone/musEq.h        : DSP 7 filter biquad + preset + simpan NVS (file baru)
  - firmware/phone/musspk.h       : EQ disisipkan di spkWritePcm() sebelum volume
  - firmware/phone/musicbt_renphone.ino : tombol EQ (bilah judul Amp + chip pemutar lama),
                                    halaman EQ (musPage 7), muat/simpan setting
"""
import pathlib, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PH = ROOT / "firmware/phone"

MUSEQ_H = r'''#pragma once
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
'''

UI_BLOCK = r'''// =====================================================================
//  MUS_EQ_V1 -- halaman Equalizer (musPage == 7): 7 slider vertikal + preset.
//  Dibuka dari tombol "EQ" di bilah judul skin Amp (atau chip "EQ" di pemutar lama).
//  Hanya berlaku utk output SPK (audio BT lewat CAM tidak melewati musEq.h).
// =====================================================================
static int eqDrag  = -1;   // kolom slider yg sedang digeser (-1 = tidak ada)
static int eqPress = -1;   // preset yg sedang ditekan (efek tekan), -1 = tidak ada
static int eqX0, eqColW, eqTrkY0, eqTrkY1, eqChipY, eqChipW, eqChipH, eqPerRow, eqHdrY, eqHdrH, eqTgX, eqTgW;

static void musEqLayout() {
  const int W = SCR_W, H = SCR_H;
  const int top = 26, bot = H - 30;                 // 30 px bawah = home bar (ketuk = kembali)
  eqColW = (W - 24) / EQ_NB;
  eqX0 = (W - eqColW * EQ_NB) / 2;
  eqPerRow = (W >= 300) ? 5 : 3;
  const int rows = (EQ_NPRE + eqPerRow - 1) / eqPerRow;
  eqChipH = 20;
  eqChipW = (W - 24 - (eqPerRow - 1) * 3) / eqPerRow;
  eqChipY = bot - (rows * eqChipH + (rows - 1) * 3);
  eqHdrY = top; eqHdrH = 20;
  eqTgW = 50; eqTgX = W - 12 - eqTgW;
  eqTrkY0 = top + eqHdrH + 4 + 18;                  // ruang label dB di atas jalur
  eqTrkY1 = eqChipY - 8 - 20;                       // ruang label frekuensi di bawah jalur
  if (eqTrkY1 - eqTrkY0 < 40) eqTrkY1 = eqTrkY0 + 40;
}

static void musEqOpen() {
  musPage = 7; eqDrag = -1; eqPress = -1; musWaPress = 0; needRedraw = true;
}

static void musEqDraw(LGFX_Sprite& s) {
  musEqLayout();
  const uint16_t cTx = T().text, cSb = T().subtext, cAc = T().accent, cAc2 = T().accent2, cDv = T().divider, cS2 = T().surface2;
  const bool on = eqOn;
  s.setTextWrap(false, false);
  s.setTextSize(1);

  // header: judul + nama preset + saklar ON/OFF
  s.setTextColor(cTx); s.setCursor(12, eqHdrY + 6); s.print("EQUALIZER");
  { const char* nm = (eqPreset >= 0) ? EQ_PNAME[eqPreset] : "Custom";
    s.setTextColor(on ? cAc2 : cSb); s.setCursor(12 + 9 * 6 + 8, eqHdrY + 6); s.print(nm); }
  nyxAaRR(s, eqTgX, eqHdrY, eqTgW, eqHdrH - 2, (eqHdrH - 2) / 2, on ? cAc : cS2);
  { const char* t = on ? "ON" : "OFF"; int tw = s.textWidth(t);
    s.setTextColor(on ? T().bg : cSb); s.setCursor(eqTgX + (eqTgW - tw) / 2, eqHdrY + 5); s.print(t); }

  // 7 slider vertikal
  const int ym = (eqTrkY0 + eqTrkY1) / 2, half = (eqTrkY1 - eqTrkY0) / 2;
  const uint16_t cTrack = blend565(T().bg, cTx, 40);
  const uint16_t cFill  = on ? cAc : blend565(T().bg, cSb, 120);
  for (int i = 0; i < EQ_NB; i++) {
    const int cx = eqX0 + i * eqColW + eqColW / 2;
    const int g = eqGain[i];
    const int ty = ym - (g * half) / EQ_DBMAX;
    s.fillRect(cx - 2, eqTrkY0, 4, eqTrkY1 - eqTrkY0 + 1, cTrack);
    if (g > 0)      s.fillRect(cx - 2, ty, 4, ym - ty + 1, cFill);
    else if (g < 0) s.fillRect(cx - 2, ym, 4, ty - ym + 1, cFill);
    s.fillRect(cx - 8, ym, 17, 1, cSb);                                   // garis 0 dB
    const bool dr = (eqDrag == i);
    nyxAaCircle(s, cx, ty, dr ? 9 : 7, on ? cAc : cSb);
    nyxAaCircle(s, cx, ty, dr ? 4 : 3, T().bg);
    char b[8];
    if (g == 0) { b[0] = '0'; b[1] = 0; } else snprintf(b, sizeof(b), "%+d", g);
    int tw = s.textWidth(b);
    s.setTextColor((g != 0 && on) ? cTx : cSb); s.setCursor(cx - tw / 2, eqTrkY0 - 18); s.print(b);
    tw = s.textWidth(EQ_FLBL[i]);
    s.setTextColor(cSb); s.setCursor(cx - tw / 2, eqTrkY1 + 11); s.print(EQ_FLBL[i]);
  }

  // preset
  for (int p = 0; p < EQ_NPRE; p++) {
    const int col = p % eqPerRow, row = p / eqPerRow;
    const int x = 12 + col * (eqChipW + 3), y = eqChipY + row * (eqChipH + 3);
    const bool sel = (eqPreset == p), dn = (eqPress == p);
    nyxAaRR(s, x, y, eqChipW, eqChipH, eqChipH / 2, dn ? cDv : cS2);
    if (sel) nyxAaRRRing(s, x, y, eqChipW, eqChipH, eqChipH / 2, on ? cAc2 : cSb);
    const char* nm = EQ_PNAME[p]; int tw = s.textWidth(nm);
    s.setTextColor((sel && on) ? cAc2 : cTx); s.setCursor(x + (eqChipW - tw) / 2, y + (eqChipH - 8) / 2); s.print(nm);
  }

  if (!musOutSpk) {                                                       // EQ tidak menyentuh jalur Bluetooth
    const char* h = RPTR("EQ works on SPK output only");
    int tw = s.textWidth(h);
    s.setTextColor(T().danger); s.setCursor((SCR_W - tw) / 2, SCR_H - 24); s.print(h);
  }
}

static void musEqPrefsMark() { musPrefsDirty = true; musPrefsMs = millis(); }

static void musEqSetFromY(int i, int y) {
  const int ym = (eqTrkY0 + eqTrkY1) / 2, half = (eqTrkY1 - eqTrkY0) / 2;
  int g = (int)lroundf((float)(ym - y) * (float)EQ_DBMAX / (float)(half > 0 ? half : 1));
  if (g < -EQ_DBMAX) g = -EQ_DBMAX;
  if (g > EQ_DBMAX) g = EQ_DBMAX;
  if (g == eqGain[i]) return;
  eqSetGain(i, g);
  if (!eqOn) { eqOn = true; eqSeq++; }                                    // menggeser slider = menyalakan EQ
  if (g == 0) vibTap();                                                   // klik halus saat tepat di 0 dB
  needRedraw = true; musEqPrefsMark();
}

static void musEqTouch(int x, int y, bool held, bool isNew) {
  musEqLayout();
  if (!isNew && !held) { eqDrag = -1; eqPress = -1; needRedraw = true; return; }     // jari diangkat
  if (!isNew) { if (eqDrag >= 0) musEqSetFromY(eqDrag, y); return; }                 // geser
  eqDrag = -1; eqPress = -1;
  if (isBack(x, y)) { musPage = 0; needRedraw = true; return; }
  if (musHit(x, y, eqTgX - 8, eqHdrY - 4, eqTgW + 16, eqHdrH + 8)) { eqToggle(); musEqPrefsMark(); vibTap(); needRedraw = true; return; }
  if (y >= eqChipY - 3) {
    for (int p = 0; p < EQ_NPRE; p++) {
      const int col = p % eqPerRow, row = p / eqPerRow;
      const int cx0 = 12 + col * (eqChipW + 3), cy0 = eqChipY + row * (eqChipH + 3);
      if (!musHit(x, y, cx0 - 1, cy0 - 1, eqChipW + 2, eqChipH + 2)) continue;
      eqApplyPreset(p); eqPress = p; musEqPrefsMark(); vibTap(); needRedraw = true; return;
    }
    return;
  }
  if (y >= eqTrkY0 - 22 && y <= eqTrkY1 + 22 && x >= eqX0) {
    const int c = (x - eqX0) / eqColW;
    if (c >= 0 && c < EQ_NB) { eqDrag = c; musEqSetFromY(c, y); needRedraw = true; }
  }
}

'''

def patch(path, edits):
    s = path.read_text(encoding="utf-8")
    for tag, old, new in edits:
        if new in s:
            print(f"  = {path.name}: {tag} sudah ada"); continue
        if s.count(old) != 1:
            sys.exit(f"GAGAL {path.name}: '{tag}' cocok {s.count(old)}x (harus 1x). Kode sumber berubah?")
        s = s.replace(old, new, 1)
        print(f"  + {path.name}: {tag}")
    path.write_text(s, encoding="utf-8")

# ---- 1. file baru musEq.h ----
eqp = PH / "musEq.h"
if eqp.exists() and eqp.read_text(encoding="utf-8") == MUSEQ_H:
    print("  = musEq.h sudah ada")
else:
    eqp.write_text(MUSEQ_H, encoding="utf-8"); print("  + musEq.h ditulis")

# ---- 2. musspk.h: sisipkan EQ di jalur PCM ----
OLD_LOOP = """  const int g = spkGainQ;
  size_t done = 0;
  while (done < frames) {
    size_t n = frames - done; if (n > SPK_OUT_FRAMES) n = SPK_OUT_FRAMES;
    for (size_t i = 0; i < n; i++) {
      int32_t l, r;
      if (ch == 1) { l = r = in[done + i]; }
      else         { l = in[2 * (done + i)]; r = in[2 * (done + i) + 1]; }
      spkOut[2 * i]     = (int16_t)((l * g) >> 8);
      spkOut[2 * i + 1] = (int16_t)((r * g) >> 8);
    }
"""
NEW_LOOP = """  const int g = spkGainQ;
  const bool useEq = spkEq.prepare(sr);   // MUS_EQ_V1: false = bypass penuh (jalur lama persis)
  size_t done = 0;
  while (done < frames) {
    size_t n = frames - done; if (n > SPK_OUT_FRAMES) n = SPK_OUT_FRAMES;
    for (size_t i = 0; i < n; i++) {
      int32_t l, r;
      if (ch == 1) { l = r = in[done + i]; }
      else         { l = in[2 * (done + i)]; r = in[2 * (done + i) + 1]; }
      if (useEq) { spkOut[2 * i] = (int16_t)l; spkOut[2 * i + 1] = (int16_t)r; }   // EQ memberi volume sendiri
      else {
        spkOut[2 * i]     = (int16_t)((l * g) >> 8);
        spkOut[2 * i + 1] = (int16_t)((r * g) >> 8);
      }
    }
    if (useEq) spkEq.process(spkOut, n, g);   // MUS_EQ_V1: 7 band + pre-gain + limiter + volume
"""
patch(PH / "musspk.h", [
  ("include musEq.h",
   '#include "musfs.h"      // SPK_FFAT_V1: worker FFat + musRamLog\n',
   '#include "musfs.h"      // SPK_FFAT_V1: worker FFat + musRamLog\n#include "musEq.h"      // MUS_EQ_V1: equalizer 7 band\n'),
  ("instance spkEq",
   "static bool spkEnsureBuf() {",
   "static MusEqDsp spkEq;   // MUS_EQ_V1 (dipakai spkTask saja)\nstatic bool spkEnsureBuf() {"),
  ("spkWritePcm loop", OLD_LOOP, NEW_LOOP),
])

# ---- 3. musicbt_renphone.ino ----
INO = PH / "musicbt_renphone.ino"
TOUCH_OLD = """      vibTap(); needRedraw = true; musWaPress = 9 + i;
      if (i == 0)"""
patch(INO, [
  ("tb decl 4 tombol",
   "static int  waTbBX[3], waTbBY, waTbBW, waTbBH;\n",
   "static int  waTbBX[4], waTbBY, waTbBW, waTbBH;   // MUS_EQ_V1: BT RY SK EQ\nstatic void musEqOpen();                          // MUS_EQ_V1 (definisi di blok UI EQ, dekat drawMusic)\n"),
  ("tb layout 4 tombol",
   "  for (int i = 0; i < 3; i++) waTbBX[i] = waX + waW - 4 - (3 - i) * waTbBW - (2 - i) * 2;\n",
   "  for (int i = 0; i < 4; i++) waTbBX[i] = waX + waW - 4 - (4 - i) * waTbBW - (3 - i) * 2;   // MUS_EQ_V1\n"),
  ("tb draw klasik",
   '  waTbBtn(s, 2, "SK", musWaPress == 11);\n',
   '  waTbBtn(s, 2, "SK", musWaPress == 11);\n  waTbBtn(s, 3, "EQ", musWaPress == 13);   // MUS_EQ_V1\n'),
  ("tb draw modern",
   '  waTbBtnM(s, 2, "SK", musWaPress == 11);\n',
   '  waTbBtnM(s, 2, "SK", musWaPress == 11);\n  waTbBtnM(s, 3, "EQ", musWaPress == 13);   // MUS_EQ_V1\n'),
  ("tb touch loop",
   "    for (int i = 0; i < 3; i++) {\n      if (!musHit(x, y, waTbBX[i] - 2, waY - 2, waTbBW + 4, waTbH + 6)) continue;\n      vibTap(); needRedraw = true; musWaPress = 9 + i;\n",
   "    for (int i = 0; i < 4; i++) {   // MUS_EQ_V1: 4 tombol\n      if (!musHit(x, y, waTbBX[i] - 2, waY - 2, waTbBW + 4, waTbH + 6)) continue;\n      vibTap(); needRedraw = true; musWaPress = (i == 3) ? 13 : 9 + i;\n"),
  ("tb touch aksi EQ",
   "      else             { musSkin = (musSkin == 1) ? 2 : (musSkin == 2 ? 0 : 1);",
   "      else if (i == 3) { musEqOpen(); }   // MUS_EQ_V1\n      else             { musSkin = (musSkin == 1) ? 2 : (musSkin == 2 ? 0 : 1);"),
  ("chip EQ rect",
   "static void musDrawChips(LGFX_Sprite& s) {   // MUS_FLAT_V1: kotak berbingkai tipis\n",
   "// MUS_EQ_V1: chip \"EQ\" di header pemutar lama (muncul kalau muat, setelah chip terakhir)\n"
   "static bool musEqChipRect(int* x, int* w) {\n"
   "  int ax, aw, jx, jw, rx, rw;\n"
   "  int base = musAmpChipRect(&ax, &aw) ? ax + aw + 6 : (musJamChipRect(&jx, &jw) ? jx + jw + 6 : (ryvChipRect(&rx, &rw) ? rx + rw + 6 : mDafX + mDafW + 6));\n"
   "  *x = base; *w = 32; return *x + *w + 6 <= mTwsX;\n"
   "}\n"
   "static void musDrawChips(LGFX_Sprite& s) {   // MUS_FLAT_V1: kotak berbingkai tipis\n"),
  ("chip EQ draw",
   "  const char* st; uint16_t col;\n  char spkTxt[24];\n",
   "  { int ex, ew; if (musEqChipRect(&ex, &ew)) { musChip(s, ex, mHdrY, ew, mChipH); s.setTextColor(eqOn ? T().accent2 : T().accent); s.setCursor(ex + (ew - 12) / 2, mHdrY + 5); s.print(\"EQ\"); s.setTextColor(T().text); } }   // MUS_EQ_V1\n"
   "  const char* st; uint16_t col;\n  char spkTxt[24];\n"),
  ("chip EQ touch",
   "  if (musHit(x, y, mTwsX, mHdrY - 3, mTwsW, mChipH + 6)) { musPage = 2;",
   "  { int ex, ew; if (musEqChipRect(&ex, &ew) && musHit(x, y, ex, mHdrY - 3, ew, mChipH + 6)) { musEqOpen(); vibTap(); return; } }   // MUS_EQ_V1\n"
   "  if (musHit(x, y, mTwsX, mHdrY - 3, mTwsW, mChipH + 6)) { musPage = 2;"),
  ("prefs muat",
   '    jamSetSource((uint8_t)p.getInt("jsrc", jamSrcDefault()));   // AUDIUS_V1\n',
   '    jamSetSource((uint8_t)p.getInt("jsrc", jamSrcDefault()));   // AUDIUS_V1\n    eqPrefsLoad(p);   // MUS_EQ_V1\n'),
  ("prefs simpan",
   '    p.putInt("jsrc", (int)jamSrc);   // AUDIUS_V1\n',
   '    p.putInt("jsrc", (int)jamSrc);   // AUDIUS_V1\n    eqPrefsSave(p);   // MUS_EQ_V1\n'),
  ("blok UI EQ",
   "void drawMusic(LGFX_Sprite& s) {\n",
   UI_BLOCK + "void drawMusic(LGFX_Sprite& s) {\n"),
  ("dispatch gambar",
   "  else if (musPage == 6) musLyDraw(s);           // LYRICS_V1\n",
   "  else if (musPage == 6) musLyDraw(s);           // LYRICS_V1\n  else if (musPage == 7) musEqDraw(s);           // MUS_EQ_V1\n"),
  ("dispatch sentuh",
   "  if (musPage == 6) { musLyTouch(x, y, held, isNew); return; }",
   "  if (musPage == 7) { musEqTouch(x, y, held, isNew); return; }   // MUS_EQ_V1\n  if (musPage == 6) { musLyTouch(x, y, held, isNew); return; }"),
])

print("Selesai. Commit & push, lalu build lewat GitHub Actions.")
