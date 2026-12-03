// =====================================================================
// gempa_core.h -- logika murni app GEMPA (data BMKG)   // GEMPA_APP_V1
// =====================================================================
// Tanpa Arduino / String / FreeRTOS -> bisa dites di PC (tests/gempa/run.sh).
// Sumber data (BMKG Data Terbuka, tanpa API key):
//   https://data.bmkg.go.id/DataMKG/TEWS/autogempa.json      gempa terbaru   -> "gempa":{...}   (objek)
//   https://data.bmkg.go.id/DataMKG/TEWS/gempaterkini.json   15 gempa M 5.0+ -> "gempa":[{...}] (larik)
//   https://data.bmkg.go.id/DataMKG/TEWS/gempadirasakan.json 15 gempa dirasakan -> "gempa":[{...}]
// Kunci tiap gempa: Tanggal, Jam, DateTime, Coordinates ("-6.12,106.50"), Lintang, Bujur, Magnitude,
// Kedalaman ("10 km"), Wilayah, Potensi (hanya autogempa/terkini), Dirasakan (hanya dirasakan/autogempa), Shakemap.
// Tiap gempa dipotong dari '{' sebelum "Tanggal" sampai '{' gempa berikutnya (urutan kunci bebas),
// jadi bentuk objek tunggal maupun larik ditangani sama.
// Wajib mencantumkan BMKG sebagai sumber data.
// =====================================================================
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#define GMP_MAX 20

struct GmpQuake {
  char  tgl[16];     // "03 Des 2026"
  char  jam[16];     // "10:11:12 WIB"
  char  mag[6];      // teks magnitudo, mis. "5.1"
  char  dep[12];     // "10 km"
  char  wil[112];    // wilayah / pusat gempa
  char  pot[44];     // "Tidak berpotensi tsunami" (kosong di daftar dirasakan)
  char  fel[136];    // wilayah yang merasakan (kosong di daftar M5+)
  float magf;        // magnitudo angka (0 = tidak ada)
  float lat, lon;    // derajat (selatan / barat negatif); hasLoc = false kalau tidak ada
  bool  hasLoc;
};

// ---- pencarian kunci di potongan [seg, segEnd) ----
static inline const char* gmpFind(const char* seg, const char* segEnd, const char* key) {
  char pat[24]; size_t kl = strlen(key);
  if (kl + 4 >= sizeof(pat)) return nullptr;
  pat[0] = '"'; memcpy(pat + 1, key, kl); pat[kl + 1] = '"'; pat[kl + 2] = ':'; pat[kl + 3] = 0;
  size_t pl = kl + 3;
  for (const char* p = seg; p + pl <= segEnd; p++) {
    if (*p == '"' && memcmp(p, pat, pl) == 0) {
      const char* v = p + pl;
      while (v < segEnd && (*v == ' ' || *v == '\t' || *v == '\n' || *v == '\r')) v++;
      return v;
    }
  }
  return nullptr;
}

// string JSON; spasi dipertahankan, escape (\" \\ \/ \n) diurai, byte non-ASCII dibuang (font layar hanya ASCII)
static inline bool gmpGetText(const char* seg, const char* segEnd, const char* key, char* out, size_t cap) {
  out[0] = 0;
  const char* p = gmpFind(seg, segEnd, key);
  if (!p || p >= segEnd || *p != '"') return false;
  p++;
  size_t w = 0;
  while (p < segEnd && *p != '"') {
    unsigned char c = (unsigned char)*p;
    if (c == '\\') {
      if (p + 1 < segEnd && p[1] == 'u') { p += (p + 6 <= segEnd) ? 6 : (segEnd - p); continue; }
      if (p + 1 < segEnd) { c = (unsigned char)p[1]; p += 2; if (c == 'n' || c == 't' || c == 'r') c = ' '; }
      else { p++; continue; }
    } else p++;
    if (c >= 32 && c < 127 && w + 1 < cap) out[w++] = (char)c;
  }
  while (w > 0 && out[w - 1] == ' ') w--;
  out[w] = 0;
  return w > 0;
}

// "Coordinates":"-6.12,106.50" -> lat, lon
static inline bool gmpParseCoord(const char* s, float* lat, float* lon) {
  if (!s || !*s) return false;
  char* e1 = nullptr;
  double a = strtod(s, &e1);
  if (e1 == s || *e1 != ',') return false;
  char* e2 = nullptr;
  double b = strtod(e1 + 1, &e2);
  if (e2 == e1 + 1) return false;
  if (a < -90 || a > 90 || b < -180 || b > 180) return false;
  *lat = (float)a; *lon = (float)b;
  return true;
}

