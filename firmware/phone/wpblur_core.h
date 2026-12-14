// =====================================================================
// wpblur_core.h -- logika murni (tanpa Arduino) utk blur wallpaper di balik widget Home   // WP_BLUR_V1
// =====================================================================
// Masalah: kaca widget lama (drawFrostCard) hanya mengambil 3x2 titik warna di belakang kartu, jadi yg tampak
// cuma kabut warna -- bukan foto yg benar-benar buram seperti Style "Blur" di app Wallpaper.
// Solusi: wallpaper diburamkan SEKALI saat dimuat (di resolusi 1/WPB_DIV supaya murah & hemat PSRAM), lalu
// tiap kartu tinggal membaca piksel dari salinan buram itu. Wallpaper diam di layar, jadi koordinat layar
// kartu = koordinat salinan buram.
//
// Salinan buram disimpan RGB565 urutan NATIVE (bukan big-endian sprite). Hanya wpbDownscaleBE() dan
// wpbComposeSpan() yg menyentuh urutan big-endian sprite (swap565). Fungsi static inline, tanpa alokasi heap
// (pemanggil menyediakan buffer). Diuji lewat tests/wallpaper/test_wpblur.cpp.
// =====================================================================
#ifndef WPBLUR_CORE_H
#define WPBLUR_CORE_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>      // snprintf (wpcName)

#ifndef WPB_DIV
#define WPB_DIV 2            // salinan buram = 1/2 resolusi layar (77 KB utk layar 320x480). 1 = penuh, 4 = sangat hemat
#endif
#ifndef WPB_RADIUS
#define WPB_RADIUS 4         // radius box blur (piksel salinan). 4 @ 1/2 res, 3 lintasan ~ sigma 9 px layar. Makin besar makin buram
#endif
#ifndef WPB_PASSES
#define WPB_PASSES 3         // 3 box blur ~ gaussian
#endif
#define WPB_MAX_W 640        // batas lebar salinan buram (penampung baris di stack); layar lebih lebar -> naikkan

static inline int wpbDimW(int sw) { return (sw + WPB_DIV - 1) / WPB_DIV; }
static inline int wpbDimH(int sh) { return (sh + WPB_DIV - 1) / WPB_DIV; }
// byte yg dibutuhkan: salinan buram (A) + buffer kerja (B, sama besar, sementara) + jumlah per kolom
static inline size_t wpbBytes(int sw, int sh) { return (size_t)wpbDimW(sw) * (size_t)wpbDimH(sh) * 2u; }

static inline uint16_t wpbSwap(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }

// "spread" 565 -> 0x07E0F81F: 3 kanal dihitung sekaligus di satu uint32
static inline uint32_t wpbSpread(uint16_t c) { return ((uint32_t)c | ((uint32_t)c << 16)) & 0x07E0F81Fu; }
// campur piksel b (565 native) dgn warna konstan cp (hasil wpbSpread), bobot warna a5 = 0..32 (32 = warna penuh)
static inline uint16_t wpbMix(uint16_t b, uint32_t cp, uint32_t a5) {
  if (a5 > 32u) a5 = 32u;
  uint32_t r = (wpbSpread(b) * (32u - a5) + cp * a5 + 0x02008010u) >> 5;   // +16 per kanal = pembulatan (tanpa ini hasil condong gelap ~1 level)
  r &= 0x07E0F81Fu;
  return (uint16_t)(r | (r >> 16));
}

