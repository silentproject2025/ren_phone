// =====================================================================
// wallpaper_core.h -- logika murni (tanpa Arduino) utk app Wallpaper     // WALL_UNSPLASH_V1
// =====================================================================
// Isi:
//  1. pembuat URL: Picsum (acak) dan Unsplash (cari kata kunci / acak) + parameter gaya (hitam-putih, blur)
//  2. pembaca JSON Unsplash (/search/photos dan /photos/random) -> daftar foto (id, URL mentah, nama fotografer)
//  3. wlCoverRow565(): skala "cover" RGB888 -> RGB565 per baris (dipakai utk JPEG progresif hasil stb_image)
//  4. wlJpegEncode565(): encoder JPEG baseline kecil (RGB565 -> JPEG), supaya foto progresif bisa disimpan sbg
//     wallpaper yg dibaca JPEGDEC (JPEGDEC hanya mendukung baseline)
// Proyek ini TIDAK memakai ArduinoJson (CI tidak memasangnya), jadi pembaca JSON ditulis sendiri: sekali jalan di
// atas buffer, melewati semua field yg tak dipakai. Semua fungsi static inline, tanpa alokasi heap.
// Diuji di komputer lewat tests/wallpaper/test_wallcore.cpp.
// =====================================================================
#ifndef WALLPAPER_CORE_H
#define WALLPAPER_CORE_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define WL_ID_LEN     24
#define WL_RAW_LEN    232      // urls.raw Unsplash biasanya 120-190 karakter
#define WL_AUTH_LEN   32
#define WL_MAX_ITEMS  10
#define WL_QUERY_LEN  40

struct WlItem {
  char id[WL_ID_LEN];
  char raw[WL_RAW_LEN];
  char author[WL_AUTH_LEN];
};

// ---------------------------------------------------------------------
// teks & URL
// ---------------------------------------------------------------------
// buang urutan UTF-8 yang terpotong di ujung string (akibat batas buffer); s[n] diberi NUL. Mengembalikan panjang baru.
static inline int wlTrimUtf8(char* s, int n) {
  int i = n;
  while (i > 0 && (((uint8_t)s[i - 1]) & 0xC0) == 0x80) i--;
  if (i > 0) {
    uint8_t lead = (uint8_t)s[i - 1];
    int need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    if (need > 1 && (n - (i - 1)) < need) n = i - 1;
  }
  s[n] = 0;
  return n;
}

// rapikan kata kunci: buang spasi di tepi, lipat spasi ganda, potong di batas UTF-8. Mengembalikan panjang.
static inline int wlCleanQuery(const char* in, char* out, int cap) {
  int n = 0; bool sp = true;
  if (cap < 1) return 0;
  for (; *in && n + 1 < cap && n < WL_QUERY_LEN; in++) {
    uint8_t c = (uint8_t)*in;
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { if (!sp) { out[n++] = ' '; sp = true; } continue; }
    if (c < 0x20) continue;
    out[n++] = (char)c; sp = false;
  }
  while (n > 0 && out[n - 1] == ' ') n--;
  return wlTrimUtf8(out, n);
}

static inline void wlUrlEncode(const char* s, char* out, int cap) {
  static const char* hx = "0123456789ABCDEF";
  int n = 0;
  for (; *s && n + 4 < cap; s++) {
    uint8_t c = (uint8_t)*s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out[n++] = (char)c;
    else { out[n++] = '%'; out[n++] = hx[c >> 4]; out[n++] = hx[c & 15]; }
  }
  out[n] = 0;
}

// style: 0 normal, 1 hitam-putih, 2 blur
static inline const char* wlPicsumStyle(int style)   { return style == 1 ? "&grayscale" : style == 2 ? "&blur=2" : ""; }
static inline const char* wlUnsplashStyle(int style) { return style == 1 ? "&sat=-100"  : style == 2 ? "&blur=80" : ""; }

static inline void wlPicsumUrl(char* out, int cap, int w, int h, unsigned long seed, int style) {
  snprintf(out, (size_t)cap, "https://picsum.photos/%d/%d.jpg?random=%lu%s", w, h, seed, wlPicsumStyle(style));
}

