#pragma once
// =====================================================================
//  lrc_core.h -- LYRICS_V1: logika lirik murni (tanpa Arduino/FreeRTOS, bisa dites di PC)
//  - parser LRC ([mm:ss.xx]teks, banyak stempel waktu, [offset:], tag metadata dilewati)
//  - teks biasa tanpa waktu -> waktu diperkirakan merata sepanjang lagu
//  - ambil string dari balasan JSON LRCLIB (https://lrclib.net, gratis, tanpa API key)
//  - lipat UTF-8 -> ASCII (font bawaan layar hanya ASCII)
//  - URL-encode, bungkus baris, cari baris aktif (biner)
// =====================================================================
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>

#define LRC_MAX_LINES 600
#define LRC_TEXT_MAX  (32 * 1024)

struct LrcLine { uint32_t ms; uint32_t off; };   // off = posisi teks di buffer teks

// ---- UTF-8 -> ASCII ---------------------------------------------------
static inline char lrcFoldLatin(uint32_t cp) {
  if (cp >= 0xC0 && cp <= 0xC5) return 'A';
  if (cp == 0xC7) return 'C';
  if (cp >= 0xC8 && cp <= 0xCB) return 'E';
  if (cp >= 0xCC && cp <= 0xCF) return 'I';
  if (cp == 0xD1) return 'N';
  if ((cp >= 0xD2 && cp <= 0xD6) || cp == 0xD8) return 'O';
  if (cp >= 0xD9 && cp <= 0xDC) return 'U';
  if (cp == 0xDD) return 'Y';
  if (cp >= 0xE0 && cp <= 0xE5) return 'a';
  if (cp == 0xE7) return 'c';
  if (cp >= 0xE8 && cp <= 0xEB) return 'e';
  if (cp >= 0xEC && cp <= 0xEF) return 'i';
  if (cp == 0xF1) return 'n';
  if ((cp >= 0xF2 && cp <= 0xF6) || cp == 0xF8) return 'o';
  if (cp >= 0xF9 && cp <= 0xFC) return 'u';
  if (cp == 0xFD || cp == 0xFF) return 'y';
  if (cp == 0xDF) return 's';
  return 0;
}
// tulis hasil lipatan ke dst (maks cap-1), return panjang. Karakter tak dikenal dibuang.
static inline size_t lrcFoldAscii(const char* src, size_t n, char* dst, size_t cap) {
  size_t o = 0;
  if (cap == 0) return 0;
  for (size_t i = 0; i < n && o + 4 < cap; ) {
    uint8_t c = (uint8_t)src[i];
    if (c < 0x80) { if (c == '\t') c = ' '; if (c >= 32 || c == '\n') dst[o++] = (char)c; i++; continue; }
    uint32_t cp = 0; int len = 1;
    if ((c & 0xE0) == 0xC0)      { cp = c & 0x1F; len = 2; }
    else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; len = 3; }
    else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; len = 4; }
    else { i++; continue; }
    if (i + (size_t)len > n) break;
    for (int k = 1; k < len; k++) cp = (cp << 6) | ((uint8_t)src[i + k] & 0x3F);
    i += (size_t)len;
    char f = lrcFoldLatin(cp);
    if (f) { dst[o++] = f; continue; }
    if (cp == 0x2018 || cp == 0x2019 || cp == 0x2032) { dst[o++] = '\''; continue; }
    if (cp == 0x201C || cp == 0x201D) { dst[o++] = '"'; continue; }
    if (cp == 0x2013 || cp == 0x2014) { dst[o++] = '-'; continue; }
    if (cp == 0x2026) { dst[o++] = '.'; dst[o++] = '.'; dst[o++] = '.'; continue; }
    if (cp == 0xA0 || cp == 0x3000) { dst[o++] = ' '; continue; }
    // lainnya (CJK, emoji, dll): dibuang
  }
  dst[o] = 0;
  return o;
}

