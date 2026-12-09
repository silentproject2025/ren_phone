// =====================================================================
// bangkit_core.h -- inti app HARI BANGKIT (C++ murni, tanpa Arduino; diuji di PC: tests/bangkit/run.sh)   // BANGKIT_V1
// * Kebiasaan harian (maks BG_MAX), tiap hari dicentang = satu nomor hari (hari lokal, lihat daycal_core.h).
// * Streak = hari berurutan sampai hari ini. Hari ini belum dicentang tidak memutus streak (masih bisa dicentang sampai tengah malam).
// * Kebiasaan #0 bisa ditautkan ke GitHub: hari yang ada PushEvent publik tercentang otomatis (BgGhScan, parser aliran:
//   balasan /users/<nama>/events/public bisa ratusan KB, jadi dibaca per karakter tanpa menampung seluruh JSON).
// Berkas (juga isi yang dienkripsi ke database, slot "streak"):
//   "BG1 <savedAt>\n" "U <usernameGitHub>\n" lalu per kebiasaan "H <flags> <nama>\n" dan "D <indeks> <hari> <hari> ...\n"
// =====================================================================
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "daycal_core.h"

#define BG_MAX        6
#define BG_NAME       24
#define BG_DAYS       366          // hari tercentang yang disimpan per kebiasaan (yang terbaru)
#define BG_USER       40
#define BG_F_GITHUB   1            // kebiasaan ini terisi otomatis dari GitHub
#define BG_GH_MAX     128          // hari berbeda maksimum dari satu balasan GitHub

struct BgHabit { char name[BG_NAME + 1]; uint8_t flags; uint16_t n; int32_t days[BG_DAYS]; };   // days: urut menaik

static inline bool bgHas(const BgHabit& h, int32_t day) {
  int lo = 0, hi = (int)h.n - 1;
  while (lo <= hi) { int mid = (lo + hi) / 2; if (h.days[mid] == day) return true; if (h.days[mid] < day) lo = mid + 1; else hi = mid - 1; }
  return false;
}
// Centang hari. true = berubah. Penuh -> hari paling lama dibuang.
static inline bool bgSet(BgHabit& h, int32_t day) {
  if (day < 0) return false;
  int lo = 0, hi = (int)h.n;
  while (lo < hi) { int mid = (lo + hi) / 2; if (h.days[mid] < day) lo = mid + 1; else hi = mid; }
  if (lo < (int)h.n && h.days[lo] == day) return false;
  if (h.n >= BG_DAYS) {
    if (lo == 0) return false;                                       // lebih tua dari semua yang tersimpan
    memmove(h.days, h.days + 1, sizeof(int32_t) * (size_t)(h.n - 1));
    h.n--; lo--;
  }
  memmove(h.days + lo + 1, h.days + lo, sizeof(int32_t) * (size_t)(h.n - lo));
  h.days[lo] = day; h.n++;
  return true;
}
static inline bool bgClear(BgHabit& h, int32_t day) {
  for (int i = 0; i < (int)h.n; i++) if (h.days[i] == day) {
    memmove(h.days + i, h.days + i + 1, sizeof(int32_t) * (size_t)(h.n - i - 1)); h.n--; return true;
  }
  return false;
}
// Streak berjalan: berakhir hari ini; bila hari ini belum dicentang, berakhir kemarin.
static inline int bgStreak(const BgHabit& h, int32_t today) {
  int32_t d = bgHas(h, today) ? today : today - 1;
  int c = 0;
  while (bgHas(h, d)) { c++; d--; }
  return c;
}
// Streak terpanjang sepanjang data yang tersimpan.
static inline int bgBest(const BgHabit& h) {
  int best = 0, cur = 0;
  for (int i = 0; i < (int)h.n; i++) {
    if (i > 0 && h.days[i] == h.days[i - 1] + 1) cur++; else cur = 1;
    if (cur > best) best = cur;
  }
  return best;
}
// Lencana menurut streak berjalan / terbaik: 0 belum ada, 1..7
static const int BG_BADGE_AT[7] = { 3, 7, 14, 30, 60, 100, 365 };
static inline int bgBadge(int streak) { int b = 0; for (int i = 0; i < 7; i++) if (streak >= BG_BADGE_AT[i]) b = i + 1; return b; }
static inline int bgNextBadgeAt(int streak) { for (int i = 0; i < 7; i++) if (streak < BG_BADGE_AT[i]) return BG_BADGE_AT[i]; return 0; }
// Jumlah hari tercentang dalam `span` hari terakhir (termasuk hari ini)
static inline int bgCountRecent(const BgHabit& h, int32_t today, int span) { int c = 0; for (int i = 0; i < span; i++) if (bgHas(h, today - i)) c++; return c; }

