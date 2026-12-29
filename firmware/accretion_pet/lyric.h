// PETLYRIC_V1: lirik karaoke di bawah wajah, teks halus (anti-aliasing), digambar per baris piksel.
#pragma once
#include <string.h>
#include "lyricfont.h"

constexpr int LY_MAXROW = 8, LY_LINE = 22;
struct LyricView { char text[160]; int n, st[LY_MAXROW], len[LY_MAXROW]; };

static int lyWidth(const char* s, int n) {
  int w = 0;
  for (int i = 0; i < n; i++) { const unsigned c = (unsigned char)s[i] - 32u; if (c < 95) w += LF_ADV[c]; }
  return w;
}
// bungkus per kata sesuai lebar piksel; kata yang terlalu panjang dipotong
static void lyLayout(LyricView& v, const char* text, int maxW) {
  strncpy(v.text, text, sizeof(v.text) - 1); v.text[sizeof(v.text) - 1] = 0; v.n = 0;
  const int L = (int)strlen(v.text);
  for (int i = 0; i < L && v.n < LY_MAXROW;) {
    while (i < L && v.text[i] == ' ') i++;
    if (i >= L) break;
    int end = i, cut = -1;
    while (end < L && lyWidth(v.text + i, end - i + 1) <= maxW) { if (v.text[end] == ' ') cut = end; end++; }
    if (end < L && v.text[end] != ' ' && cut > i) end = cut;
    if (end == i) end++;
    v.st[v.n] = i; v.len[v.n] = end - i; v.n++; i = end;
  }
}
// PETLYRIC_V2: bobot kata = jumlah suku kata (kelompok vokal), koma/titik menambah jeda
static int lyWeight(const char* s, int n) {
  int w = 0, extra = 0; bool vow = false;
  for (int i = 0; i < n; i++) {
    const bool v = s[i] && strchr("aiueoyAIUEOY", s[i]);
    if (v && !vow) w++;
    vow = v;
    if (strchr(",.;:!?", s[i]) && s[i]) extra = 1;
  }
  return (w ? w : 1) * 2 + extra;
}
// posisi (indeks huruf) kata yang sedang dinyanyikan; dur = lama bernyanyi baris ini (dihitung HP)
static float lyPos(const LyricView& v, uint32_t el, uint32_t dur) {
  const char* t = v.text; const int L = (int)strlen(t);
  int total = 0;
  for (int i = 0, j; i < L; i = j + 1) { for (j = i; j < L && t[j] != ' '; j++) {} if (j > i) total += lyWeight(t + i, j - i); }
  const float at = dur ? (float)el / dur * total : (float)total;
  int sum = 0, last = 0;
  for (int i = 0, j; i < L; i = j + 1) {
    for (j = i; j < L && t[j] != ' '; j++) {}
    if (j == i) continue;
    last = i; sum += lyWeight(t + i, j - i);
    if (at < sum) break;
  }
  return last + 0.5f;
}
static inline uint16_t lyBlend(uint16_t bg, uint16_t fg, int a) {   // a = 0..15
  const int r = (bg >> 11) + ((int)(fg >> 11) - (bg >> 11)) * a / 15;
  const int g = ((bg >> 5) & 63) + ((int)((fg >> 5) & 63) - (int)((bg >> 5) & 63)) * a / 15;
  const int b = (bg & 31) + ((int)(fg & 31) - (int)(bg & 31)) * a / 15;
  return uint16_t(r << 11 | g << 5 | b);
}
// gambar satu baris piksel layar (y) ke out[0..W-1]. Dua baris teks per halaman.
static void lyRow(const LyricView& v, int y, uint16_t* out, int W, int H, float pos, uint16_t lit, uint16_t dim) {
  if (!v.n) return;
  int act = 0;
  for (int i = 1; i < v.n; i++) if (pos >= v.st[i]) act = i;
  const int first = act & ~1, count = v.n - first > 1 ? 2 : 1;
  const int top = H - 5 - count * LY_LINE;
  for (int r = 0; r < count; r++) {
    const int gy = y - (top + r * LY_LINE);
    if (gy < 0 || gy >= LF_H) continue;
    const int s = v.st[first + r], n = v.len[first + r];
    int x = (W - lyWidth(v.text + s, n)) / 2, word = s;
    for (int i = s; i < s + n; i++) {
      const unsigned c = (unsigned char)v.text[i] - 32u;
      if (i > s && v.text[i - 1] == ' ') word = i;
      if (c >= 95) continue;
      const uint16_t col = pos >= word ? lit : dim;                // satu kata menyala sekaligus
      const uint8_t* d = LF_DATA + LF_OFF[c];
      for (int gx = 0; gx < LF_W[c]; gx++) {
        const int p = gy * LF_W[c] + gx, a = (p & 1) ? d[p >> 1] & 15 : d[p >> 1] >> 4;
        if (a && x + gx >= 0 && x + gx < W) out[x + gx] = lyBlend(out[x + gx], col, a);
      }
      x += LF_ADV[c];
    }
  }
}