// perkecil sprite big-endian (swap565) sw x sh -> native w x h (rata-rata blok WPB_DIV x WPB_DIV). dst: wpbDimW*wpbDimH.
static inline void wpbDownscaleBE(const uint16_t* srcBE, int sw, int sh, uint16_t* dst) {
  const int bw = wpbDimW(sw), bh = wpbDimH(sh);
  for (int by = 0; by < bh; by++) {
    int y0 = by * WPB_DIV, y1 = y0 + WPB_DIV; if (y1 > sh) y1 = sh;
    for (int bx = 0; bx < bw; bx++) {
      int x0 = bx * WPB_DIV, x1 = x0 + WPB_DIV; if (x1 > sw) x1 = sw;
      uint32_t r = 0, g = 0, b = 0; int c = 0;
      for (int y = y0; y < y1; y++) {
        const uint16_t* p = srcBE + (size_t)y * (size_t)sw;
        for (int x = x0; x < x1; x++) {
          uint16_t v = wpbSwap(p[x]);
          r += (v >> 11) & 0x1F; g += (v >> 5) & 0x3F; b += v & 0x1F; c++;
        }
      }
      if (c <= 0) c = 1;
      dst[(size_t)by * (size_t)bw + (size_t)bx] =
        (uint16_t)((((r + (uint32_t)c / 2) / (uint32_t)c) << 11) | (((g + (uint32_t)c / 2) / (uint32_t)c) << 5) | ((b + (uint32_t)c / 2) / (uint32_t)c));
    }
  }
}

// satu lintasan box blur HORIZONTAL pada satu baris (tepi = ulangi piksel tepi), in-place. row: w piksel native.
static inline void wpbBlurRowH(uint16_t* row, int w, int rad) {
  if (w <= 1 || rad <= 0 || w > WPB_MAX_W) return;
  uint16_t src[WPB_MAX_W];
  memcpy(src, row, (size_t)w * 2);
  const int n = 2 * rad + 1;
  int sr = 0, sg = 0, sb = 0;
  for (int i = -rad; i <= rad; i++) {
    int xi = i < 0 ? 0 : (i >= w ? w - 1 : i);
    uint16_t c = src[xi];
    sr += (c >> 11) & 0x1F; sg += (c >> 5) & 0x3F; sb += c & 0x1F;
  }
  for (int x = 0; x < w; x++) {
    row[x] = (uint16_t)((((sr + n / 2) / n) << 11) | (((sg + n / 2) / n) << 5) | ((sb + n / 2) / n));
    int xa = x + 1 + rad; if (xa >= w) xa = w - 1;
    int xr = x - rad;     if (xr < 0) xr = 0;
    uint16_t ca = src[xa], cr = src[xr];
    sr += (int)((ca >> 11) & 0x1F) - (int)((cr >> 11) & 0x1F);
    sg += (int)((ca >> 5) & 0x3F)  - (int)((cr >> 5) & 0x3F);
    sb += (int)(ca & 0x1F)         - (int)(cr & 0x1F);
  }
}

// satu lintasan box blur VERTIKAL src -> dst (beda buffer), w x h, baris demi baris (akses berurutan, ramah cache PSRAM)
// dgn jumlah berjalan per kolom. sums: 3*w int32. tepi = ulangi baris tepi.
static inline void wpbBlurVOut(const uint16_t* src, uint16_t* dst, int w, int h, int rad, int32_t* sums) {
  if (w <= 0 || h <= 0) return;
  if (h == 1 || rad <= 0) { memcpy(dst, src, (size_t)w * (size_t)h * 2); return; }
  int32_t* sr = sums; int32_t* sg = sums + w; int32_t* sb = sums + 2 * w;
  const int n = 2 * rad + 1;
  for (int x = 0; x < w; x++) { sr[x] = 0; sg[x] = 0; sb[x] = 0; }
  for (int i = -rad; i <= rad; i++) {
    int yi = i < 0 ? 0 : (i >= h ? h - 1 : i);
    const uint16_t* p = src + (size_t)yi * (size_t)w;
    for (int x = 0; x < w; x++) { uint16_t c = p[x]; sr[x] += (c >> 11) & 0x1F; sg[x] += (c >> 5) & 0x3F; sb[x] += c & 0x1F; }
  }
  for (int y = 0; y < h; y++) {
    uint16_t* o = dst + (size_t)y * (size_t)w;
    for (int x = 0; x < w; x++)
      o[x] = (uint16_t)((((sr[x] + n / 2) / n) << 11) | (((sg[x] + n / 2) / n) << 5) | ((sb[x] + n / 2) / n));
    int ya = y + 1 + rad; if (ya >= h) ya = h - 1;
    int yr = y - rad;     if (yr < 0) yr = 0;
    const uint16_t* pa = src + (size_t)ya * (size_t)w;
    const uint16_t* pr = src + (size_t)yr * (size_t)w;
    for (int x = 0; x < w; x++) {
      uint16_t ca = pa[x], cr = pr[x];
      sr[x] += (int)((ca >> 11) & 0x1F) - (int)((cr >> 11) & 0x1F);
      sg[x] += (int)((ca >> 5) & 0x3F)  - (int)((cr >> 5) & 0x3F);
      sb[x] += (int)(ca & 0x1F)         - (int)(cr & 0x1F);
    }
  }
}