// ---- JSON: ambil string berkunci (kemunculan pertama yang bukan null) -----
static inline int lrcHex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}
static inline size_t lrcPutUtf8(char* d, size_t o, size_t cap, uint32_t cp) {
  if (cp < 0x80) { if (o + 1 < cap) d[o++] = (char)cp; }
  else if (cp < 0x800) { if (o + 2 < cap) { d[o++] = (char)(0xC0 | (cp >> 6)); d[o++] = (char)(0x80 | (cp & 0x3F)); } }
  else if (cp < 0x10000) { if (o + 3 < cap) { d[o++] = (char)(0xE0 | (cp >> 12)); d[o++] = (char)(0x80 | ((cp >> 6) & 0x3F)); d[o++] = (char)(0x80 | (cp & 0x3F)); } }
  else { if (o + 4 < cap) { d[o++] = (char)(0xF0 | (cp >> 18)); d[o++] = (char)(0x80 | ((cp >> 12) & 0x3F)); d[o++] = (char)(0x80 | ((cp >> 6) & 0x3F)); d[o++] = (char)(0x80 | (cp & 0x3F)); } }
  return o;
}
// cari "key": lalu nilainya. Return panjang (>=0) bila string tidak kosong ketemu, -1 kalau tidak ada / null / kosong.
static inline int lrcJsonStr(const char* json, size_t jn, const char* key, char* out, size_t cap) {
  if (!json || !key || !out || cap < 2) return -1;
  char pat[40]; size_t kl = strlen(key);
  if (kl + 4 >= sizeof(pat)) return -1;
  pat[0] = '"'; memcpy(pat + 1, key, kl); pat[kl + 1] = '"'; pat[kl + 2] = 0;
  size_t pl = kl + 2;
  size_t i = 0;
  while (i + pl < jn) {
    const char* p = (const char*)memchr(json + i, '"', jn - i);
    if (!p) return -1;
    size_t pos = (size_t)(p - json);
    if (pos + pl > jn) return -1;
    if (memcmp(json + pos, pat, pl) != 0) { i = pos + 1; continue; }
    size_t q = pos + pl;
    while (q < jn && (json[q] == ' ' || json[q] == '\n' || json[q] == '\r' || json[q] == '\t')) q++;
    if (q >= jn || json[q] != ':') { i = pos + 1; continue; }
    q++;
    while (q < jn && (json[q] == ' ' || json[q] == '\n' || json[q] == '\r' || json[q] == '\t')) q++;
    if (q >= jn || json[q] != '"') { i = q; continue; }   // null / angka -> coba kemunculan berikutnya
    q++;
    size_t o = 0;
    while (q < jn && json[q] != '"') {
      char c = json[q];
      if (c == '\\' && q + 1 < jn) {
        char e = json[q + 1]; q += 2;
        if (e == 'n') { if (o + 1 < cap) out[o++] = '\n'; }
        else if (e == 'r') { }
        else if (e == 't') { if (o + 1 < cap) out[o++] = ' '; }
        else if (e == 'u' && q + 4 <= jn) {
          int h0 = lrcHex(json[q]), h1 = lrcHex(json[q + 1]), h2 = lrcHex(json[q + 2]), h3 = lrcHex(json[q + 3]);
          if (h0 < 0 || h1 < 0 || h2 < 0 || h3 < 0) continue;
          uint32_t cp = (uint32_t)((h0 << 12) | (h1 << 8) | (h2 << 4) | h3); q += 4;
          if (cp >= 0xD800 && cp < 0xDC00 && q + 6 <= jn && json[q] == '\\' && json[q + 1] == 'u') {
            int a0 = lrcHex(json[q + 2]), a1 = lrcHex(json[q + 3]), a2 = lrcHex(json[q + 4]), a3 = lrcHex(json[q + 5]);
            if (a0 >= 0 && a1 >= 0 && a2 >= 0 && a3 >= 0) {
              uint32_t lo = (uint32_t)((a0 << 12) | (a1 << 8) | (a2 << 4) | a3);
              if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); q += 6; }
            }
          }
          o = lrcPutUtf8(out, o, cap, cp);
        }
        else { if (o + 1 < cap) out[o++] = e; }   // \" \\ \/
      } else { if (o + 1 < cap) out[o++] = c; q++; }
    }
    out[o] = 0;
    if (o > 0) {   // abaikan string yang hanya spasi/baris kosong
      bool any = false;
      for (size_t k = 0; k < o; k++) if (out[k] != ' ' && out[k] != '\n') { any = true; break; }
      if (any) return (int)o;
    }
    i = q;
  }
  return -1;
}
static inline bool lrcJsonTrue(const char* json, size_t jn, const char* key) {
  char pat[40]; size_t kl = strlen(key);
  if (kl + 4 >= sizeof(pat)) return false;
  pat[0] = '"'; memcpy(pat + 1, key, kl); pat[kl + 1] = '"'; pat[kl + 2] = ':'; pat[kl + 3] = 0;
  size_t pl = kl + 3;
  for (size_t i = 0; i + pl + 4 <= jn; i++) {
    if (memcmp(json + i, pat, pl) == 0) {
      size_t q = i + pl; while (q < jn && json[q] == ' ') q++;
      return q + 4 <= jn && memcmp(json + q, "true", 4) == 0;
    }
  }
  return false;
}

