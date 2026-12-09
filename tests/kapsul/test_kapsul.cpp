#include "kapsul_core.h"
#include <stdio.h>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL baris %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
  // --- kalender ---
  CHECK(dcDaysFromCivil(1970, 1, 1) == 0);
  CHECK(dcDaysFromCivil(2000, 3, 1) == 11017);
  CHECK(dcDaysFromCivil(2026, 12, 9) == 20796);
  { int y; unsigned m, d; dcCivilFromDays(20796, &y, &m, &d); CHECK(y == 2026 && m == 12 && d == 9); }
  { int y; unsigned m, d; dcCivilFromDays(-1, &y, &m, &d); CHECK(y == 1969 && m == 12 && d == 31); }
  { int y; unsigned m, d; dcCivilFromDays(dcDaysFromCivil(2024, 2, 29), &y, &m, &d); CHECK(y == 2024 && m == 2 && d == 29); }
  CHECK(dcDayOf(0) == 0 && dcDayOf(86399) == 0 && dcDayOf(86400) == 1 && dcDayOf(-1) == -1 && dcDayOf(-86400) == -1 && dcDayOf(-86401) == -2);
  CHECK(dcWeekday(0) == 4);                       // 1970-01-01 Kamis
  CHECK(dcWeekday(20796) == 3);                   // 2026-12-09 Rabu
  { int64_t e; CHECK(dcParseIsoUtc("2026-12-09T03:04:05Z", &e) && e == 20796LL * 86400 + 3 * 3600 + 4 * 60 + 5); }
  { int64_t e; CHECK(!dcParseIsoUtc("2026-12-09 03:04:05Z", &e)); CHECK(!dcParseIsoUtc("2026-13-09T03:04:05Z", &e)); CHECK(!dcParseIsoUtc("2026-12-09T03:04", &e)); CHECK(!dcParseIsoUtc(nullptr, &e)); CHECK(!dcParseIsoUtc("abcd-ef-ghTij:kl:mnZ", &e)); }
  { char b[16]; dcFmtDate(20796, b, sizeof(b)); CHECK(strcmp(b, "2026-12-09") == 0); }
  // zona waktu: 2026-12-09 20:00 UTC = 10 Des 03:00 WIB
  { char b[16]; ksFmtDate((uint32_t)(20796LL * 86400 + 20 * 3600), 7 * 3600, b, sizeof(b)); CHECK(strcmp(b, "2026-12-10") == 0); }

  // --- format sisa waktu ---
  char f[24];
  ksFmtRemain(90061, f, sizeof(f)); CHECK(strcmp(f, "1d 1h") == 0);
  ksFmtRemain(3700, f, sizeof(f));  CHECK(strcmp(f, "1h 1m") == 0);
  ksFmtRemain(125, f, sizeof(f));   CHECK(strcmp(f, "2m 5s") == 0);
  ksFmtRemain(9, f, sizeof(f));     CHECK(strcmp(f, "9s") == 0);
  ksFmtRemain(365u * 86400u, f, sizeof(f)); CHECK(strcmp(f, "365d 0h") == 0);

  // --- kunci waktu ---
  KsCap c; memset(&c, 0, sizeof(c)); c.openAt = 1800000000u;
  CHECK(!ksUnlocked(c, 0));                       // jam belum sinkron -> tidak boleh terbuka
  CHECK(!ksUnlocked(c, 1799999999u) && ksUnlocked(c, 1800000000u) && ksUnlocked(c, 1900000000u));
  CHECK(ksRemain(c, 1799999000u) == 1000 && ksRemain(c, 1800000001u) == 0 && ksRemain(c, 5) == 0);

  // --- serialisasi bolak-balik (teks dgn baris baru, spasi, UTF-8, kata "C 1 2 3 4") ---
  KsCap a[3]; memset(a, 0, sizeof(a));
  a[0].created = 1790000000u; a[0].openAt = 1800000000u; a[0].flags = 0; strcpy(a[0].text, "Halo aku di masa lalu.\nSemoga kamu baik-baik saja \xE2\x9D\xA4");
  a[1].created = 1790000100u; a[1].openAt = 1790000160u; a[1].flags = KS_F_NOTIFIED; strcpy(a[1].text, "C 1 2 3 4\nKS1 5");
  a[2].created = 1; a[2].openAt = 2; a[2].flags = 3; a[2].text[0] = 0;
  uint8_t buf[4096]; size_t L = ksSerialize(a, 3, 1790000200u, buf, sizeof(buf));
  CHECK(L > 20);
  KsCap r[KS_MAX]; uint32_t sv = 0; int n = ksParse(buf, L, r, KS_MAX, &sv);
  CHECK(n == 3 && sv == 1790000200u);
  CHECK(r[0].created == 1790000000u && r[0].openAt == 1800000000u && strcmp(r[0].text, a[0].text) == 0);
  CHECK(r[1].flags == KS_F_NOTIFIED && strcmp(r[1].text, "C 1 2 3 4\nKS1 5") == 0);
  CHECK(r[2].flags == 3 && r[2].text[0] == 0);
  CHECK(ksSerialize(a, 3, 5, buf, 10) == 0);       // buffer kekecilan
  CHECK(ksSerialize(a, 0, 7, buf, sizeof(buf)) > 0 && ksParse(buf, 6, r, KS_MAX, &sv) == 0 && sv == 7);

  // --- berkas rusak ditolak, tidak crash ---
  CHECK(ksParse((const uint8_t*)"", 0, r, KS_MAX, &sv) == -1);
  CHECK(ksParse((const uint8_t*)"KS2 1\n", 6, r, KS_MAX, &sv) == -1);
  CHECK(ksParse((const uint8_t*)"KS1 1\nC 1 2 0 3\nab\n", 18, r, KS_MAX, &sv) == -1);            // panjang tak cocok
  CHECK(ksParse((const uint8_t*)"KS1 1\nC 1 2 0 999999\nab\n", 24, r, KS_MAX, &sv) == -1);       // len > KS_TXT
  CHECK(ksParse((const uint8_t*)"KS1 99999999999\n", 15, r, KS_MAX, &sv) == -1);                 // angka kebesaran
  CHECK(ksParse((const uint8_t*)"KS1 1\nX 1 2 0 0\n\n", 17, r, KS_MAX, &sv) == -1);
  for (size_t cut = 0; cut < L; cut++) { int rr = ksParse(buf, cut, r, KS_MAX, &sv); (void)rr; }   // terpotong di mana pun: aman (dijaga sanitizer)
  { // lebih dari KS_MAX kapsul -> ditolak
    char big[2048]; int p = snprintf(big, sizeof(big), "KS1 1\n");
    for (int i = 0; i < KS_MAX + 1; i++) p += snprintf(big + p, sizeof(big) - p, "C 1 2 0 1\nx\n");
    CHECK(ksParse((const uint8_t*)big, (size_t)p, r, KS_MAX, &sv) == -1);
  }
  { // NUL di dalam teks -> ditolak
    uint8_t z[] = {'K','S','1',' ','1','\n','C',' ','1',' ','2',' ','0',' ','2','\n','a',0,'\n'};
    CHECK(ksParse(z, sizeof(z), r, KS_MAX, &sv) == -1);
  }
  { KsCap t; memset(&t, 0, sizeof(t)); strcpy(t.text, "a\rb\x01" "c\nd"); ksCleanText(t.text); CHECK(strcmp(t.text, "a b c\nd") == 0); }

  // --- urut & pemilihan salinan ---
  KsCap s[3]; memset(s, 0, sizeof(s)); s[0].openAt = 30; s[1].openAt = 10; s[2].openAt = 20;
  ksSort(s, 3); CHECK(s[0].openAt == 10 && s[1].openAt == 20 && s[2].openAt == 30);
  CHECK(ksRemoteWins(5, 6) && !ksRemoteWins(6, 6) && !ksRemoteWins(7, 6) && ksRemoteWins(0, 1));
  if (fails == 0) printf("kapsul: semua tes lulus\n");
  return fails ? 1 : 0;
}
