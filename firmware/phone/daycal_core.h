// =====================================================================
// daycal_core.h -- kalender sipil murni (tanpa Arduino), dipakai Kapsul Waktu & Hari Bangkit.   // KAPSUL_V1 BANGKIT_V1
// Hari = jumlah hari sejak 1970-01-01 (hari lokal bila epoch sudah digeser zona waktu). Diuji di PC: tests/kapsul, tests/bangkit.
// Algoritma sipil dari Howard Hinnant (domain publik).
// =====================================================================
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static inline int64_t dcDaysFromCivil(int y, unsigned m, unsigned d) {
  y -= (m <= 2);
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}
static inline void dcCivilFromDays(int64_t z, int* y, unsigned* m, unsigned* d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int yy = (int)yoe + (int)(era * 400);
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  *d = doy - (153 * mp + 2) / 5 + 1;
  *m = mp < 10 ? mp + 3 : mp - 9;
  *y = yy + (*m <= 2);
}
// epoch detik (sudah digeser zona waktu) -> nomor hari (pembulatan ke bawah, benar utk nilai negatif)
static inline int32_t dcDayOf(int64_t epochSec) {
  int64_t q = epochSec / 86400;
  if (epochSec % 86400 < 0) q--;
  return (int32_t)q;
}
static inline int dcWeekday(int32_t day) { int w = (int)((day + 4) % 7); return w < 0 ? w + 7 : w; }   // 0 = Minggu
// "2026-12-09T03:04:05Z" -> epoch detik UTC. false bila bentuknya tidak cocok / angka di luar rentang.
static inline bool dcParseIsoUtc(const char* s, int64_t* out) {
  if (!s) return false;
  for (int i = 0; i < 19; i++) if (!s[i]) return false;
  static const char pat[] = "dddd-dd-ddTdd:dd:dd";
  for (int i = 0; i < 19; i++) {
    if (pat[i] == 'd') { if (s[i] < '0' || s[i] > '9') return false; }
    else if (s[i] != pat[i]) return false;
  }
  #define DC_N2(o) ((s[o] - '0') * 10 + (s[o + 1] - '0'))
  int y = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
  int mo = DC_N2(5), d = DC_N2(8), hh = DC_N2(11), mi = DC_N2(14), ss = DC_N2(17);
  #undef DC_N2
  if (y < 1970 || y > 2200 || mo < 1 || mo > 12 || d < 1 || d > 31 || hh > 23 || mi > 59 || ss > 60) return false;
  *out = dcDaysFromCivil(y, (unsigned)mo, (unsigned)d) * 86400 + hh * 3600 + mi * 60 + ss;
  return true;
}
// nomor hari -> "2026-12-09" (cap >= 11)
static inline void dcFmtDate(int32_t day, char* out, size_t cap) {
  int y; unsigned m, d; dcCivilFromDays(day, &y, &m, &d);
  snprintf(out, cap, "%04d-%02u-%02u", y, m, d);
}