// ---- URL encode ------------------------------------------------------------
static inline size_t lrcUrlEnc(const char* s, char* out, size_t cap) {
  static const char* hx = "0123456789ABCDEF";
  size_t o = 0;
  for (; *s && o + 4 < cap; s++) {
    uint8_t c = (uint8_t)*s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out[o++] = (char)c;
    else if (c == ' ') { out[o++] = '%'; out[o++] = '2'; out[o++] = '0'; }
    else { out[o++] = '%'; out[o++] = hx[c >> 4]; out[o++] = hx[c & 15]; }
  }
  out[o] = 0;
  return o;
}

// ---- parser LRC ----------------------------------------------------------------
static int lrcCmpLine(const void* a, const void* b) {
  const LrcLine* x = (const LrcLine*)a; const LrcLine* y = (const LrcLine*)b;
  if (x->ms != y->ms) return x->ms < y->ms ? -1 : 1;
  return x->off < y->off ? -1 : (x->off > y->off ? 1 : 0);
}
// src: teks LRC atau teks biasa. durMs dipakai utk memperkirakan waktu bila teks biasa (0 = 3 dtk/baris).
// Hasil: lines[0..n) terurut menurut waktu; text berisi baris-baris bersambung NUL. *synced=true bila ada stempel waktu.
static inline int lrcParse(const char* src, size_t sn, uint32_t durMs, char* text, size_t tcap, LrcLine* lines, int maxLines, bool* synced) {
  int n = 0; size_t to = 0;
  bool anyTs = false;
  long offsetMs = 0;
  size_t p = 0;
  // pass 1: cari ada stempel waktu / offset
  while (p < sn) {
    size_t e = p; while (e < sn && src[e] != '\n') e++;
    size_t a = p, b = e;
    while (a < b && (src[a] == ' ' || src[a] == '\r' || (uint8_t)src[a] == 0xEF || (uint8_t)src[a] == 0xBB || (uint8_t)src[a] == 0xBF)) a++;
    if (a < b && src[a] == '[' && a + 3 < b && src[a + 1] >= '0' && src[a + 1] <= '9') {
      size_t c = a + 1; int dg = 0; while (c < b && src[c] >= '0' && src[c] <= '9') { c++; dg++; }
      if (c < b && src[c] == ':' && dg >= 1 && dg <= 3) anyTs = true;
    }
    p = e + 1;
  }
  *synced = anyTs;
  p = 0;
  while (p < sn && n < maxLines) {
    size_t e = p; while (e < sn && src[e] != '\n') e++;
    size_t a = p, b = e;
    while (b > a && (src[b - 1] == '\r' || src[b - 1] == ' ')) b--;
    while (a < b && (src[a] == ' ' || (uint8_t)src[a] == 0xEF || (uint8_t)src[a] == 0xBB || (uint8_t)src[a] == 0xBF)) a++;
    p = e + 1;
    if (a >= b && !anyTs) continue;                       // teks biasa: lewati baris kosong
    uint32_t ts[8]; int nts = 0; bool isTag = false;
    size_t q = a;
    while (q < b && src[q] == '[') {
      size_t c = q + 1;
      if (c < b && src[c] >= '0' && src[c] <= '9') {
        uint32_t mm = 0; int dg = 0;
        while (c < b && src[c] >= '0' && src[c] <= '9') { mm = mm * 10 + (uint32_t)(src[c] - '0'); c++; dg++; }
        if (c < b && src[c] == ':' && dg >= 1 && dg <= 3) {
          c++; uint32_t ss = 0; int sd = 0;
          while (c < b && src[c] >= '0' && src[c] <= '9' && sd < 2) { ss = ss * 10 + (uint32_t)(src[c] - '0'); c++; sd++; }
          uint32_t frac = 0;
          if (c < b && (src[c] == '.' || src[c] == ':')) {
            c++; int fd = 0; uint32_t fv = 0;
            while (c < b && src[c] >= '0' && src[c] <= '9') { if (fd < 3) { fv = fv * 10 + (uint32_t)(src[c] - '0'); fd++; } c++; }
            while (fd < 3) { fv *= 10; fd++; }
            frac = fv;
          }
          while (c < b && src[c] != ']') c++;
          if (c < b && nts < 8) { ts[nts++] = mm * 60000u + ss * 1000u + frac; q = c + 1; continue; }
        }
        break;
      }
      // tag metadata [ar:..] [ti:..] [offset:..]
      size_t d = c; while (d < b && src[d] != ']') d++;
      if (d < b && !nts) {
        if (d - q > 8 && strncmp(src + q, "[offset:", 8) == 0) offsetMs = strtol(src + q + 8, nullptr, 10);
        isTag = true; break;                              // seluruh baris adalah tag
      }
      break;
    }
    if (isTag) continue;
    if (anyTs && nts == 0) continue;                      // LRC: baris tanpa waktu (metadata/sisa) dilewati
    size_t tl = b - q;
    if (tl > 400) tl = 400;
    if (to + tl + 2 >= tcap) break;
    char* dst = text + to;
    size_t fl = lrcFoldAscii(src + q, tl, dst, tcap - to - 1);
    while (fl > 0 && dst[fl - 1] == ' ') fl--;
    dst[fl] = 0;
    // buang tag pewarna kata <00:12.34> bila ada (LRC enhanced)
    for (size_t i = 0; i + 8 < fl; i++) {
      if (dst[i] == '<' && dst[i + 3] == ':') {
        size_t j = i; while (j < fl && dst[j] != '>') j++;
        if (j < fl) { memmove(dst + i, dst + j + 1, fl - j); fl -= (j + 1 - i); dst[fl] = 0; i--; }
      }
    }
    size_t off = to; to += fl + 1;
    if (anyTs) {
      for (int k = 0; k < nts && n < maxLines; k++) {
        long t = (long)ts[k] + offsetMs; if (t < 0) t = 0;
        lines[n].ms = (uint32_t)t; lines[n].off = (uint32_t)off; n++;
      }
    } else { lines[n].ms = 0; lines[n].off = (uint32_t)off; n++; }
  }
  if (anyTs) {
    if (n > 1) qsort(lines, (size_t)n, sizeof(LrcLine), lrcCmpLine);
  } else if (n > 0) {   // teks biasa: sebar merata (sisakan 8% awal & 6% akhir)
    uint32_t span = durMs ? durMs : (uint32_t)n * 3000u;
    uint32_t t0 = span / 12, t1 = span - span / 16;
    for (int i = 0; i < n; i++) lines[i].ms = t0 + (uint32_t)(((uint64_t)(t1 - t0) * (uint64_t)i) / (uint64_t)(n > 1 ? n : 1));
  }
  return n;
}

