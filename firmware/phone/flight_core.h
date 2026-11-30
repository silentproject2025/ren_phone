// =====================================================================
// flight_core.h -- logika murni app PESAWAT (flight tracker)   // FLIGHT_APP_V1
// =====================================================================
// Tanpa Arduino / String / FreeRTOS -> bisa dites di PC (tests/flight/run.sh).
// Sumber data: JSON gaya readsb, dipakai oleh airplanes.live (/v2/point/LAT/LON/NM) dan
// adsb.fi (/api/v2/lat/LAT/lon/LON/dist/NM). Bentuk: {"ac":[{"hex":"..","flight":"..",...},...],...}
// Tiap pesawat dipotong dari token {"hex":" sampai token berikutnya, lalu kunci dicari di potongan itu.
// =====================================================================
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#define FLT_MAX_AC 40

struct FltAc {
  char     hx[7];      // kode ICAO 24-bit (6 hex)
  char     cs[9];      // callsign
  char     ty[5];      // tipe (B738, A320, ...)
  char     rg[9];      // registrasi
  bool     gnd;        // di darat
  int32_t  alt;        // kaki (barometrik; -1 = tidak ada)
  int16_t  gs;         // knot (-1 = tidak ada)
  int16_t  trk;        // derajat 0..359 (-1 = tidak ada)
  int16_t  vr;         // kaki/menit (0 = tidak ada)
  uint16_t sq;         // squawk desimal (mis. 7700); 0 = tidak ada
  float    e, n;       // offset timur / utara dari titik pusat (mil laut)
  float    dnm;        // jarak (mil laut)
};

// ---- pencarian kunci di potongan [seg, segEnd) ----
static inline const char* fltFind(const char* seg, const char* segEnd, const char* key) {
  char pat[24]; size_t kl = strlen(key);
  if (kl + 4 >= sizeof(pat)) return nullptr;
  pat[0] = '"'; memcpy(pat + 1, key, kl); pat[kl + 1] = '"'; pat[kl + 2] = ':'; pat[kl + 3] = 0;
  size_t pl = kl + 3;
  for (const char* p = seg; p + pl <= segEnd; p++) {
    if (*p == '"' && memcmp(p, pat, pl) == 0) return p + pl;
  }
  return nullptr;
}

static inline bool fltGetStr(const char* seg, const char* segEnd, const char* key, char* out, size_t cap) {
  out[0] = 0;
  const char* p = fltFind(seg, segEnd, key);
  if (!p || p >= segEnd || *p != '"') return false;
  p++;
  size_t w = 0;
  while (p < segEnd && *p != '"') {
    unsigned char c = (unsigned char)*p;
    if (c == '\\') { p += (p + 1 < segEnd) ? 2 : 1; continue; }
    if (c >= 33 && c < 127 && w + 1 < cap) out[w++] = (char)c;   // spasi di pinggir (callsign "BAW123  ") dibuang
    p++;
  }
  out[w] = 0;
  return w > 0;
}

