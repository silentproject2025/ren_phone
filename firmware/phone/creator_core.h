// creator_core.h -- logika murni daftar kreator (tanpa Arduino; diuji di PC: tests/creator/)   // CREATOR_NET_V1
// Server (supabase/creator.sql, fungsi get_creators) membalas array JSON username: ["nama1","nama2"].
// Balasan dianggap TIDAK tepercaya: tiap nama divalidasi dgn aturan username yg sama dgn server.
#pragma once
#include <stdint.h>
#include <string.h>

#define CRN_MAX       8
#define CRN_NAME_LEN  17            // 16 karakter + NUL

namespace creator {

inline char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

// aturan username: ^[A-Za-z0-9_.-]{3,16}$
inline bool nameOk(const char* n) {
  if (!n) return false;
  size_t l = strlen(n);
  if (l < 3 || l > 16) return false;
  for (size_t i = 0; i < l; i++) {
    char c = n[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
    if (!ok) return false;
  }
  return true;
}

// sama tanpa membedakan huruf besar/kecil (server juga unik case-insensitive)
inline bool eqCi(const char* a, const char* b) {
  if (!a || !b) return false;
  while (*a && *b) { if (lower(*a) != lower(*b)) return false; a++; b++; }
  return *a == 0 && *b == 0;
}

// baca array JSON string sederhana. Mengembalikan jumlah nama sah (<= max), atau -1 bila bentuknya bukan array string.
// Nama tak sah / ganda dilewati; lebih dari `max` nama dipotong.
inline int parseJson(const char* js, char out[][CRN_NAME_LEN], int max) {
  if (!js || max <= 0) return -1;
  const char* p = js;
  while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++;
  if (*p != '[') return -1;
  p++;
  int n = 0;
  for (;;) {
    while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t' || *p == ',') p++;
    if (*p == ']') return n;
    if (*p != '"') return -1;
    p++;
    char buf[CRN_NAME_LEN + 1]; size_t bl = 0; bool tooLong = false;
    while (*p && *p != '"') {
      if (*p == '\\') { tooLong = true; p++; if (*p) p++; continue; }     // escape tak dipakai username: tandai tak sah
      if (bl < CRN_NAME_LEN) buf[bl++] = *p; else tooLong = true;
      p++;
    }
    if (*p != '"') return -1;
    p++;
    buf[bl < CRN_NAME_LEN ? bl : CRN_NAME_LEN - 1] = 0;
    if (!tooLong && nameOk(buf)) {
      bool dup = false;
      for (int i = 0; i < n; i++) if (eqCi(out[i], buf)) { dup = true; break; }
      if (!dup && n < max) { strncpy(out[n], buf, CRN_NAME_LEN - 1); out[n][CRN_NAME_LEN - 1] = 0; n++; }
    }
  }
}

// daftar nama <-> teks "a,b,c" utk NVS
inline void join(char out[][CRN_NAME_LEN], int n, char* dst, size_t cap) {
  size_t o = 0; if (cap) dst[0] = 0;
  for (int i = 0; i < n; i++) {
    size_t l = strlen(out[i]);
    if (o + l + 2 > cap) break;
    if (i) dst[o++] = ',';
    memcpy(dst + o, out[i], l); o += l; dst[o] = 0;
  }
}
inline int split(const char* s, char out[][CRN_NAME_LEN], int max) {
  int n = 0; const char* p = s;
  while (p && *p && n < max) {
    const char* e = strchr(p, ','); size_t l = e ? (size_t)(e - p) : strlen(p);
    if (l >= 3 && l <= 16) {
      char t[CRN_NAME_LEN]; memcpy(t, p, l); t[l] = 0;
      if (nameOk(t)) { strncpy(out[n], t, CRN_NAME_LEN - 1); out[n][CRN_NAME_LEN - 1] = 0; n++; }
    }
    if (!e) break;
    p = e + 1;
  }
  return n;
}

}  // namespace creator
