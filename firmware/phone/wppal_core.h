// =====================================================================
// wppal_core.h -- WPPAL_V1: palet warna wallpaper + salinan buram kuat untuk Control Center (logika murni, tanpa Arduino).
// Dipakai bersama oleh HP (phone.ino) dan wpprep.cpp (Luckfox) supaya format tidak bisa berbeda. Diuji: tests/wppal.
//
// Berkas pendamping cache wallpaper:  <nama cache .wp> + "x"   (mis. /.wpc/wallpaper.jpg_480x320.wpx)
//   Header (WPX_HDR = 48 byte, little-endian):
//     0-3 "RPX1" | 4-5 W | 6-7 H | 8-11 ukuran file sumber | 12 WPB_DIV | 13 radius blur kuat | 14 jumlah lintasan | 15 WPX_REV
//     16 n warna (0..5) | 17 bit0 = wallpaper terang | 18 luma rata-rata 0..255 | 19 jumlah salinan buram (0/1)
//     20..39 lima entri x 4 byte: RGB565 (2 byte) | bobot 0..255 | 0
//     40..47 cadangan (0)
//   Isi: salinan buram KUAT (RGB565 native, ukuran sama dgn salinan buram .wp: wpbDimW x wpbDimH), bila byte 19 = 1.
// Salinan kuat dipakai Control Center di atas Home/app kaca, sehingga HP tidak perlu mem-blur layar tiap panel ditarik.
// =====================================================================
#ifndef WPPAL_CORE_H
#define WPPAL_CORE_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "wpblur_core.h"
#include "accent_color.h"

#define WPX_HDR       48
#define WPX_REV       1
#define WPX_CC_RADIUS 6      // sama dgn CC_BLUR_RADIUS di phone.ino (HP memeriksa; beda -> salinan tak dipakai)
#define WPX_PAL_N     5

struct WpPalEntry { uint16_t c; uint8_t w; };
struct WpPal { uint8_t n; bool light; uint8_t luma; WpPalEntry e[WPX_PAL_N]; };

// ---------------------------------------------------------------- k-means (dipanggil wpprep) ---
static inline void wppalRgb(uint16_t c, int* r, int* g, int* b) {
  *r = (((c >> 11) & 31) * 255 + 15) / 31; *g = (((c >> 5) & 63) * 255 + 31) / 63; *b = ((c & 31) * 255 + 15) / 31;
}
static inline uint16_t wppalPack565(int r, int g, int b) {
  r = r < 0 ? 0 : (r > 255 ? 255 : r); g = g < 0 ? 0 : (g > 255 ? 255 : g); b = b < 0 ? 0 : (b > 255 ? 255 : b);
  return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}
