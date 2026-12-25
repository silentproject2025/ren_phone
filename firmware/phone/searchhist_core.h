// SEARCH_HIST_V1: logika murni riwayat pencarian (diuji di tests/searchhist).
#pragma once
#include <string.h>

enum { SH_BRW = 0, SH_MAP, SH_WXA, SH_JAM, SH_GUT, SH_WIKI, SH_APPS };
enum { SH_MAX = 5, SH_LEN = 128 };

struct ShList { int n; char it[SH_MAX][SH_LEN]; };

static inline char shLow(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static inline bool shSame(const char* a, const char* b) {
  while (*a && *b && shLow(*a) == shLow(*b)) { a++; b++; }
  return !*a && !*b;
}

static inline bool shHas(const char* s, const char* f) {
  if (!*f) return true;
  for (; *s; s++) {
    const char *a = s, *b = f;
    while (*a && *b && shLow(*a) == shLow(*b)) { a++; b++; }
    if (!*b) return true;
  }
  return false;
}

static inline void shRemove(ShList& l, int i) {
  if (i < 0 || i >= l.n) return;
  for (; i < l.n - 1; i++) memcpy(l.it[i], l.it[i + 1], SH_LEN);
  l.n--;
}

// Simpan di urutan teratas. Spasi pinggir dibuang; kosong / terlalu panjang diabaikan.
static inline bool shAdd(ShList& l, const char* q) {
  if (!q) return false;
  while (*q == ' ') q++;
  size_t len = strlen(q);
  while (len && (q[len - 1] == ' ' || q[len - 1] == '\n' || q[len - 1] == '\r')) len--;
  if (!len || len >= SH_LEN || memchr(q, '\n', len)) return false;
  char t[SH_LEN];
  memcpy(t, q, len); t[len] = 0;
  for (int i = l.n - 1; i >= 0; i--) if (shSame(l.it[i], t)) shRemove(l, i);
  if (l.n == SH_MAX) l.n--;
  for (int i = l.n; i > 0; i--) memcpy(l.it[i], l.it[i - 1], SH_LEN);
  memcpy(l.it[0], t, len + 1);
  l.n++;
  return true;
}

// Indeks item yang cocok dgn ketikan. Ketikan yang persis sama dgn salah satu item
// (mis. kotak masih berisi pencarian terakhir) menampilkan semuanya.
static inline int shMatch(const ShList& l, const char* f, int* idx) {
  for (int i = 0; i < l.n; i++) if (shSame(l.it[i], f)) { f = ""; break; }
  int m = 0;
  for (int i = 0; i < l.n; i++) if (shHas(l.it[i], f)) idx[m++] = i;
  return m;
}

// out minimal SH_MAX * SH_LEN byte
static inline void shPack(const ShList& l, char* out) {
  size_t p = 0;
  for (int i = 0; i < l.n; i++) {
    size_t n = strlen(l.it[i]);
    if (i) out[p++] = '\n';
    memcpy(out + p, l.it[i], n); p += n;
  }
  out[p] = 0;
}

static inline void shUnpack(ShList& l, const char* s) {
  l.n = 0;
  while (*s && l.n < SH_MAX) {
    const char* e = strchr(s, '\n');
    size_t n = e ? (size_t)(e - s) : strlen(s);
    if (n && n < SH_LEN) { memcpy(l.it[l.n], s, n); l.it[l.n][n] = 0; l.n++; }
    if (!e) break;
    s = e + 1;
  }
}