static inline void bgCleanName(char* s) {                            // satu baris, tanpa kontrol, pangkas spasi ujung
  for (char* p = s; *p; p++) if ((unsigned char)*p < 32) *p = ' ';
  size_t L = strlen(s); while (L && s[L - 1] == ' ') s[--L] = 0;
  size_t k = 0; while (s[k] == ' ') k++;
  if (k) memmove(s, s + k, strlen(s + k) + 1);
}
static inline bool bgUserOk(const char* u) {                         // nama pengguna GitHub: huruf/angka/'-', 1..39
  size_t L = u ? strlen(u) : 0;
  if (L < 1 || L > 39) return false;
  for (size_t i = 0; i < L; i++) { char c = u[i]; if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) return false; }
  return u[0] != '-';
}

// ---------------------------------------------------------------- berkas
static inline size_t bgSerialize(const BgHabit* hs, int nh, const char* user, uint32_t savedAt, uint8_t* out, size_t cap) {
  size_t p = 0;
  int w = snprintf((char*)out, cap, "BG1 %u\nU %s\n", (unsigned)savedAt, (user && bgUserOk(user)) ? user : "");
  if (w < 0 || (size_t)w >= cap) return 0;
  p = (size_t)w;
  for (int i = 0; i < nh && i < BG_MAX; i++) {
    w = snprintf((char*)out + p, cap - p, "H %u %s\n", (unsigned)hs[i].flags, hs[i].name);
    if (w < 0 || (size_t)w >= cap - p) return 0;
    p += (size_t)w;
    if (hs[i].n == 0) continue;
    w = snprintf((char*)out + p, cap - p, "D %d", i);
    if (w < 0 || (size_t)w >= cap - p) return 0;
    p += (size_t)w;
    for (int k = 0; k < (int)hs[i].n; k++) {
      w = snprintf((char*)out + p, cap - p, " %d", (int)hs[i].days[k]);
      if (w < 0 || (size_t)w >= cap - p) return 0;
      p += (size_t)w;
    }
    if (p + 2 > cap) return 0;
    out[p++] = '\n';
  }
  return p;
}
// Baca berkas. Mengembalikan jumlah kebiasaan (>= 0) atau -1 bila bukan format BG1 / rusak.
static inline int bgParse(const uint8_t* b, size_t n, BgHabit* hs, int maxH, char* user, size_t userCap, uint32_t* savedAt) {
  if (n < 6 || memcmp(b, "BG1 ", 4) != 0) return -1;
  if (maxH > BG_MAX) maxH = BG_MAX;
  for (int i = 0; i < maxH; i++) memset(&hs[i], 0, sizeof(BgHabit));
  if (userCap) user[0] = 0;
  int nh = 0; size_t p = 0; bool first = true;
  while (p < n) {
    size_t e = p; while (e < n && b[e] != '\n') e++;
    if (e >= n) return -1;                                            // baris tidak diakhiri \n
    const char* ln = (const char*)b + p; size_t L = e - p;
    if (first) {
      char t[16]; if (L < 5 || L > 15) return -1;
      memcpy(t, ln + 4, L - 4); t[L - 4] = 0;
      for (size_t i = 0; t[i]; i++) if (t[i] < '0' || t[i] > '9') return -1;
      unsigned long v = strtoul(t, nullptr, 10); if (L - 4 > 10 || v > 0xFFFFFFFFul) return -1;
      if (savedAt) *savedAt = (uint32_t)v;
      first = false;
    } else if (L >= 2 && ln[0] == 'U' && ln[1] == ' ') {
      char t[BG_USER + 1]; size_t k = L - 2; if (k > BG_USER - 1) return -1;
      memcpy(t, ln + 2, k); t[k] = 0;
      if (k && !bgUserOk(t)) return -1;
      if (userCap) { strncpy(user, t, userCap - 1); user[userCap - 1] = 0; }
    } else if (L >= 2 && ln[0] == 'U') {
      if (L != 1 && ln[1] != ' ') return -1;
    } else if (L >= 4 && ln[0] == 'H' && ln[1] == ' ') {
      if (nh >= maxH) return -1;
      if (ln[2] < '0' || ln[2] > '9' || ln[3] != ' ') return -1;
      BgHabit& h = hs[nh];
      h.flags = (uint8_t)((ln[2] - '0') & 1);
      size_t k = L - 4; if (k > BG_NAME) k = BG_NAME;
      memcpy(h.name, ln + 4, k); h.name[k] = 0;
      bgCleanName(h.name);
      nh++;
    } else if (L >= 3 && ln[0] == 'D' && ln[1] == ' ') {
      size_t i = 2; long idx = 0; int dg = 0;
      while (i < L && ln[i] >= '0' && ln[i] <= '9' && dg < 3) { idx = idx * 10 + (ln[i] - '0'); i++; dg++; }
      if (!dg || idx >= nh) return -1;
      BgHabit& h = hs[idx];
      while (i < L) {
        if (ln[i] != ' ') return -1;
        i++;
        long v = 0; int d2 = 0;
        while (i < L && ln[i] >= '0' && ln[i] <= '9' && d2 < 7) { v = v * 10 + (ln[i] - '0'); i++; d2++; }
        if (!d2) return -1;
        bgSet(h, (int32_t)v);
      }
    } else if (L == 0) {
      // baris kosong: abaikan
    } else return -1;
    p = e + 1;
  }
  if (first) return -1;
  return nh;
}
static inline bool bgRemoteWins(uint32_t localSaved, uint32_t remoteSaved) { return remoteSaved > localSaved; }