// baris aktif: indeks terakhir dengan ms <= t (-1 bila belum ada). Pakai penunjuk lead agar baris terasa pas.
static inline int lrcFindLine(const LrcLine* lines, int n, uint32_t t) {
  int lo = 0, hi = n - 1, r = -1;
  while (lo <= hi) { int m = (lo + hi) / 2; if (lines[m].ms <= t) { r = m; lo = m + 1; } else hi = m - 1; }
  return r;
}

// ---- bungkus baris (font monospace): maks maxSub sub-baris; kembalikan jumlah, awal/akhir tiap sub-baris di st[]/ln[] ----
static inline int lrcWrap(const char* s, int cpl, int maxSub, int* st, int* ln) {
  int len = (int)strlen(s), n = 0, i = 0;
  if (cpl < 4) cpl = 4;
  if (len == 0) { st[0] = 0; ln[0] = 0; return 1; }
  while (i < len && n < maxSub) {
    while (i < len && s[i] == ' ') i++;
    if (i >= len) break;
    int rem = len - i;
    if (rem <= cpl) { st[n] = i; ln[n] = rem; n++; i = len; break; }
    int cut = i + cpl;
    int k = cut; while (k > i && s[k] != ' ') k--;
    if (k <= i) k = cut;                                   // kata terlalu panjang: potong paksa
    int e = k; while (e > i && s[e - 1] == ' ') e--;
    st[n] = i; ln[n] = e - i; n++;
    i = k;
  }
  if (n == 0) { st[0] = 0; ln[0] = 0; n = 1; }
  return n;
}