// Endpoint API Unsplash. query kosong -> foto acak (/photos/random, count foto sekaligus); query terisi -> /search/photos
// halaman `page`. Kunci (Access Key) ikut di URL sbg client_id (header Authorization hilang saat HTTPClient dicoba ulang).
// JANGAN pernah mencetak URL ini ke Serial.
static inline void wlUnsplashApiUrl(char* out, int cap, const char* query, int page, int perPage, bool landscape, const char* key) {
  char k[96]; wlUrlEncode(key, k, sizeof(k));
  const char* ori = landscape ? "landscape" : "portrait";
  if (query && query[0]) {
    char q[WL_QUERY_LEN * 3 + 4]; wlUrlEncode(query, q, sizeof(q));
    snprintf(out, (size_t)cap, "https://api.unsplash.com/search/photos?query=%s&page=%d&per_page=%d&orientation=%s&client_id=%s",
             q, page < 1 ? 1 : page, perPage, ori, k);
  } else {
    snprintf(out, (size_t)cap, "https://api.unsplash.com/photos/random?count=%d&orientation=%s&client_id=%s", perPage, ori, k);
  }
}

// URL gambar siap pakai dari urls.raw (imgix): ukuran persis layar, potong pintar (entropy), JPEG
static inline void wlUnsplashImageUrl(char* out, int cap, const char* raw, int w, int h, int style) {
  snprintf(out, (size_t)cap, "%s%sw=%d&h=%d&fit=crop&crop=entropy&fm=jpg&q=80%s",
           raw, strchr(raw, '?') ? "&" : "?", w, h, wlUnsplashStyle(style));
}

// laporan unduhan (ping wajib sesuai pedoman API Unsplash saat foto dipakai)
static inline void wlUnsplashTrackUrl(char* out, int cap, const char* id, const char* key) {
  char k[96]; wlUrlEncode(key, k, sizeof(k));
  char i[WL_ID_LEN * 3]; wlUrlEncode(id, i, sizeof(i));
  snprintf(out, (size_t)cap, "https://api.unsplash.com/photos/%s/download?client_id=%s", i, k);
}

// ---------------------------------------------------------------------
// JSON Unsplash
// ---------------------------------------------------------------------
static inline int wlHex4(const char* p, const char* e) {
  int v = 0;
  if (e - p < 4) return -1;
  for (int i = 0; i < 4; i++) {
    char c = p[i]; v <<= 4;
    if (c >= '0' && c <= '9') v |= c - '0'; else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10; else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10; else return -1;
  }
  return v;
}

static inline void wlPutUtf8(char* out, int cap, int* n, uint32_t cp) {
  int need = cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
  if (*n + need >= cap) return;                                              // tak muat -> jangan tulis separuh huruf
  if (need == 1) out[(*n)++] = (char)cp;
  else if (need == 2) { out[(*n)++] = (char)(0xC0 | (cp >> 6)); out[(*n)++] = (char)(0x80 | (cp & 0x3F)); }
  else if (need == 3) { out[(*n)++] = (char)(0xE0 | (cp >> 12)); out[(*n)++] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[(*n)++] = (char)(0x80 | (cp & 0x3F)); }
  else { out[(*n)++] = (char)(0xF0 | (cp >> 18)); out[(*n)++] = (char)(0x80 | ((cp >> 12) & 0x3F)); out[(*n)++] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[(*n)++] = (char)(0x80 | (cp & 0x3F)); }
}

// p menunjuk SESUDAH tanda kutip pembuka. Mengisi out (boleh nullptr = lewati saja). Mengembalikan penunjuk SESUDAH kutip
// penutup, atau nullptr kalau string tak berakhir. Unsplash memakai \u0026 utk '&' dan \/ utk '/'.
static inline const char* wlJsonString(const char* p, const char* e, char* out, int cap) {
  int n = 0;
  while (p < e) {
    char c = *p;
    if (c == '"') { if (out && cap > 0) wlTrimUtf8(out, n < cap ? n : cap - 1); return p + 1; }
    if (c == '\\') {
      if (p + 1 >= e) return nullptr;
      char d = p[1]; p += 2;
      if (d == 'u') {
        int u = wlHex4(p, e);
        if (u < 0) return nullptr;
        p += 4;
        uint32_t cp = (uint32_t)u;
        if (cp >= 0xD800 && cp < 0xDC00 && e - p >= 6 && p[0] == '\\' && p[1] == 'u') {   // pasangan surrogat
          int lo = wlHex4(p + 2, e);
          if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (uint32_t)(lo - 0xDC00); p += 6; }
        }
        if (out) wlPutUtf8(out, cap, &n, cp);
      } else {
        char r = d == 'n' ? '\n' : d == 't' ? '\t' : d == 'r' ? '\r' : d == 'b' ? '\b' : d == 'f' ? '\f' : d;   // \" \\ \/ jadi dirinya
        if (out && n + 1 < cap) out[n++] = r;
      }
      continue;
    }
    if (out && n + 1 < cap) out[n++] = c;
    p++;
  }
  return nullptr;
}