#ifndef WPPAL_PHONE   // HP tidak menghitung palet (hanya membaca hasil wpprep): jaga RAM statis ESP32
// nat: w x h piksel RGB565 NATIVE. Menghasilkan paling banyak WPX_PAL_N warna, urut dari bobot terbesar.
// Deterministik (tanpa acak): titik awal = titik terjauh dari yang sudah dipilih.
static inline void wppalCompute(const uint16_t* nat, int w, int h, WpPal* out) {
  enum { MAXS = 4096, K = WPX_PAL_N };
  memset(out, 0, sizeof *out);
  if (!nat || w <= 0 || h <= 0) return;
  int step = 1; while ((w / step) * (h / step) > MAXS) step++;
  static int sr[MAXS], sg[MAXS], sb[MAXS];
  int ns = 0; long lsum = 0;
  for (int y = step / 2; y < h && ns < MAXS; y += step)
    for (int x = step / 2; x < w && ns < MAXS; x += step) {
      wppalRgb(nat[(size_t)y * (size_t)w + (size_t)x], &sr[ns], &sg[ns], &sb[ns]);
      lsum += (sr[ns] * 299 + sg[ns] * 587 + sb[ns] * 114) / 1000; ns++;
    }
  if (ns <= 0) return;
  out->luma = (uint8_t)(lsum / ns);
  out->light = out->luma > 150;
  int cr[K], cg[K], cb[K], cnt[K];
  // titik awal
  long mr = 0, mg = 0, mb = 0; for (int i = 0; i < ns; i++) { mr += sr[i]; mg += sg[i]; mb += sb[i]; }
  mr /= ns; mg /= ns; mb /= ns;
  int first = 0; long bd = 1L << 30;
  for (int i = 0; i < ns; i++) { long d = (sr[i] - mr) * (sr[i] - mr) + (sg[i] - mg) * (sg[i] - mg) + (sb[i] - mb) * (sb[i] - mb); if (d < bd) { bd = d; first = i; } }
  int k = 1; cr[0] = sr[first]; cg[0] = sg[first]; cb[0] = sb[first];
  static long mind[MAXS];
  for (int i = 0; i < ns; i++) mind[i] = (long)(sr[i] - cr[0]) * (sr[i] - cr[0]) + (long)(sg[i] - cg[0]) * (sg[i] - cg[0]) + (long)(sb[i] - cb[0]) * (sb[i] - cb[0]);
  while (k < K) {
    int far = -1; long fd = 300;   // titik yg hampir sama dgn pusat yg ada tidak dijadikan pusat baru
    for (int i = 0; i < ns; i++) if (mind[i] > fd) { fd = mind[i]; far = i; }
    if (far < 0) break;
    cr[k] = sr[far]; cg[k] = sg[far]; cb[k] = sb[far]; k++;
    for (int i = 0; i < ns; i++) { long d = (long)(sr[i] - sr[far]) * (sr[i] - sr[far]) + (long)(sg[i] - sg[far]) * (sg[i] - sg[far]) + (long)(sb[i] - sb[far]) * (sb[i] - sb[far]); if (d < mind[i]) mind[i] = d; }
  }
  for (int it = 0; it < 8; it++) {
    long ar[K] = {0}, ag[K] = {0}, ab[K] = {0}; for (int j = 0; j < K; j++) cnt[j] = 0;
    for (int i = 0; i < ns; i++) {
      int best = 0; long bdist = 1L << 30;
      for (int j = 0; j < k; j++) { long d = (long)(sr[i] - cr[j]) * (sr[i] - cr[j]) + (long)(sg[i] - cg[j]) * (sg[i] - cg[j]) + (long)(sb[i] - cb[j]) * (sb[i] - cb[j]); if (d < bdist) { bdist = d; best = j; } }
      cnt[best]++; ar[best] += sr[i]; ag[best] += sg[i]; ab[best] += sb[i];
    }
    for (int j = 0; j < k; j++) if (cnt[j]) { cr[j] = (int)(ar[j] / cnt[j]); cg[j] = (int)(ag[j] / cnt[j]); cb[j] = (int)(ab[j] / cnt[j]); }
  }
  // urut berdasarkan bobot (turun), buang klaster kosong
  int ord[K], no = 0; for (int j = 0; j < k; j++) if (cnt[j] > 0) ord[no++] = j;
  for (int a = 1; a < no; a++) { int v = ord[a], b = a - 1; while (b >= 0 && cnt[ord[b]] < cnt[v]) { ord[b + 1] = ord[b]; b--; } ord[b + 1] = v; }
  out->n = (uint8_t)no;
  for (int i = 0; i < no; i++) {
    int j = ord[i];
    out->e[i].c = wppalPack565(cr[j], cg[j], cb[j]);
    int wt = (int)(((long)cnt[j] * 255 + ns / 2) / ns); if (wt < 1) wt = 1; if (wt > 255) wt = 255;
    out->e[i].w = (uint8_t)wt;
  }
}

#endif   // WPPAL_PHONE