// ---- pembersihan judul/artis utk pencarian ------------------------------------
// buang kelompok (...) dan [...] serta spasi ganda; "Artis - Judul" -> pisah bila artis kosong
static inline void lrcCleanTitle(const char* in, char* out, size_t cap) {
  size_t o = 0; int depth = 0;
  for (size_t i = 0; in[i] && o + 1 < cap; i++) {
    char c = in[i];
    if (c == '(' || c == '[') { depth++; continue; }
    if (c == ')' || c == ']') { if (depth > 0) depth--; continue; }
    if (depth > 0) continue;
    if (c == '_') c = ' ';
    if (c == ' ' && (o == 0 || out[o - 1] == ' ')) continue;
    out[o++] = c;
  }
  while (o > 0 && out[o - 1] == ' ') o--;
  out[o] = 0;
}
// pecah "Artis - Judul" (pemisah " - "); return true bila terpecah
static inline bool lrcSplitArtistTitle(const char* in, char* artist, size_t ac, char* title, size_t tc) {
  const char* p = strstr(in, " - ");
  if (!p) return false;
  size_t al = (size_t)(p - in); if (al >= ac) al = ac - 1;
  memcpy(artist, in, al); artist[al] = 0;
  strncpy(title, p + 3, tc - 1); title[tc - 1] = 0;
  return artist[0] && title[0];
}
// hash FNV-1a 32-bit huruf kecil (kunci cache)
static inline uint32_t lrcKey(const char* a, const char* b) {
  uint32_t h = 2166136261u;
  for (const char* p = a; *p; p++) { char c = *p; if (c >= 'A' && c <= 'Z') c += 32; h = (h ^ (uint8_t)c) * 16777619u; }
  h = (h ^ '|') * 16777619u;
  for (const char* p = b; *p; p++) { char c = *p; if (c >= 'A' && c <= 'Z') c += 32; h = (h ^ (uint8_t)c) * 16777619u; }
  return h;
}

// ---- balasan /api/search (array objek): pilih hasil yang durasinya cocok --------
// angka berkunci (mis. "duration":233.5). Return -1 bila tidak ada / bukan angka.
static inline double lrcJsonNum(const char* json, size_t jn, const char* key) {
  char pat[40]; size_t kl = strlen(key);
  if (kl + 4 >= sizeof(pat)) return -1;
  pat[0] = '"'; memcpy(pat + 1, key, kl); pat[kl + 1] = '"'; pat[kl + 2] = ':'; pat[kl + 3] = 0;
  size_t pl = kl + 3;
  for (size_t i = 0; i + pl + 1 < jn; i++) {
    if (memcmp(json + i, pat, pl) == 0) {
      size_t q = i + pl; while (q < jn && json[q] == ' ') q++;
      if (q >= jn || !((json[q] >= '0' && json[q] <= '9') || json[q] == '-')) return -1;
      char tmp[24]; size_t t = 0;
      while (q < jn && t < 23 && ((json[q] >= '0' && json[q] <= '9') || json[q] == '.' || json[q] == '-')) tmp[t++] = json[q++];
      tmp[t] = 0; return atof(tmp);
    }
  }
  return -1;
}
// json = array hasil pencarian. durSec>0 -> hanya objek dengan |duration-durSec| <= tolSec. Utamakan syncedLyrics.
// *isSynced diisi true bila hasilnya LRC bertanda waktu. Return panjang teks, -1 kalau tidak ada.
static inline int lrcPickSearch(const char* json, size_t jn, int durSec, int tolSec, char* out, size_t cap, bool* isSynced) {
  for (int pass = 0; pass < 2; pass++) {
    size_t i = 0;
    while (i < jn) {
      const char* p = (const char*)memchr(json + i, '{', jn - i);
      if (!p) break;
      size_t s = (size_t)(p - json), e = s + 1;
      int depth = 1; bool instr = false;
      while (e < jn && depth > 0) {            // akhir objek (aman terhadap kurung di dalam string)
        char c = json[e];
        if (c == '"') { e++; while (e < jn && json[e] != '"') { if (json[e] == '\\') e++; e++; } }
        else if (c == '{') depth++;
        else if (c == '}') depth--;
        e++;
      }
      if (depth > 0) e = jn;                    // terpotong: tetap dicoba
      const char* o = json + s; size_t on = e - s;
      i = e;
      if (durSec > 0) {
        double d = lrcJsonNum(o, on, "duration");
        if (d < 0 || d < (double)(durSec - tolSec) || d > (double)(durSec + tolSec)) continue;
      }
      (void)instr;
      int r = lrcJsonStr(o, on, pass == 0 ? "syncedLyrics" : "plainLyrics", out, cap);
      if (r > 0) { *isSynced = (pass == 0); return r; }
    }
  }
  return -1;
}