#define WL_JDEPTH 8

// Membaca respons /search/photos ({"total_pages":N,"results":[{...}]}) dan /photos/random (larik di akar).
// Mengisi out[0..max-1]; totalPages (boleh nullptr) = nilai "total_pages" bila ada, selain itu -1.
// Mengembalikan jumlah foto lengkap (id + urls.raw ada). JSON terpotong di tengah tidak apa-apa: foto yg belum
// tertutup dibuang. Buffer HARUS diakhiri NUL.
static inline int wlParseUnsplash(const char* json, int len, WlItem* out, int max, int* totalPages) {
  const char* p = json; const char* e = json + len;
  char cont[WL_JDEPTH][14];       // nama kunci tempat wadah di kedalaman d dibuka
  char key[WL_JDEPTH][14];        // kunci terakhir di kedalaman d
  bool arr[WL_JDEPTH];
  int depth = 0, n = 0, itemDepth = 0;
  bool inItem = false;
  WlItem cur;
  if (totalPages) *totalPages = -1;
  memset(cont, 0, sizeof(cont)); memset(key, 0, sizeof(key)); memset(arr, 0, sizeof(arr));
  memset(&cur, 0, sizeof(cur));
  while (p < e) {
    char c = *p;
    if (c == '{' || c == '[') {
      depth++;
      if (depth < WL_JDEPTH) {
        strncpy(cont[depth], key[depth - 1], sizeof(cont[depth]) - 1); cont[depth][sizeof(cont[depth]) - 1] = 0;
        arr[depth] = (c == '[');
        key[depth][0] = 0;
        if (c == '{' && !inItem && ((depth == 3 && !strcmp(cont[2], "results")) || (depth == 2 && arr[1]))) {
          inItem = true; itemDepth = depth; memset(&cur, 0, sizeof(cur));
        }
      }
      p++; continue;
    }
    if (c == '}' || c == ']') {
      if (c == '}' && inItem && depth == itemDepth) {
        if (cur.id[0] && cur.raw[0] && n < max) out[n++] = cur;
        inItem = false;
      }
      if (depth > 0) depth--;
      p++; continue;
    }
    if (c == '"') {
      const char* q = p + 1;
      bool want = false; char* dst = nullptr; int dcap = 0;
      // apakah ini kunci? intip tanda ':' sesudah kutip penutup
      const char* z = wlJsonString(q, e, nullptr, 0);
      if (!z) break;                                                         // string tak selesai -> berhenti
      const char* t = z; while (t < e && (*t == ' ' || *t == '\n' || *t == '\r' || *t == '\t')) t++;
      if (t < e && *t == ':') {
        if (depth > 0 && depth < WL_JDEPTH) {
          char kb[14]; wlJsonString(q, e, kb, sizeof(kb));
          strncpy(key[depth], kb, sizeof(key[depth]) - 1); key[depth][sizeof(key[depth]) - 1] = 0;
        }
        p = z; continue;
      }
      if (inItem && depth < WL_JDEPTH) {                                     // nilai string: ambil bila jalurnya cocok
        const char* k = key[depth];
        if (depth == itemDepth && !strcmp(k, "id")) { dst = cur.id; dcap = WL_ID_LEN; want = true; }
        else if (depth == itemDepth + 1 && !strcmp(cont[depth], "urls") && !strcmp(k, "raw")) { dst = cur.raw; dcap = WL_RAW_LEN; want = true; }
        else if (depth == itemDepth + 1 && !strcmp(cont[depth], "user") && !strcmp(k, "name")) { dst = cur.author; dcap = WL_AUTH_LEN; want = true; }
      }
      if (want) { dst[0] = 0; wlJsonString(q, e, dst, dcap); }
      p = z; continue;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
      const char* s = p;
      while (p < e && ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+' || *p == '.' || *p == 'e' || *p == 'E')) p++;
      if (depth == 1 && totalPages && !strcmp(key[1], "total_pages")) *totalPages = atoi(s);
      continue;
    }
    p++;                                                                      // spasi, koma, titik dua, true/false/null
  }
  return n;
}

// ---------------------------------------------------------------------
// skala "cover": RGB888 sumber -> satu baris RGB565 tujuan dw x dh (menutup penuh, tepi yg lebih dipotong, di tengah)
// ---------------------------------------------------------------------
static inline uint16_t wlRgb565(int r, int g, int b, bool bigEndian) {
  uint16_t v = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
  return bigEndian ? (uint16_t)((v >> 8) | (v << 8)) : v;                    // buffer sprite LGFX 16 bit = big-endian
}

static inline void wlCoverRow565(const uint8_t* rgb, int sw, int sh, int dw, int dh, int dy, uint16_t* out, bool bigEndian) {
  float sx = (float)dw / (float)sw, sy = (float)dh / (float)sh;
  float s = sx > sy ? sx : sy;                                               // skala "cover"
  float ox = ((float)sw * s - (float)dw) * 0.5f, oy = ((float)sh * s - (float)dh) * 0.5f;
  float fy0 = ((float)dy + oy) / s, fy1 = ((float)dy + 1.0f + oy) / s;
  int y0 = (int)fy0, y1 = (int)fy1;
  if (s >= 1.0f) { y0 = (int)(((float)dy + 0.5f + oy) / s); y1 = y0 + 1; }  // diperbesar: tetangga terdekat
  if (y0 < 0) y0 = 0;
  if (y0 > sh - 1) y0 = sh - 1;
  if (y1 <= y0) y1 = y0 + 1;
  if (y1 > sh) y1 = sh;
  for (int x = 0; x < dw; x++) {
    int x0, x1;
    if (s >= 1.0f) { x0 = (int)(((float)x + 0.5f + ox) / s); x1 = x0 + 1; }
    else { x0 = (int)(((float)x + ox) / s); x1 = (int)(((float)x + 1.0f + ox) / s); }
    if (x0 < 0) x0 = 0;
    if (x0 > sw - 1) x0 = sw - 1;
    if (x1 <= x0) x1 = x0 + 1;
    if (x1 > sw) x1 = sw;
    uint32_t r = 0, g = 0, b = 0, cnt = 0;
    for (int yy = y0; yy < y1; yy++) {
      const uint8_t* q = rgb + ((size_t)yy * (size_t)sw + (size_t)x0) * 3;
      for (int xx = x0; xx < x1; xx++, q += 3) { r += q[0]; g += q[1]; b += q[2]; cnt++; }
    }
    out[x] = wlRgb565((int)(r / cnt), (int)(g / cnt), (int)(b / cnt), bigEndian);
  }
}

// ---------------------------------------------------------------------
// dekode JPEG (progresif ATAU baseline) lewat stb_image -> RGB565 "cover" dw x dh.
// Hanya ada kalau stb_image.h sudah di-include SEBELUM header ini (STBI_VERSION terdefinisi); di firmware itu dilakukan
// musicbt_renphone.ino (dengan STBI_MALLOC -> PSRAM). Mengembalikan 0 = ok, 1 = bukan JPEG/rusak, 2 = terlalu besar
// (lebih dari maxPixels), 3 = gagal dekode / RAM kurang. dst harus berisi dw*dh nilai uint16_t.
// ---------------------------------------------------------------------
#ifdef STBI_VERSION
static inline int wlDecodeCover565(const uint8_t* jpg, int len, int dw, int dh, uint16_t* dst, bool bigEndian, long maxPixels) {
  int w = 0, h = 0, comp = 0;
  if (!jpg || len < 4 || !stbi_info_from_memory(jpg, len, &w, &h, &comp) || w < 8 || h < 8) return 1;
  if ((long)w * (long)h > maxPixels) return 2;
  uint8_t* rgb = (uint8_t*)stbi_load_from_memory(jpg, len, &w, &h, &comp, 3);
  if (!rgb) return 3;
  for (int y = 0; y < dh; y++) wlCoverRow565(rgb, w, h, dw, dh, y, dst + (size_t)y * (size_t)dw, bigEndian);
  stbi_image_free(rgb);
  return 0;
}
#endif

// ---------------------------------------------------------------------
// encoder JPEG baseline (4:4:4), RGB565 -> JPEG
// ---------------------------------------------------------------------
struct WlBits { uint8_t* o; size_t cap, n; uint32_t acc; int cnt; bool over; };

static inline void wlPutByte(WlBits* b, uint8_t v) { if (b->n < b->cap) b->o[b->n++] = v; else b->over = true; }
static inline void wlPutBits(WlBits* b, uint32_t code, int len) {
  b->acc = (b->acc << len) | (code & ((1u << len) - 1u)); b->cnt += len;
  while (b->cnt >= 8) {
    uint8_t v = (uint8_t)(b->acc >> (b->cnt - 8)); b->cnt -= 8;
    wlPutByte(b, v); if (v == 0xFF) wlPutByte(b, 0x00);                       // byte stuffing
  }
}

static const uint8_t WL_ZZ[64] = {
   0, 1, 8,16, 9, 2, 3,10, 17,24,32,25,18,11, 4, 5, 12,19,26,33,40,48,41,34, 27,20,13, 6, 7,14,21,28,
  35,42,49,56,57,50,43,36, 29,22,15,23,30,37,44,51, 58,59,52,45,38,31,39,46, 53,60,61,54,47,55,62,63 };
static const uint8_t WL_QL[64] = {
  16,11,10,16,24,40,51,61, 12,12,14,19,26,58,60,55, 14,13,16,24,40,57,69,56, 14,17,22,29,51,87,80,62,
  18,22,37,56,68,109,103,77, 24,35,55,64,81,104,113,92, 49,64,78,87,103,121,120,101, 72,92,95,98,112,100,103,99 };
static const uint8_t WL_QC[64] = {
  17,18,24,47,99,99,99,99, 18,21,26,66,99,99,99,99, 24,26,56,99,99,99,99,99, 47,66,99,99,99,99,99,99,
  99,99,99,99,99,99,99,99, 99,99,99,99,99,99,99,99, 99,99,99,99,99,99,99,99, 99,99,99,99,99,99,99,99 };
static const uint8_t WL_DC_L_BITS[16] = {0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0};
static const uint8_t WL_DC_C_BITS[16] = {0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0};
static const uint8_t WL_DC_VALS[12]   = {0,1,2,3,4,5,6,7,8,9,10,11};
static const uint8_t WL_AC_L_BITS[16] = {0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7d};
static const uint8_t WL_AC_L_VALS[162] = {
  0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,
  0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
  0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,
  0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
  0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,
  0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
  0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9,0xfa };
static const uint8_t WL_AC_C_BITS[16] = {0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,0x77};
static const uint8_t WL_AC_C_VALS[162] = {
  0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,
  0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,
  0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,
  0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,
  0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,
  0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,
  0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9,0xfa };

// tabel kode Huffman: kode kanonik dari BITS/VALS -> code[simbol], len[simbol]
static inline void wlBuildHuff(const uint8_t* bits, const uint8_t* vals, uint16_t* code, uint8_t* len) {
  uint32_t c = 0; int k = 0;
  for (int l = 1; l <= 16; l++) {
    for (int i = 0; i < bits[l - 1]; i++, k++) { code[vals[k]] = (uint16_t)c; len[vals[k]] = (uint8_t)l; c++; }
    c <<= 1;
  }
}

static inline void wlPutMarker(WlBits* b, uint8_t m, int len) { wlPutByte(b, 0xFF); wlPutByte(b, m); wlPutByte(b, (uint8_t)(len >> 8)); wlPutByte(b, (uint8_t)len); }
static inline void wlPutDht(WlBits* b, int tc_th, const uint8_t* bits, const uint8_t* vals, int nv) {
  wlPutMarker(b, 0xC4, 2 + 1 + 16 + nv); wlPutByte(b, (uint8_t)tc_th);
  for (int i = 0; i < 16; i++) wlPutByte(b, bits[i]);
  for (int i = 0; i < nv; i++) wlPutByte(b, vals[i]);
}

// satu blok 8x8: DCT, kuantisasi, kode Huffman. f = nilai sudah dikurangi 128.
static inline void wlBlock(WlBits* b, const float* f, const int* qt, int* prevDC,
                           const uint16_t* dcC, const uint8_t* dcL, const uint16_t* acC, const uint8_t* acL, const float cs[8][8]) {
  float t[64], d[64]; int q[64];
  for (int y = 0; y < 8; y++) for (int u = 0; u < 8; u++) { float s = 0; for (int x = 0; x < 8; x++) s += f[y * 8 + x] * cs[u][x]; t[y * 8 + u] = s; }
  for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++) { float s = 0; for (int y = 0; y < 8; y++) s += t[y * 8 + u] * cs[v][y]; d[v * 8 + u] = s; }
  for (int i = 0; i < 64; i++) {
    float cu = (i % 8) == 0 ? 0.70710678f : 1.0f, cv = (i / 8) == 0 ? 0.70710678f : 1.0f;
    float val = d[i] * 0.25f * cu * cv / (float)qt[i];
    q[i] = (int)(val < 0 ? val - 0.5f : val + 0.5f);
  }
  int diff = q[0] - *prevDC; *prevDC = q[0];
  int ad = diff < 0 ? -diff : diff, sz = 0; while (ad) { sz++; ad >>= 1; }
  wlPutBits(b, dcC[sz], dcL[sz]);
  if (sz) wlPutBits(b, (uint32_t)(diff < 0 ? diff + (1 << sz) - 1 : diff), sz);
  int run = 0;
  for (int i = 1; i < 64; i++) {
    int v = q[WL_ZZ[i]];
    if (v == 0) { run++; continue; }
    while (run > 15) { wlPutBits(b, acC[0xF0], acL[0xF0]); run -= 16; }
    int av = v < 0 ? -v : v, s2 = 0; while (av) { s2++; av >>= 1; }
    wlPutBits(b, acC[(run << 4) | s2], acL[(run << 4) | s2]);
    wlPutBits(b, (uint32_t)(v < 0 ? v + (1 << s2) - 1 : v), s2);
    run = 0;
  }
  if (run) wlPutBits(b, acC[0x00], acL[0x00]);                                // EOB
}