// ---------------------------------------------------------------- pemindai aliran GitHub
// Balasan GitHub: [ {"id":..,"type":"PushEvent","actor":{..},"repo":{..},"payload":{..},"public":true,"created_at":"2026-12-09T03:04:05Z"}, ... ]
// Urutan kunci tingkat atas tetap (type sebelum created_at). Hanya created_at milik PushEvent yang dicatat.
// Tanda kutip di dalam string JSON selalu berbentuk \" , jadi teks commit tidak bisa memalsukan pola ini.
struct BgGhScan {
  char    win[24];  int wn;          // jendela geser: 23 karakter terakhir
  int     mode;                      // 0 biasa | 1 membaca nilai "type" | 2 membaca nilai "created_at"
  char    buf[24];  int bn;
  bool    isPush;
  long    tz;                        // detik (zona waktu lokal)
  int32_t days[BG_GH_MAX]; int nd;
  int     events;                    // jumlah PushEvent yang berhasil dibaca
};
static inline void bgGhInit(BgGhScan* g, long tzSec) { memset(g, 0, sizeof(*g)); g->tz = tzSec; }
static inline bool bgGhEnds(const BgGhScan* g, const char* pat) {
  int L = (int)strlen(pat); if (g->wn < L) return false;
  return memcmp(g->win + g->wn - L, pat, (size_t)L) == 0;
}
static inline void bgGhFeed(BgGhScan* g, char c) {
  if (g->mode == 1) {                                   // nilai "type"
    if (c == '"') { g->buf[g->bn] = 0; g->isPush = (strcmp(g->buf, "PushEvent") == 0); g->mode = 0; g->wn = 0; return; }
    if (g->bn < 22) g->buf[g->bn++] = c; else { g->mode = 0; g->wn = 0; }
    return;
  }
  if (g->mode == 2) {                                   // nilai "created_at"
    if (g->bn < 20) { g->buf[g->bn++] = c; if (g->bn < 20) return; }
    g->buf[g->bn] = 0; g->mode = 0; g->wn = 0;
    int64_t e;
    if (g->isPush && dcParseIsoUtc(g->buf, &e)) {
      int32_t day = dcDayOf(e + g->tz);
      bool dup = false; for (int i = 0; i < g->nd; i++) if (g->days[i] == day) { dup = true; break; }
      if (!dup && g->nd < BG_GH_MAX) g->days[g->nd++] = day;
      g->events++;
    }
    g->isPush = false;
    return;
  }
  if (g->wn >= 23) { memmove(g->win, g->win + 1, 22); g->wn = 22; }
  g->win[g->wn++] = c;
  if (c == '"') {
    if (bgGhEnds(g, "\"type\":\""))            { g->mode = 1; g->bn = 0; }
    else if (bgGhEnds(g, "\"created_at\":\"")) { if (g->isPush) { g->mode = 2; g->bn = 0; } }
  }
}
static inline void bgGhFeedBuf(BgGhScan* g, const uint8_t* p, size_t n) { for (size_t i = 0; i < n; i++) bgGhFeed(g, (char)p[i]); }