// blur penuh (WPB_PASSES x [H lalu V]) pada a (w x h, native). b = buffer kerja sebesar a. Hasil AKHIR selalu di a.
static inline void wpbBlur(uint16_t* a, uint16_t* b, int w, int h, int rad, int passes, int32_t* sums) {
  if (w <= 0 || h <= 0 || rad <= 0 || passes <= 0) return;
  bool inA = true;
  for (int p = 0; p < passes; p++) {
    uint16_t* cur = inA ? a : b; uint16_t* oth = inA ? b : a;
    for (int y = 0; y < h; y++) wpbBlurRowH(cur + (size_t)y * (size_t)w, w, rad);
    wpbBlurVOut(cur, oth, w, h, rad, sums);
    inA = !inA;
  }
  if (!inA) memcpy(a, b, (size_t)w * (size_t)h * 2);
}

// baca satu piksel buram di koordinat LAYAR (x,y), dijepit ke tepi. blur: native w x h (bw x bh).
static inline uint16_t wpbAt(const uint16_t* blur, int bw, int bh, int x, int y) {
  int bx = x / WPB_DIV, by = y / WPB_DIV;
  if (bx < 0) bx = 0; else if (bx >= bw) bx = bw - 1;
  if (by < 0) by = 0; else if (by >= bh) by = bh - 1;
  return blur[(size_t)by * (size_t)bw + (size_t)bx];
}

// satu potongan baris kartu: n piksel mulai x0 (koordinat layar) di baris layar y, dicampur warna konstan (cp,a5),
// ditulis ke outBE dalam urutan big-endian (swap565) siap utk pushImage((lgfx::swap565_t*)outBE).
static inline void wpbComposeSpan(const uint16_t* blur, int bw, int bh, int x0, int y, int n,
                                  uint32_t cp, uint32_t a5, uint16_t* outBE) {
  int by = y / WPB_DIV; if (by < 0) by = 0; else if (by >= bh) by = bh - 1;
  const uint16_t* row = blur + (size_t)by * (size_t)bw;
  for (int i = 0; i < n; i++) {
    int bx = (x0 + i) / WPB_DIV; if (bx < 0) bx = 0; else if (bx >= bw) bx = bw - 1;
    outBE[i] = wpbSwap(wpbMix(row[bx], cp, a5));
  }
}

