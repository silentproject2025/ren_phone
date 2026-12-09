#include "bangkit_core.h"
#include <stdio.h>
#include <vector>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL baris %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
  BgHabit h; memset(&h, 0, sizeof(h)); strcpy(h.name, "Olahraga");
  const int32_t T = 20796;                                    // 2026-12-09
  // centang & hapus
  CHECK(bgSet(h, T) && !bgSet(h, T) && bgHas(h, T) && h.n == 1);
  CHECK(bgSet(h, T - 2) && bgSet(h, T - 1) && h.n == 3 && h.days[0] == T - 2 && h.days[2] == T);   // tetap terurut
  CHECK(bgStreak(h, T) == 3);
  CHECK(bgClear(h, T) && !bgClear(h, T) && h.n == 2);
  CHECK(bgStreak(h, T) == 2);                                 // hari ini belum dicentang: streak kemarin tetap hidup
  CHECK(bgStreak(h, T + 1) == 0);                             // lusa kosong -> putus
  bgSet(h, T - 10); bgSet(h, T - 11); bgSet(h, T - 12); bgSet(h, T - 13);
  CHECK(bgBest(h) == 4 && bgStreak(h, T) == 2);
  CHECK(bgCountRecent(h, T, 7) == 2 && bgCountRecent(h, T, 14) == 6);
  CHECK(!bgSet(h, -5));
  // lencana
  CHECK(bgBadge(0) == 0 && bgBadge(2) == 0 && bgBadge(3) == 1 && bgBadge(29) == 3 && bgBadge(30) == 4 && bgBadge(365) == 7 && bgBadge(9999) == 7);
  CHECK(bgNextBadgeAt(0) == 3 && bgNextBadgeAt(3) == 7 && bgNextBadgeAt(100) == 365 && bgNextBadgeAt(365) == 0);
  // penuh: hari terlama dibuang
  { BgHabit f; memset(&f, 0, sizeof(f)); for (int i = 0; i < BG_DAYS + 20; i++) bgSet(f, 1000 + i);
    CHECK(f.n == BG_DAYS && f.days[0] == 1020 && f.days[BG_DAYS - 1] == 1000 + BG_DAYS + 19);
    CHECK(!bgSet(f, 5)); CHECK(f.n == BG_DAYS && f.days[0] == 1020); }
  // nama & username
  { char s[32] = "  Ngoding\x01hari ini  "; bgCleanName(s); CHECK(strcmp(s, "Ngoding hari ini") == 0); }
  CHECK(bgUserOk("silentproject2025") && bgUserOk("a") && !bgUserOk("") && !bgUserOk("-x") && !bgUserOk("a b") && !bgUserOk("a/b") && !bgUserOk("a_b")
        && !bgUserOk("0123456789012345678901234567890123456789"));
  // berkas bolak-balik
  BgHabit hs[BG_MAX]; memset(hs, 0, sizeof(hs));
  strcpy(hs[0].name, "Ngoding"); hs[0].flags = BG_F_GITHUB; bgSet(hs[0], T); bgSet(hs[0], T - 1);
  strcpy(hs[1].name, "Tidur cukup"); bgSet(hs[1], T - 5);
  strcpy(hs[2].name, "Kosong");
  uint8_t buf[8192]; size_t L = bgSerialize(hs, 3, "silentproject2025", 1790000000u, buf, sizeof(buf));
  CHECK(L > 30);
  BgHabit r[BG_MAX]; char user[BG_USER + 1]; uint32_t sv = 0;
  int n = bgParse(buf, L, r, BG_MAX, user, sizeof(user), &sv);
  CHECK(n == 3 && sv == 1790000000u && strcmp(user, "silentproject2025") == 0);
  CHECK(strcmp(r[0].name, "Ngoding") == 0 && r[0].flags == BG_F_GITHUB && r[0].n == 2 && bgHas(r[0], T) && bgHas(r[0], T - 1));
  CHECK(strcmp(r[1].name, "Tidur cukup") == 0 && r[1].flags == 0 && r[1].n == 1 && bgHas(r[1], T - 5));
  CHECK(strcmp(r[2].name, "Kosong") == 0 && r[2].n == 0);
  CHECK(bgSerialize(hs, 3, "x", 1, buf, 20) == 0);
  { size_t l2 = bgSerialize(hs, 0, "", 5, buf, sizeof(buf)); CHECK(l2 > 0 && bgParse(buf, l2, r, BG_MAX, user, sizeof(user), &sv) == 0 && sv == 5 && user[0] == 0); }
  // penuh 6 kebiasaan x 366 hari muat di 60 KB (batas basis data)
  { BgHabit* big = new BgHabit[BG_MAX]; memset(big, 0, sizeof(BgHabit) * BG_MAX);
    for (int i = 0; i < BG_MAX; i++) { strcpy(big[i].name, "Nama kebiasaan panjang"); for (int d = 0; d < BG_DAYS; d++) bgSet(big[i], 20000 + d); }
    std::vector<uint8_t> o(48000); size_t l3 = bgSerialize(big, BG_MAX, "silentproject2025", 1790000000u, o.data(), o.size());
    CHECK(l3 > 0 && l3 < 40000);
    BgHabit* r2 = new BgHabit[BG_MAX]; int n3 = bgParse(o.data(), l3, r2, BG_MAX, user, sizeof(user), &sv);
    CHECK(n3 == BG_MAX && r2[5].n == BG_DAYS && r2[5].days[0] == 20000);
    delete[] big; delete[] r2; }
  // berkas rusak ditolak, tidak crash
  CHECK(bgParse((const uint8_t*)"", 0, r, BG_MAX, user, sizeof(user), &sv) == -1);
  CHECK(bgParse((const uint8_t*)"BG2 1\nU \n", 9, r, BG_MAX, user, sizeof(user), &sv) == -1);
  CHECK(bgParse((const uint8_t*)"BG1 1\nU \nH 0 a\nD 5 1 2\n", 22, r, BG_MAX, user, sizeof(user), &sv) == -1);      // indeks di luar
  CHECK(bgParse((const uint8_t*)"BG1 1\nU \nH 0 a\nD 0 1 x\n", 22, r, BG_MAX, user, sizeof(user), &sv) == -1);
  CHECK(bgParse((const uint8_t*)"BG1 1\nU a/b\n", 12, r, BG_MAX, user, sizeof(user), &sv) == -1);
  CHECK(bgParse((const uint8_t*)"BG1 1\nU \nH 0 a", 14, r, BG_MAX, user, sizeof(user), &sv) == -1);                  // tanpa \n penutup
  for (size_t cut = 0; cut < L; cut++) { BgHabit rr[BG_MAX]; (void)bgParse(buf, cut, rr, BG_MAX, user, sizeof(user), &sv); }
  CHECK(bgRemoteWins(1, 2) && !bgRemoteWins(2, 2) && !bgRemoteWins(3, 2));

  // --- pemindai GitHub: 4 kejadian, 2 PushEvent; teks commit berisi pola palsu; created_at non-Push diabaikan ---
  const char* js =
    "[{\"id\":\"1\",\"type\":\"PushEvent\",\"actor\":{\"id\":1,\"login\":\"silentproject2025\"},\"repo\":{\"id\":2,\"name\":\"a/b\"},"
      "\"payload\":{\"size\":1,\"commits\":[{\"sha\":\"abc\",\"message\":\"fix \\\"type\\\":\\\"PushEvent\\\" dan \\\"created_at\\\":\\\"2020-01-01T00:00:00Z\\\"\"}]},"
      "\"public\":true,\"created_at\":\"2026-12-08T17:30:00Z\"},"                       // 08 Des 17:30 UTC = 09 Des 00:30 WIB
    "{\"id\":\"2\",\"type\":\"IssuesEvent\",\"actor\":{\"id\":1},\"payload\":{\"issue\":{\"user\":{\"type\":\"User\"},\"created_at\":\"2026-12-01T00:00:00Z\"}},\"public\":true,\"created_at\":\"2026-12-07T05:00:00Z\"},"
    "{\"id\":\"3\",\"type\":\"PushEvent\",\"actor\":{\"id\":1},\"payload\":{\"size\":3},\"public\":true,\"created_at\":\"2026-12-08T01:00:00Z\"},"
    "{\"id\":\"4\",\"type\":\"PushEvent\",\"payload\":{},\"public\":true,\"created_at\":\"2026-12-08T02:00:00Z\"},"      // hari yang sama -> tidak dobel
    "{\"id\":\"5\",\"type\":\"WatchEvent\",\"payload\":{},\"public\":true,\"created_at\":\"2026-12-06T02:00:00Z\"}]";
  BgGhScan g; bgGhInit(&g, 7 * 3600);
  bgGhFeedBuf(&g, (const uint8_t*)js, strlen(js));
  CHECK(g.events == 3);
  CHECK(g.nd == 2);
  CHECK(g.nd == 2 && ((g.days[0] == T && g.days[1] == T - 1) || (g.days[0] == T - 1 && g.days[1] == T)));
  // sama persis tapi disuapkan 1 byte per panggilan & 7 byte per panggilan (jangan bergantung pada batas potongan jaringan)
  for (size_t chunk = 1; chunk <= 13; chunk += 6) {
    BgGhScan g2; bgGhInit(&g2, 7 * 3600);
    for (size_t i = 0; i < strlen(js); i += chunk) bgGhFeedBuf(&g2, (const uint8_t*)js + i, (strlen(js) - i < chunk) ? strlen(js) - i : chunk);
    CHECK(g2.events == 3 && g2.nd == 2);
  }
  // zona UTC: 2026-12-08T17:30Z tetap tanggal 08
  { BgGhScan g3; bgGhInit(&g3, 0); bgGhFeedBuf(&g3, (const uint8_t*)js, strlen(js)); bool has8 = false; for (int i = 0; i < g3.nd; i++) if (g3.days[i] == T - 1) has8 = true; CHECK(g3.nd == 1 && has8); }
  // sampah / kosong / dipotong tidak crash
  { BgGhScan g4; bgGhInit(&g4, 0); const char* junk = "\"type\":\"PushEvent\"\"created_at\":\"garbage-not-a-date!!"; bgGhFeedBuf(&g4, (const uint8_t*)junk, strlen(junk)); CHECK(g4.nd == 0); }
  { BgGhScan g5; bgGhInit(&g5, 0); bgGhFeedBuf(&g5, (const uint8_t*)"[]", 2); CHECK(g5.nd == 0 && g5.events == 0); }
  { BgGhScan g6; bgGhInit(&g6, 0); const char* big = "\"type\":\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\"\"type\":\"PushEvent\"\"created_at\":\"2026-12-08T01:00:00Z\"";
    bgGhFeedBuf(&g6, (const uint8_t*)big, strlen(big)); CHECK(g6.nd == 1); }
  { BgGhScan g7; bgGhInit(&g7, 0); 
    for (int i = 0; i < BG_GH_MAX + 50; i++) { char one[96]; int day = 1 + (i % 28); snprintf(one, sizeof(one), "\"type\":\"PushEvent\",\"created_at\":\"2025-%02d-%02dT00:00:00Z\"", 1 + (i / 28), day); bgGhFeedBuf(&g7, (const uint8_t*)one, strlen(one)); }
    CHECK(g7.nd <= BG_GH_MAX); }
  if (fails == 0) printf("bangkit: semua tes lulus\n");
  return fails ? 1 : 0;
}