// Parse JSON BMKG -> out[] (urutan sama dengan BMKG: terbaru dulu). Mengembalikan jumlah; -1 kalau bukan JSON gempa.
static inline int gmpParse(const char* js, GmpQuake* out, int maxN) {
  if (!js || maxN <= 0) return -1;
  const char* gs = strstr(js, "\"gempa\"");
  if (!gs) return -1;
  const char* end = js + strlen(js);
  const char* KEY = "\"Tanggal\"";
  const size_t KL = 9;
  // titik awal tiap gempa = '{' terdekat sebelum "Tanggal"
  const char* starts[GMP_MAX + 1];
  int ns = 0;
  for (const char* p = strstr(gs, KEY); p && ns <= GMP_MAX; p = strstr(p + KL, KEY)) {
    const char* b = p;
    while (b > gs && *b != '{') b--;
    starts[ns++] = (*b == '{') ? b : p;
  }
  int cnt = 0;
  for (int i = 0; i < ns && cnt < maxN; i++) {
    const char* seg = starts[i];
    const char* segEnd = (i + 1 < ns) ? starts[i + 1] : end;
    GmpQuake q; memset(&q, 0, sizeof(q));
    char mg[6], co[32];
    if (!gmpGetText(seg, segEnd, "Magnitude", mg, sizeof(mg))) continue;     // tanpa magnitudo = bukan gempa
    memcpy(q.mag, mg, sizeof(mg));
    q.magf = (float)atof(mg);
    gmpGetText(seg, segEnd, "Tanggal", q.tgl, sizeof(q.tgl));
    gmpGetText(seg, segEnd, "Jam", q.jam, sizeof(q.jam));
    gmpGetText(seg, segEnd, "Kedalaman", q.dep, sizeof(q.dep));
    gmpGetText(seg, segEnd, "Wilayah", q.wil, sizeof(q.wil));
    gmpGetText(seg, segEnd, "Potensi", q.pot, sizeof(q.pot));
    gmpGetText(seg, segEnd, "Dirasakan", q.fel, sizeof(q.fel));
    if (gmpGetText(seg, segEnd, "Coordinates", co, sizeof(co))) q.hasLoc = gmpParseCoord(co, &q.lat, &q.lon);
    out[cnt++] = q;
  }
  return cnt;
}

// huruf kecil sederhana untuk pencarian "tidak"
static inline bool gmpHasWordCI(const char* s, const char* w) {
  size_t wl = strlen(w);
  for (; *s; s++) {
    size_t i = 0;
    while (i < wl && s[i]) {
      char c = s[i]; if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
      if (c != w[i]) break;
      i++;
    }
    if (i == wl) return true;
  }
  return false;
}

// potensi tsunami: teks "Berpotensi tsunami" (ya) vs "Tidak berpotensi tsunami" (tidak)
static inline bool gmpTsunami(const GmpQuake& q) {
  return gmpHasWordCI(q.pot, "berpotensi") && !gmpHasWordCI(q.pot, "tidak");
}

// kelas kekuatan: 0 = kecil (<4), 1 = sedang (4..<5), 2 = kuat (5..<6), 3 = besar (>=6)
static inline int gmpMagClass(float m) {
  if (m >= 6.0f) return 3;
  if (m >= 5.0f) return 2;
  if (m >= 4.0f) return 1;
  return 0;
}

// jarak lingkaran besar (haversine), km
static inline float gmpDistKm(double lat1, double lon1, double lat2, double lon2) {
  const double R = 6371.0, D = 3.14159265358979 / 180.0;
  double dla = (lat2 - lat1) * D, dlo = (lon2 - lon1) * D;
  double a = sin(dla / 2) * sin(dla / 2) + cos(lat1 * D) * cos(lat2 * D) * sin(dlo / 2) * sin(dlo / 2);
  if (a > 1.0) a = 1.0;
  return (float)(2.0 * R * asin(sqrt(a)));
}

// Pecah teks jadi baris selebar `cols` karakter (font tetap 6 px). Patah di spasi bila bisa.
// starts[i]/lens[i] menunjuk ke dalam `txt`; mengembalikan jumlah baris (maks maxLines). Kelebihan teks dipotong.
static inline int gmpWrap(const char* txt, int cols, int* starts, int* lens, int maxLines) {
  if (!txt || cols < 4 || maxLines <= 0) return 0;
  int n = (int)strlen(txt), i = 0, ln = 0;
  while (i < n && ln < maxLines) {
    while (i < n && txt[i] == ' ') i++;
    if (i >= n) break;
    int remain = n - i;
    int take = remain <= cols ? remain : cols;
    if (remain > cols) {
      int j = take;
      while (j > 0 && txt[i + j] != ' ') j--;       // cari spasi terakhir yang masih muat
      if (j > cols / 3) take = j;
    }
    int l = take;
    while (l > 0 && txt[i + l - 1] == ' ') l--;
    starts[ln] = i; lens[ln] = l; ln++;
    i += take;
  }
  return ln;
}

// Wilayah untuk baris daftar: buang awalan "Pusat gempa berada di " (hampir selalu ada, tidak informatif)
static inline const char* gmpShortWil(const char* w) {
  static const char PRE[] = "Pusat gempa berada di ";
  if (w && strncmp(w, PRE, sizeof(PRE) - 1) == 0) return w + sizeof(PRE) - 1;
  return w ? w : "";
}