// angka biasa; false kalau kunci tidak ada atau nilainya string ("ground")
static inline bool fltGetNum(const char* seg, const char* segEnd, const char* key, double* v) {
  const char* p = fltFind(seg, segEnd, key);
  if (!p || p >= segEnd) return false;
  char c = *p;
  if (!((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.')) return false;
  char buf[24]; size_t w = 0;
  while (p < segEnd && w + 1 < sizeof(buf)) {
    c = *p;
    if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E') buf[w++] = c; else break;
    p++;
  }
  buf[w] = 0;
  if (w == 0) return false;
  *v = atof(buf);
  return true;
}

// posisi relatif ke titik pusat (aproksimasi datar, cukup untuk <= 250 mil laut)
static inline void fltRel(double clat, double clon, double lat, double lon, float* e, float* n, float* d) {
  double dn = (lat - clat) * 60.0;
  double de = (lon - clon) * 60.0 * cos(clat * 3.14159265358979 / 180.0);
  *n = (float)dn; *e = (float)de; *d = (float)sqrt(dn * dn + de * de);
}

// Parse JSON -> out[] (maks maxN terdekat, terurut menaik menurut jarak). Mengembalikan jumlah; -1 kalau bukan JSON "ac".
static inline int fltParse(const char* js, double clat, double clon, FltAc* out, int maxN) {
  if (!js || maxN <= 0) return -1;
  const char* acs = strstr(js, "\"ac\":[");
  if (!acs) acs = strstr(js, "\"aircraft\":[");   // adsb.fi (readsb) memakai kunci "aircraft", bukan "ac"
  if (!acs) return -1;
  size_t jl = strlen(js);
  const char* end = js + jl;
  const char* TOK = "{\"hex\":\"";
  const size_t TL = 8;
  int cnt = 0;
  const char* p = strstr(acs, TOK);
  while (p) {
    const char* q = p + TL;
    const char* nx = strstr(q, TOK);
    const char* segEnd = nx ? nx : end;
    FltAc a; memset(&a, 0, sizeof(a));
    a.alt = -1; a.gs = -1; a.trk = -1;
    bool skip = false;
    for (const char* t = p; t + 14 <= segEnd; t++) if (*t == '"' && memcmp(t, "\"lastPosition\"", 14) == 0) { skip = true; break; }
    double lat, lon, v;
    if (!skip && fltGetNum(p, segEnd, "lat", &lat) && fltGetNum(p, segEnd, "lon", &lon)) {
      size_t hl = 0; while (q + hl < segEnd && q[hl] != '"' && hl < 6) hl++;
      memcpy(a.hx, q, hl); a.hx[hl] = 0;
      fltGetStr(p, segEnd, "flight", a.cs, sizeof(a.cs));
      fltGetStr(p, segEnd, "t", a.ty, sizeof(a.ty));
      fltGetStr(p, segEnd, "r", a.rg, sizeof(a.rg));
      const char* ab = fltFind(p, segEnd, "alt_baro");
      if (ab && ab < segEnd && *ab == '"') { a.gnd = true; a.alt = 0; }
      else if (fltGetNum(p, segEnd, "alt_baro", &v)) a.alt = (int32_t)v;
      else if (fltGetNum(p, segEnd, "alt_geom", &v)) a.alt = (int32_t)v;
      if (fltGetNum(p, segEnd, "gs", &v)) a.gs = (int16_t)(v + 0.5);
      if (fltGetNum(p, segEnd, "track", &v)) { int t = (int)(v + 0.5); a.trk = (int16_t)(((t % 360) + 360) % 360); }
      if (fltGetNum(p, segEnd, "baro_rate", &v)) a.vr = (int16_t)v;
      char sq[8];
      if (fltGetStr(p, segEnd, "squawk", sq, sizeof(sq))) a.sq = (uint16_t)atoi(sq);
      fltRel(clat, clon, lat, lon, &a.e, &a.n, &a.dnm);
      if (!a.cs[0]) { if (a.rg[0]) { strncpy(a.cs, a.rg, sizeof(a.cs) - 1); } else { strncpy(a.cs, a.hx, sizeof(a.cs) - 1); } }
      // insertion sort menurut jarak, simpan maxN terdekat
      int pos = cnt;
      while (pos > 0 && out[pos - 1].dnm > a.dnm) pos--;
      if (pos < maxN) {
        int last = (cnt < maxN) ? cnt : maxN - 1;
        for (int i = last; i > pos; i--) out[i] = out[i - 1];
        out[pos] = a;
        if (cnt < maxN) cnt++;
      }
    }
    p = nx;
  }
  return cnt;
}

// ketinggian utk tampilan: "FL350" / "4500 ft" / "Darat"; cap >= 10
static inline void fltAltText(const FltAc& a, char* o, size_t cap) {
  if (a.gnd) snprintf(o, cap, "GND");
  else if (a.alt < 0) snprintf(o, cap, "-");
  else if (a.alt >= 18000) snprintf(o, cap, "FL%03d", (int)((a.alt + 50) / 100));
  else snprintf(o, cap, "%d ft", (int)a.alt);
}
static inline bool fltEmergency(const FltAc& a) { return a.sq == 7700 || a.sq == 7600 || a.sq == 7500; }
