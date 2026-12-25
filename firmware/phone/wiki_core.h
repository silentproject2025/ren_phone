// wiki_core.h -- WIKI_APP_V1: bagian murni (tanpa Arduino), dipakai wiki_renphone.ino dan tes PC (tests/wiki).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define WIKI_MAX_IMG 8

static inline int wkHex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Lipat satu code point ke ASCII (font bawaan hanya ASCII). Mengembalikan teks pengganti ("" = dibuang).
static inline const char* wkFold(uint32_t cp) {
  static char one[2];
  if (cp == '\n') return "\n";
  if (cp == '\t' || cp == 0xA0 || (cp >= 0x2000 && cp <= 0x200A)) return " ";
  if (cp >= 32 && cp < 127) { one[0] = (char)cp; one[1] = 0; return one; }
  if (cp >= 0xC0 && cp <= 0xFF) {
    static const char* T = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    one[0] = T[cp - 0xC0]; one[1] = 0; return one;
  }
  if (cp >= 0x2010 && cp <= 0x2015) return "-";
  if (cp == 0x2018 || cp == 0x2019 || cp == 0x2032) return "'";
  if (cp == 0x201C || cp == 0x201D || cp == 0x2033) return "\"";
  if (cp == 0x2026) return "...";
  if (cp == 0x2022 || cp == 0xB7) return "*";
  if (cp == 0x2212) return "-";
  if (cp == 0xD7) return "x";
  return "";
}

// Baca string JSON mulai s[p] (tepat SESUDAH tanda kutip pembuka). ascii=true: dilipat ke ASCII.
// Mengembalikan jumlah byte di out (selalu diakhiri NUL).
static inline size_t wkJsonStr(const char* s, size_t n, size_t p, char* out, size_t cap, bool ascii, bool json = true) {
  size_t w = 0;
  if (!cap) return 0;
  while (p < n && !(json && s[p] == '"')) {
    uint32_t cp; unsigned char c = (unsigned char)s[p];
    if (json && c == '\\' && p + 1 < n) {
      char e = s[p + 1]; p += 2;
      if (e == 'n') cp = '\n'; else if (e == 't') cp = '\t'; else if (e == 'r' || e == 'b' || e == 'f') continue;
      else if (e == 'u' && p + 4 <= n) {
        cp = 0; for (int i = 0; i < 4; i++) cp = cp * 16 + (uint32_t)(wkHex(s[p + i]) & 15);
        p += 4;
      } else cp = (unsigned char)e;
    } else if (c < 0x80) { cp = c; p++; }
    else {
      int ex = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : 1;
      cp = c & (0x3F >> ex); p++;
      while (ex-- && p < n && ((unsigned char)s[p] & 0xC0) == 0x80) cp = (cp << 6) | ((unsigned char)s[p++] & 0x3F);
    }
    if (ascii) {
      const char* r = wkFold(cp); size_t l = strlen(r);
      if (w + l >= cap) break;
      memcpy(out + w, r, l); w += l;
    } else {                                   // URL / judul: tetap UTF-8
      char u[4]; size_t l;
      if (cp < 0x80) { u[0] = (char)cp; l = 1; }
      else if (cp < 0x800) { u[0] = (char)(0xC0 | (cp >> 6)); u[1] = (char)(0x80 | (cp & 63)); l = 2; }
      else { u[0] = (char)(0xE0 | ((cp >> 12) & 15)); u[1] = (char)(0x80 | ((cp >> 6) & 63)); u[2] = (char)(0x80 | (cp & 63)); l = 3; }
      if (w + l >= cap) break;
      memcpy(out + w, u, l); w += l;
    }
  }
  out[w] = 0;
  return w;
}

// Posisi isi string untuk "key":" berikutnya mulai dari 'from'; -1 = tidak ada.
static inline long wkFind(const char* s, const char* key, size_t from) {
  char pat[40]; size_t k = strlen(key);
  if (k + 5 > sizeof(pat)) return -1;
  pat[0] = '"'; memcpy(pat + 1, key, k); memcpy(pat + 1 + k, "\":\"", 4);
  const char* q = strstr(s + from, pat);
  return q ? (long)(q - s + k + 4) : -1;
}

static inline void wkUrlEnc(const char* in, char* out, size_t cap) {
  static const char* H = "0123456789ABCDEF";
  size_t w = 0;
  for (; *in && w + 4 < cap; in++) {
    unsigned char c = (unsigned char)*in;
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == '.') out[w++] = (char)c;
    else { out[w++] = '%'; out[w++] = H[c >> 4]; out[w++] = H[c & 15]; }
  }
  out[w] = 0;
}

static inline uint32_t wkHash(const char* lang, const char* title) {   // FNV-1a
  uint32_t h = 2166136261u;
  for (const char* p = lang; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
  h = (h ^ '/') * 16777619u;
  for (const char* p = title; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
  return h;
}

// Potong teks jadi baris selebar 'cols' huruf. off/len menunjuk ke teks asli. Mengembalikan jumlah baris.
static inline int wkWrap(const char* t, int cols, uint32_t* off, uint8_t* len, int maxLines) {
  int n = 0; size_t p = 0;
  if (cols < 8) cols = 8;
  if (cols > 250) cols = 250;
  while (t[p] && n < maxLines) {
    int i = 0, sp = -1;
    while (i < cols && t[p + i] && t[p + i] != '\n') { if (t[p + i] == ' ') sp = i; i++; }
    int take = i; size_t next = p + i;
    if (t[p + i] == '\n') next++;
    else if (t[p + i] == ' ') next++;
    else if (t[p + i] && sp > 0) { take = sp; next = p + sp + 1; }
    off[n] = (uint32_t)p; len[n] = (uint8_t)take; n++;
    p = next;
  }
  return n;
}

// Thumbnail yang layak: http(s), JPEG/PNG, bukan hasil render SVG (umumnya ikon/bendera).
static inline bool wkImgOk(const char* u, bool lead) {
  size_t n = strlen(u);
  if (n < 12 || strncmp(u, "https://", 8)) return false;
  if (!lead && strstr(u, ".svg")) return false;
  const char* q = strchr(u, '?'); size_t e = q ? (size_t)(q - u) : n;
  if (e < 4) return false;
  char x[6] = {0}; for (int i = 0; i < 5 && e >= (size_t)(5 - i); i++) x[i] = (char)(u[e - 5 + i] | 32);
  return !strcmp(x + 1, ".jpg") || !strcmp(x + 1, ".png") || !strcmp(x, ".jpeg");
}
