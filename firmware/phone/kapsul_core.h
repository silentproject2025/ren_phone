// =====================================================================
// kapsul_core.h -- inti app KAPSUL WAKTU (C++ murni, tanpa Arduino; diuji di PC: tests/kapsul/run.sh)   // KAPSUL_V1
// Kapsul = pesan untuk diri sendiri yang baru bisa dibuka pada waktu tertentu.
// Berkas (juga isi yang dienkripsi ke database, slot "capsule"):
//   "KS1 <savedAt>\n"  lalu per kapsul  "C <created> <openAt> <flags> <len>\n<len byte teks>\n"
// savedAt = epoch UTC saat daftar terakhir diubah; dipakai memilih salinan terbaru (lokal vs database).
// =====================================================================
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "daycal_core.h"

#define KS_MAX        12
#define KS_TXT        400
#define KS_F_NOTIFIED 1          // notifikasi "kapsul terbuka" sudah ditampilkan
#define KS_F_READ     2          // isinya sudah dibaca
#define KS_EPOCH_OK   1600000000u   // epoch di bawah ini = jam belum sinkron
struct KsCap { uint32_t created; uint32_t openAt; uint8_t flags; char text[KS_TXT + 1]; };

static inline bool ksClockOk(uint32_t now) { return now >= KS_EPOCH_OK; }
static inline bool ksUnlocked(const KsCap& c, uint32_t now) { return ksClockOk(now) && now >= c.openAt; }
static inline uint32_t ksRemain(const KsCap& c, uint32_t now) { return (ksClockOk(now) && c.openAt > now) ? c.openAt - now : 0; }

// 90061 -> "1d 1h", 3700 -> "1h 1m", 125 -> "2m 5s". Netral bahasa. cap >= 16.
static inline void ksFmtRemain(uint32_t sec, char* out, size_t cap) {
  uint32_t d = sec / 86400, h = (sec % 86400) / 3600, m = (sec % 3600) / 60, s = sec % 60;
  if (d > 0)      snprintf(out, cap, "%ud %uh", (unsigned)d, (unsigned)h);
  else if (h > 0) snprintf(out, cap, "%uh %um", (unsigned)h, (unsigned)m);
  else if (m > 0) snprintf(out, cap, "%um %us", (unsigned)m, (unsigned)s);
  else            snprintf(out, cap, "%us", (unsigned)s);
}
// epoch UTC + geser zona waktu -> "2026-12-09". cap >= 11
static inline void ksFmtDate(uint32_t epoch, long tzSec, char* out, size_t cap) {
  dcFmtDate(dcDayOf((int64_t)epoch + tzSec), out, cap);
}

static inline void ksCleanText(char* t) {          // buang NUL/kontrol; \r -> spasi; \n tetap
  for (char* p = t; *p; p++) { unsigned char c = (unsigned char)*p; if (c == '\r') *p = ' '; else if (c < 32 && c != '\n') *p = ' '; }
}

// Tulis daftar -> out. Mengembalikan panjang, 0 = buffer kurang.
static inline size_t ksSerialize(const KsCap* caps, int n, uint32_t savedAt, uint8_t* out, size_t cap) {
  size_t p = 0;
  int w = snprintf((char*)out, cap, "KS1 %u\n", (unsigned)savedAt);
  if (w < 0 || (size_t)w >= cap) return 0;
  p = (size_t)w;
  for (int i = 0; i < n && i < KS_MAX; i++) {
    size_t L = strlen(caps[i].text);
    if (L > KS_TXT) L = KS_TXT;
    char h[64];
    int hl = snprintf(h, sizeof(h), "C %u %u %u %u\n", (unsigned)caps[i].created, (unsigned)caps[i].openAt, (unsigned)caps[i].flags, (unsigned)L);
    if (hl < 0 || p + (size_t)hl + L + 1 > cap) return 0;
    memcpy(out + p, h, (size_t)hl); p += (size_t)hl;
    memcpy(out + p, caps[i].text, L); p += L;
    out[p++] = '\n';
  }
  return p;
}

static inline bool ksNum(const uint8_t* b, size_t n, size_t* p, uint32_t* v) {   // angka desimal tanpa tanda, berhenti di non-digit
  size_t i = *p; uint64_t x = 0; int dg = 0;
  while (i < n && b[i] >= '0' && b[i] <= '9' && dg < 10) { x = x * 10 + (b[i] - '0'); i++; dg++; }
  if (!dg || x > 0xFFFFFFFFull) return false;
  *v = (uint32_t)x; *p = i; return true;
}
// Baca daftar. Mengembalikan jumlah kapsul (>= 0) atau -1 bila bukan format KS1 / rusak. Teks tak valid -> ditolak seluruhnya.
static inline int ksParse(const uint8_t* b, size_t n, KsCap* out, int maxN, uint32_t* savedAt) {
  size_t p = 0; uint32_t v = 0;
  if (n < 5 || memcmp(b, "KS1 ", 4) != 0) return -1;
  p = 4;
  if (!ksNum(b, n, &p, &v)) return -1;
  if (savedAt) *savedAt = v;
  if (p >= n || b[p] != '\n') return -1;
  p++;
  int cnt = 0;
  while (p < n) {
    if (p + 2 > n || b[p] != 'C' || b[p + 1] != ' ') return -1;
    p += 2;
    uint32_t cr, oa, fl, len;
    if (!ksNum(b, n, &p, &cr) || p >= n || b[p++] != ' ') return -1;
    if (!ksNum(b, n, &p, &oa) || p >= n || b[p++] != ' ') return -1;
    if (!ksNum(b, n, &p, &fl) || p >= n || b[p++] != ' ') return -1;
    if (!ksNum(b, n, &p, &len) || p >= n || b[p++] != '\n') return -1;
    if (len > KS_TXT || p + len + 1 > n || b[p + len] != '\n') return -1;
    if (cnt >= maxN || cnt >= KS_MAX) return -1;
    KsCap& c = out[cnt];
    c.created = cr; c.openAt = oa; c.flags = (uint8_t)(fl & 3);
    memcpy(c.text, b + p, len); c.text[len] = 0;
    for (uint32_t i = 0; i < len; i++) if (c.text[i] == 0) return -1;
    ksCleanText(c.text);
    p += len + 1;
    cnt++;
  }
  return cnt;
}

// Urutkan: yang paling cepat terbuka dulu; yang sudah terbuka (belum dibaca) di atas.
static inline void ksSort(KsCap* caps, int n) {
  for (int i = 1; i < n; i++) {
    KsCap t = caps[i]; int j = i - 1;
    while (j >= 0 && caps[j].openAt > t.openAt) { caps[j + 1] = caps[j]; j--; }
    caps[j + 1] = t;
  }
}
// Pilih salinan: true = pakai yang DARI DATABASE (lebih baru). Seri -> lokal.
static inline bool ksRemoteWins(uint32_t localSaved, uint32_t remoteSaved) { return remoteSaved > localSaved; }