// =====================================================================
// WPPIPE_V1 -- berkas cache wallpaper buatan Luckfox (program wpprep), dibaca HP tanpa decode JPEG.
// Dipakai bersama oleh HP (phone.ino) dan wpprep.cpp supaya format & penamaan tidak bisa berbeda. Diuji: tests/wpprep.
//   Isi   : [WPC_HDR byte header][gambar W*H piksel RGB565, urutan BIG-endian sprite][salinan buram bw*bh piksel native]
//   Header: 0-3 "RPW1" | 4-5 W | 6-7 H | 8-11 ukuran file sumber | 12 WPB_DIV | 13 WPB_RADIUS | 14 WPB_PASSES | 15 = 0 (little-endian)
//   Nama  : /.wpc/<path sumber tanpa '/' awal, '/' -> '_'>_<W>x<H>.wp   (mis. /.wpc/wallpaper2.jpg_480x320.wp)
// Cache dianggap cocok hanya bila ukuran layar dan ukuran file sumber sama; gambar tetap boleh dipakai walau
// parameter blur beda (wpcBlurMatches() false -> HP membuat salinan buramnya sendiri).
// =====================================================================
#define WPC_HDR 16
// BLUR_DITHER_V1: revisi isi salinan buram (header byte 15). 0 = RGB565 polos (lama), 1 = dihitung dari RGB888 + dither. Cache revisi lama tetap
// boleh dipakai HP (format sama), tapi wpprep menganggapnya usang dan HP meminta wpprep membuatnya ulang -> blur baru terpasang otomatis.
#define WPC_BLUR_REV 1
static inline size_t wpcImgBytes(int w, int h)  { return (size_t)w * (size_t)h * 2u; }
static inline size_t wpcBlurBytes(int w, int h) { return (size_t)wpbDimW(w) * (size_t)wpbDimH(h) * 2u; }
static inline size_t wpcFileSize(int w, int h)  { return (size_t)WPC_HDR + wpcImgBytes(w, h) + wpcBlurBytes(w, h); }

// 0 = ok, -1 = terpotong (cap kurang)
static inline int wpcName(const char* src, int w, int h, char* out, size_t cap) {
  while (*src == '/') src++;
  int n = snprintf(out, cap, "/.wpc/");
  if (n < 0 || (size_t)n >= cap) return -1;
  size_t i = (size_t)n;
  for (; *src; src++) { if (i + 1 >= cap) return -1; out[i++] = (*src == '/') ? '_' : *src; }
  out[i] = 0;
  int m = snprintf(out + i, cap - i, "_%dx%d.wp", w, h);
  return (m < 0 || (size_t)m >= cap - i) ? -1 : 0;
}
static inline void wpcPut16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void wpcPut32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static inline uint32_t wpcGet16(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static inline uint32_t wpcGet32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static inline void wpcPutHdr(uint8_t* p, int w, int h, uint32_t srcSize) {
  memcpy(p, "RPW1", 4); wpcPut16(p + 4, (uint32_t)w); wpcPut16(p + 6, (uint32_t)h); wpcPut32(p + 8, srcSize);
  p[12] = (uint8_t)WPB_DIV; p[13] = (uint8_t)WPB_RADIUS; p[14] = (uint8_t)WPB_PASSES; p[15] = (uint8_t)WPC_BLUR_REV;
}
static inline int wpcRevOk(const uint8_t* p) { return p[15] == (uint8_t)WPC_BLUR_REV; }
// 0 = cache cocok utk layar w x h dan file sumber sebesar srcSize; selain itu jangan dipakai. fileSize = ukuran berkas cache.
static inline int wpcCheckHdr(const uint8_t* p, int w, int h, uint32_t srcSize, size_t fileSize) {
  if (memcmp(p, "RPW1", 4) != 0) return 1;
  if (wpcGet16(p + 4) != (uint32_t)w || wpcGet16(p + 6) != (uint32_t)h) return 2;
  if (wpcGet32(p + 8) != srcSize) return 3;
  const size_t imgOnly = (size_t)WPC_HDR + wpcImgBytes(w, h);
  if (fileSize != imgOnly + wpcBlurBytes(w, h) && fileSize != imgOnly) return 4;
  return 0;
}
// true = salinan buram di berkas dibuat dgn parameter yg sama dgn build ini (boleh dipakai langsung)
static inline int wpcBlurMatches(const uint8_t* p) { return p[12] == (uint8_t)WPB_DIV && p[13] == (uint8_t)WPB_RADIUS && p[14] == (uint8_t)WPB_PASSES; }

#endif
