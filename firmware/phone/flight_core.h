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

// ---------------------------------------------------------------------
// Pencarian kota (Open-Meteo Geocoding) -- dipakai pemilih kota app Pesawat   // FLIGHT_CITY_V1
// JSON: {"results":[{"id":1,"name":"Jakarta","latitude":-6.21,"longitude":106.84,...,"country":"Indonesia","admin1":"Jakarta"},...]}
// ---------------------------------------------------------------------
#define FLT_MAX_CITY 5
struct FltCity {
  char name[32];
  char reg[52];     // "Provinsi, Negara"
  char lat[12];     // teks, mis. "-6.2146"
  char lon[12];
};

// string JSON dengan spasi dipertahankan; byte non-ASCII dibuang (font layar hanya ASCII)
static inline bool fltGetText(const char* seg, const char* segEnd, const char* key, char* out, size_t cap) {
  out[0] = 0;
  const char* p = fltFind(seg, segEnd, key);
  if (!p || p >= segEnd || *p != '"') return false;
  p++;
  size_t w = 0;
  while (p < segEnd && *p != '"') {
    unsigned char c = (unsigned char)*p;
    if (c == '\\') {
      if (p + 1 < segEnd && p[1] == 'u') p += (p + 6 <= segEnd) ? 6 : (segEnd - p);   // \uXXXX dilewati
      else p += (p + 1 < segEnd) ? 2 : 1;
      continue;
    }
    if (c >= 32 && c < 127 && w + 1 < cap) out[w++] = (char)c;
    p++;
  }
  while (w > 0 && out[w - 1] == ' ') w--;
  out[w] = 0;
  return w > 0;
}

// Mengembalikan jumlah kota (0..maxN); -1 kalau bukan JSON hasil pencarian. Tanpa "results" (tidak ada hasil) = 0.
static inline int fltParseCities(const char* js, FltCity* out, int maxN) {
  if (!js || maxN <= 0) return -1;
  const char* rs = strstr(js, "\"results\":[");
  if (!rs) return strstr(js, "\"generationtime_ms\"") ? 0 : -1;
  const char* end = js + strlen(js);
  const char* TOK = "{\"id\":";
  int cnt = 0;
  const char* p = strstr(rs, TOK);
  while (p && cnt < maxN) {
    const char* nx = strstr(p + 6, TOK);
    const char* segEnd = nx ? nx : end;
    double la, lo;
    char nm[32], ad[24], co[24];
    if (fltGetText(p, segEnd, "name", nm, sizeof(nm)) && fltGetNum(p, segEnd, "latitude", &la) && fltGetNum(p, segEnd, "longitude", &lo)) {
      fltGetText(p, segEnd, "admin1", ad, sizeof(ad));
      fltGetText(p, segEnd, "country", co, sizeof(co));
      FltCity& c = out[cnt];
      snprintf(c.name, sizeof(c.name), "%s", nm);
      if (ad[0] && co[0]) snprintf(c.reg, sizeof(c.reg), "%s, %s", ad, co);
      else snprintf(c.reg, sizeof(c.reg), "%s", ad[0] ? ad : co);
      snprintf(c.lat, sizeof(c.lat), "%.4f", la);
      snprintf(c.lon, sizeof(c.lon), "%.4f", lo);
      cnt++;
    }
    p = nx;
  }
  return cnt;
}

// URL-encode sederhana (spasi -> %20, dst); mengembalikan panjang
static inline size_t fltUrlEnc(const char* in, char* out, size_t cap) {
  static const char* HEXD = "0123456789ABCDEF";
  size_t w = 0;
  for (; *in && w + 4 < cap; in++) {
    unsigned char c = (unsigned char)*in;
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == '.') out[w++] = (char)c;
    else { out[w++] = '%'; out[w++] = HEXD[c >> 4]; out[w++] = HEXD[c & 15]; }
  }
  out[w] = 0;
  return w;
}

// warna menurut ketinggian (RGB565): rendah = oranye, menengah = hijau, tinggi = biru
static inline uint16_t fltAltRgb(int band) {
  static const uint16_t C[3] = { 0xFD43, 0x5EEF, 0x5D7F };
  return C[band < 0 ? 0 : (band > 2 ? 2 : band)];
}
static inline int fltAltBand(const FltAc& a) {
  if (a.alt < 0) return 1;
  if (a.alt < 5000) return 0;
  if (a.alt < 20000) return 1;
  return 2;
}
