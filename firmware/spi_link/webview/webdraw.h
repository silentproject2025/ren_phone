#pragma once
// webdraw.h -- WEB_LFX_V1: gambar baris sel teks (webtext.h) ke frame 320x200 berpalet (format vframe.h). Murni, bisa diuji di PC.
#include <stdint.h>
#include <string.h>
#include "font6x9.h"
#include "webtext.h"

#define WD_W 320
#define WD_H 200
#define WD_LH 10                          // tinggi baris
#define WD_ROWS 19                        // baris teks terlihat
#define WD_X0 4
#define WD_STATUS_Y (WD_ROWS * WD_LH)     // 190

enum { WP_BG = 0, WP_TEXT, WP_HEAD, WP_LINK, WP_DIM, WP_BOLD, WP_SELBG, WP_BARBG, WP_BARTXT, WP_THUMB, WP_ERR, WP_COUNT };

static void wd_aa_palette(uint16_t* pal);
static void wd_palette(uint16_t* pal) {   // RGB565 asli, sama dengan program lain di jalur video
  memset(pal, 0, 256 * sizeof(uint16_t));
  pal[WP_BG]     = 0x0842;  // hampir hitam kebiruan
  pal[WP_TEXT]   = 0xCE79;  // abu terang
  pal[WP_HEAD]   = 0xFE60;  // kuning
  pal[WP_LINK]   = 0x5D7F;  // biru muda
  pal[WP_DIM]    = 0x7BCF;  // abu
  pal[WP_BOLD]   = 0xFFFF;  // putih
  pal[WP_SELBG]  = 0x2B5F;  // biru tua terang (latar link terpilih)
  pal[WP_BARBG]  = 0x2104;
  pal[WP_BARTXT] = 0xFFFF;
  pal[WP_THUMB]  = 0x4A69;
  pal[WP_ERR]    = 0xF9A6;
  wd_aa_palette(pal);
}

#include "fontaa.h"
// indeks 11..31: campuran warna teks dengan latarnya (3 tingkat per pasangan) untuk tepi huruf halus
static const uint8_t wd_aa[7][2] = { {WP_TEXT,WP_BG}, {WP_HEAD,WP_BG}, {WP_LINK,WP_BG}, {WP_DIM,WP_BG}, {WP_BOLD,WP_BG}, {WP_BOLD,WP_SELBG}, {WP_BARTXT,WP_BARBG} };
static void wd_aa_palette(uint16_t* pal) {
  for (int i = 0; i < 7; i++) for (int l = 1; l <= 3; l++) {
    const int f = pal[wd_aa[i][0]], g = pal[wd_aa[i][1]];
    const int r = ((f >> 11) * l + (g >> 11) * (3 - l)) / 3, gg = (((f >> 5) & 63) * l + ((g >> 5) & 63) * (3 - l)) / 3, bb = ((f & 31) * l + (g & 31) * (3 - l)) / 3;
    pal[11 + i * 3 + l - 1] = (uint16_t)((r << 11) | (gg << 5) | bb);
  }
}
static void wd_glyph(uint8_t* fb, int x, int y, char ch, uint8_t col) {
  if (ch < 32 || ch > 126) ch = '?';
  const uint8_t* g = fontaa[ch - 32];
  for (int r = 0; r < 10; r++) for (int c = 0; c < 6; c++) {
    const int a = g[r * 6 + c], xx = x + c, yy = y + r;
    if (!a || (unsigned)xx >= WD_W || (unsigned)yy >= WD_H) continue;
    uint8_t* p = &fb[yy * WD_W + xx]; int out = a >= 2 ? col : -1;
    for (int i = 0; i < 7; i++) if (wd_aa[i][0] == col && wd_aa[i][1] == *p) { out = 11 + i * 3 + a - 1; break; }
    if (out >= 0) *p = (uint8_t)out;
  }
}
static void wd_rect(uint8_t* fb, int x0, int y0, int x1, int y1, uint8_t col) {
  if (x0 < 0) { x0 = 0; }
  if (y0 < 0) { y0 = 0; }
  if (x1 > WD_W) { x1 = WD_W; }
  if (y1 > WD_H) { y1 = WD_H; }
  for (int y = y0; y < y1; y++) memset(fb + y * WD_W + x0, col, (size_t)(x1 > x0 ? x1 - x0 : 0));
}
static void wd_text(uint8_t* fb, int x, int y, const char* s, uint8_t col, int maxch) {
  for (int i = 0; s[i] && i < maxch; i++) wd_glyph(fb, x + i * F6_W, y, s[i], col);
}
static uint8_t wd_color(uint8_t at) {
  switch (at) { case WA_HEAD: return WP_HEAD; case WA_LINK: return WP_LINK; case WA_DIM: return WP_DIM; case WA_BOLD: return WP_BOLD; default: return WP_TEXT; }
}

// top = indeks baris pertama yang terlihat. sel = link terpilih (0 = tidak ada). left/right = teks bilah status.
static void wd_draw(uint8_t* fb, const wt_t* t, int top, int sel, const char* left, const char* right, int err) {
  memset(fb, WP_BG, WD_W * WD_H);
  for (int r = 0; r < WD_ROWS; r++) {
    const int li = top + r; if (li < 0 || li >= t->nlines) continue;
    const wt_line_t* l = &t->lines[li]; const int y = r * WD_LH;
    for (int c = 0; c < l->len; c++) {
      const int x = WD_X0 + c * F6_W;
      const int on = sel && l->lk[c] == sel;
      if (on) wd_rect(fb, x, y, x + F6_W, y + WD_LH, WP_SELBG);
      if (l->ch[c] != ' ') wd_glyph(fb, x, y, (char)l->ch[c], on ? WP_BOLD : wd_color(l->at[c]));
      if (l->lk[c] && !on) fb[(y + 9) * WD_W + x] = fb[(y + 9) * WD_W + x + 1] = fb[(y + 9) * WD_W + x + 2] = fb[(y + 9) * WD_W + x + 3] = fb[(y + 9) * WD_W + x + 4] = fb[(y + 9) * WD_W + x + 5] = WP_LINK;
    }
  }
  for (int i = 0; i < t->nimg; i++) {                        // WEB_IMG_V1
    const wt_img_t* im = &t->img[i]; if (!im->px) continue;
    const int y0 = (im->line - top) * WD_LH, x0 = (WD_W - im->w) / 2;
    for (int y = 0; y < im->h; y++) if (y0 + y >= 0 && y0 + y < WD_STATUS_Y) memcpy(fb + (y0 + y) * WD_W + x0, im->px + y * im->w, (size_t)im->w);
  }
  // bilah gulir tipis di tepi kanan
  if (t->nlines > WD_ROWS) {
    const int th = WD_STATUS_Y, h = th * WD_ROWS / t->nlines < 6 ? 6 : th * WD_ROWS / t->nlines;
    int y = (int)((long)(th - h) * top / (t->nlines - WD_ROWS)); if (y < 0) y = 0; if (y > th - h) y = th - h;
    wd_rect(fb, WD_W - 2, y, WD_W, y + h, WP_THUMB);
  }
  wd_rect(fb, 0, WD_STATUS_Y, WD_W, WD_H, WP_BARBG);
  const int rl = right ? (int)strlen(right) : 0;
  wd_text(fb, 3, WD_STATUS_Y + 1, left ? left : "", err ? WP_ERR : WP_BARTXT, (WD_W - 6) / F6_W - rl - 1);
  if (rl) wd_text(fb, WD_W - 3 - rl * F6_W, WD_STATUS_Y + 1, right, WP_BARTXT, rl);
}