// ---------------------------------------------------------------- berkas .wpx ---
static inline void wpxPut16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void wpxPut32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static inline uint32_t wpxGet16(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static inline uint32_t wpxGet32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

// nama berkas pendamping dari nama cache .wp (tambah "x"). 0 = ok
static inline int wpxName(const char* wpName, char* out, size_t cap) {
  int n = snprintf(out, cap, "%sx", wpName);
  return (n < 0 || (size_t)n >= cap) ? -1 : 0;
}
static inline size_t wpxBlurBytes(int w, int h) { return wpcBlurBytes(w, h); }
static inline size_t wpxFileSize(int w, int h, int hasBlur) { return (size_t)WPX_HDR + (hasBlur ? wpxBlurBytes(w, h) : 0u); }

static inline void wpxPutHdr(uint8_t* p, int w, int h, uint32_t srcSize, const WpPal* pal, int hasBlur) {
  memset(p, 0, WPX_HDR);
  memcpy(p, "RPX1", 4); wpxPut16(p + 4, (uint32_t)w); wpxPut16(p + 6, (uint32_t)h); wpxPut32(p + 8, srcSize);
  p[12] = (uint8_t)WPB_DIV; p[13] = (uint8_t)WPX_CC_RADIUS; p[14] = (uint8_t)WPB_PASSES; p[15] = (uint8_t)WPX_REV;
  p[16] = pal->n; p[17] = pal->light ? 1 : 0; p[18] = pal->luma; p[19] = hasBlur ? 1 : 0;
  for (int i = 0; i < WPX_PAL_N && i < pal->n; i++) { wpxPut16(p + 20 + 4 * i, pal->e[i].c); p[22 + 4 * i] = pal->e[i].w; }
}
// 0 = cocok dgn layar w x h dan file sumber srcSize
static inline int wpxCheckHdr(const uint8_t* p, int w, int h, uint32_t srcSize, size_t fileSize) {
  if (memcmp(p, "RPX1", 4) != 0) return 1;
  if (wpxGet16(p + 4) != (uint32_t)w || wpxGet16(p + 6) != (uint32_t)h) return 2;
  if (wpxGet32(p + 8) != srcSize) return 3;
  if (p[15] != (uint8_t)WPX_REV) return 4;
  if (p[16] > WPX_PAL_N) return 5;
  if (fileSize != wpxFileSize(w, h, p[19] ? 1 : 0)) return 6;
  return 0;
}
static inline bool wpxBlurUsable(const uint8_t* p) {
  return p[19] == 1 && p[12] == (uint8_t)WPB_DIV && p[13] == (uint8_t)WPX_CC_RADIUS && p[14] == (uint8_t)WPB_PASSES;
}
static inline bool wppalParse(const uint8_t* p, WpPal* out) {
  memset(out, 0, sizeof *out);
  if (p[16] == 0 || p[16] > WPX_PAL_N) return false;
  out->n = p[16]; out->light = (p[17] & 1) != 0; out->luma = p[18];
  for (int i = 0; i < out->n; i++) { out->e[i].c = (uint16_t)wpxGet16(p + 20 + 4 * i); out->e[i].w = p[22 + 4 * i]; }
  return true;
}

// ---------------------------------------------------------------- peran warna (dipanggil HP) ---
static inline uint16_t wppalMix(uint16_t a, uint16_t b, int t256) {   // a*(256-t)+b*t
  int ar, ag, ab, br, bg, bb; wppalRgb(a, &ar, &ag, &ab); wppalRgb(b, &br, &bg, &bb);
  return wppalPack565((ar * (256 - t256) + br * t256) >> 8, (ag * (256 - t256) + bg * t256) >> 8, (ab * (256 - t256) + bb * t256) >> 8);
}
// aksen dari satu klaster: hue klaster, kejenuhan separuh klaster + separuh bawaan accMake (tidak neon, tetap hidup), kecerahan dibatasi
static inline uint16_t wppalAccent(float h, float sCl, bool lightBg, bool second) {
  float sDef = lightBg ? (second ? 0.70f : 0.80f) : (second ? 0.50f : 0.58f);
  float v = lightBg ? (second ? 0.66f : 0.74f) : (second ? 0.95f : 1.00f);
  float s = 0.5f * sDef + 0.5f * sCl;
  float lo = lightBg ? 0.50f : 0.38f, hi = lightBg ? 0.90f : 0.78f;
  s = s < lo ? lo : (s > hi ? hi : s);
  uint16_t c = accHsvToRgb565(h, s, v);
  for (int i = 0; i < 8 && accLuma565(c) > 170; i++) { v *= 0.93f; c = accHsvToRgb565(h, s, v); }
  return c;
}
static inline float wppalHueDist(float a, float b) { float d = fabsf(a - b); return d > 180.0f ? 360.0f - d : d; }

// Peran: accent, accent2, tint (warna rata-rata yg sudah dijaga agar tak merusak kontras). false = palet terlalu abu-abu -> pakai aksen tema.
static inline bool wppalRoles(const WpPal& p, bool lightBg, uint16_t* accent, uint16_t* accent2, uint16_t* tint) {
  int bi = -1, si = -1; float bs = 0, bh = 0, bsat = 0, sh = 0, ssat = 0, ss = 0;
  for (int i = 0; i < p.n; i++) {
    float h, s, v; accRgb565ToHsv(p.e[i].c, h, s, v);
    if (s < 0.25f || v < 0.25f || p.e[i].w < 8) continue;
    float sc = s * v * (0.5f + (float)p.e[i].w / 255.0f);
    if (sc > bs) { bs = sc; bi = i; bh = h; bsat = s; }
  }
  if (bi < 0) return false;
  for (int i = 0; i < p.n; i++) {
    if (i == bi) continue;
    float h, s, v; accRgb565ToHsv(p.e[i].c, h, s, v);
    if (s < 0.25f || v < 0.25f || p.e[i].w < 8 || wppalHueDist(h, bh) < 35.0f) continue;
    float sc = s * v * (0.5f + (float)p.e[i].w / 255.0f);
    if (sc > ss) { ss = sc; si = i; sh = h; ssat = s; }
  }
  *accent = wppalAccent(bh, bsat, lightBg, false);
  *accent2 = (si >= 0) ? wppalAccent(sh, ssat, lightBg, true) : accMake(bh, lightBg, true);
  // tint = rata-rata berbobot; gelap -> redam sampai luma <= 90, terang -> angkat sampai luma >= 190
  long r = 0, g = 0, b = 0, wt = 0;
  for (int i = 0; i < p.n; i++) { int rr, gg, bb; wppalRgb(p.e[i].c, &rr, &gg, &bb); r += (long)rr * p.e[i].w; g += (long)gg * p.e[i].w; b += (long)bb * p.e[i].w; wt += p.e[i].w; }
  if (wt <= 0) wt = 1;
  uint16_t t = wppalPack565((int)(r / wt), (int)(g / wt), (int)(b / wt));
  for (int i = 0; i < 10 && !lightBg && accLuma565(t) > 90; i++) t = wppalMix(t, 0x0000, 40);
  for (int i = 0; i < 10 && lightBg && accLuma565(t) < 190; i++) t = wppalMix(t, 0xFFFF, 40);
  *tint = t;
  (void)sh; return true;
}

#endif