// px = w*h RGB565 (bigEndian=true utk buffer sprite LGFX). Kualitas 1..100. Mengembalikan ukuran JPEG, 0 bila cap kurang / argumen salah.
static inline size_t wlJpegEncode565(const uint16_t* px, bool bigEndian, int w, int h, int quality, uint8_t* out, size_t cap) {
  if (!px || !out || w < 1 || h < 1 || w > 4096 || h > 4096) return 0;
  if (quality < 1) quality = 1;
  if (quality > 95) quality = 95;                                             // di atas ini selisih DC bisa butuh kategori 12 (tak ada di tabel)
  int sc = quality < 50 ? 5000 / quality : 200 - quality * 2;
  int ql[64], qc[64];                                                         // tabel kuantisasi urutan zigzag di berkas, urutan baris di sini
  for (int i = 0; i < 64; i++) {
    int a = (WL_QL[i] * sc + 50) / 100, c = (WL_QC[i] * sc + 50) / 100;
    ql[i] = a < 1 ? 1 : a > 255 ? 255 : a; qc[i] = c < 1 ? 1 : c > 255 ? 255 : c;
  }
  uint16_t dlC[256], dcC[256], alC[256], acC2[256]; uint8_t dlL[256], dcL2[256], alL[256], acL2[256];
  memset(dlC, 0, sizeof(dlC)); memset(dcC, 0, sizeof(dcC)); memset(alC, 0, sizeof(alC)); memset(acC2, 0, sizeof(acC2));
  memset(dlL, 0, sizeof(dlL)); memset(dcL2, 0, sizeof(dcL2)); memset(alL, 0, sizeof(alL)); memset(acL2, 0, sizeof(acL2));
  wlBuildHuff(WL_DC_L_BITS, WL_DC_VALS, dlC, dlL); wlBuildHuff(WL_DC_C_BITS, WL_DC_VALS, dcC, dcL2);
  wlBuildHuff(WL_AC_L_BITS, WL_AC_L_VALS, alC, alL); wlBuildHuff(WL_AC_C_BITS, WL_AC_C_VALS, acC2, acL2);
  float cs[8][8];
  for (int u = 0; u < 8; u++) for (int x = 0; x < 8; x++) cs[u][x] = cosf((float)(2 * x + 1) * (float)u * 3.14159265f / 16.0f);

  WlBits b; b.o = out; b.cap = cap; b.n = 0; b.acc = 0; b.cnt = 0; b.over = false;
  wlPutByte(&b, 0xFF); wlPutByte(&b, 0xD8);                                   // SOI
  wlPutMarker(&b, 0xE0, 16);                                                  // JFIF
  { static const uint8_t jf[14] = {'J','F','I','F',0,1,1,0,0,1,0,1,0,0}; for (int i = 0; i < 14; i++) wlPutByte(&b, jf[i]); }
  for (int t = 0; t < 2; t++) {                                               // DQT (urutan zigzag)
    wlPutMarker(&b, 0xDB, 67); wlPutByte(&b, (uint8_t)t);
    for (int i = 0; i < 64; i++) wlPutByte(&b, (uint8_t)(t == 0 ? ql[WL_ZZ[i]] : qc[WL_ZZ[i]]));
  }
  wlPutMarker(&b, 0xC0, 17); wlPutByte(&b, 8);                                // SOF0, 8 bit
  wlPutByte(&b, (uint8_t)(h >> 8)); wlPutByte(&b, (uint8_t)h); wlPutByte(&b, (uint8_t)(w >> 8)); wlPutByte(&b, (uint8_t)w);
  wlPutByte(&b, 3);
  for (int i = 0; i < 3; i++) { wlPutByte(&b, (uint8_t)(i + 1)); wlPutByte(&b, 0x11); wlPutByte(&b, (uint8_t)(i ? 1 : 0)); }
  wlPutDht(&b, 0x00, WL_DC_L_BITS, WL_DC_VALS, 12);
  wlPutDht(&b, 0x10, WL_AC_L_BITS, WL_AC_L_VALS, 162);
  wlPutDht(&b, 0x01, WL_DC_C_BITS, WL_DC_VALS, 12);
  wlPutDht(&b, 0x11, WL_AC_C_BITS, WL_AC_C_VALS, 162);
  wlPutMarker(&b, 0xDA, 12); wlPutByte(&b, 3);                                // SOS
  for (int i = 0; i < 3; i++) { wlPutByte(&b, (uint8_t)(i + 1)); wlPutByte(&b, (uint8_t)(i ? 0x11 : 0x00)); }
  wlPutByte(&b, 0); wlPutByte(&b, 63); wlPutByte(&b, 0);

  int dc[3] = {0, 0, 0};
  for (int by = 0; by < h; by += 8) {
    for (int bx = 0; bx < w; bx += 8) {
      float Y[64], Cb[64], Cr[64];
      for (int y = 0; y < 8; y++) {
        int yy = by + y; if (yy >= h) yy = h - 1;                             // tepi: ulangi piksel terakhir
        for (int x = 0; x < 8; x++) {
          int xx = bx + x; if (xx >= w) xx = w - 1;
          uint16_t v = px[(size_t)yy * (size_t)w + (size_t)xx];
          if (bigEndian) v = (uint16_t)((v >> 8) | (v << 8));
          int r = (v >> 11) & 31, g = (v >> 5) & 63, bl = v & 31;
          r = (r << 3) | (r >> 2); g = (g << 2) | (g >> 4); bl = (bl << 3) | (bl >> 2);
          Y[y * 8 + x]  = 0.299f * r + 0.587f * g + 0.114f * bl - 128.0f;
          Cb[y * 8 + x] = -0.168736f * r - 0.331264f * g + 0.5f * bl;
          Cr[y * 8 + x] = 0.5f * r - 0.418688f * g - 0.081312f * bl;
        }
      }
      wlBlock(&b, Y,  ql, &dc[0], dlC, dlL, alC, alL, cs);
      wlBlock(&b, Cb, qc, &dc[1], dcC, dcL2, acC2, acL2, cs);
      wlBlock(&b, Cr, qc, &dc[2], dcC, dcL2, acC2, acL2, cs);
      if (b.over) return 0;
    }
  }
  if (b.cnt > 0) wlPutBits(&b, 0x7F, 8 - b.cnt);                              // isi sisa bit dgn 1
  wlPutByte(&b, 0xFF); wlPutByte(&b, 0xD9);                                   // EOI
  return b.over ? 0 : b.n;
}

#endif
