// test_avatar.cpp -- uji avatar_core.h (format, CRC32, JSON, parser balasan, cache LRU, antrean) di PC.
// g++ -std=c++11 -O1 -Ifirmware/phone -o /tmp/test_avatar tests/avatar/test_avatar.cpp && /tmp/test_avatar
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include "avatar_core.h"
static int fails = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if(!(c)){ fails++; printf("GAGAL  %s:%d  ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while(0)

static void makeFile(std::vector<uint8_t>& f, unsigned seed) {
  std::vector<uint8_t> px(AV_PX_BYTES); srand(seed); for (auto& b : px) b = (uint8_t)rand();
  f.assign(AV_FILE_BYTES, 0); avMakeFile(px.data(), f.data());
}
// meniru balasan server get_avatar / get_my_avatar
static std::string reply(const char* status, const std::vector<uint8_t>* f, const char* rev) {
  std::string s = std::string("{\"status\":\"") + status + "\"";
  if (rev) s += std::string(",\"rev\":\"") + rev + "\"";
  if (f) { std::vector<char> b(bkB64Len(f->size()) + 1); bkB64Enc(f->data(), f->size(), b.data(), b.size()); s += std::string(",\"data\":\"") + b.data() + "\""; }
  return s + "}";
}

int main() {
  // konstanta
  CHECK(AV_FILE_BYTES == 10372, "ukuran file");
  CHECK(bkB64Len(AV_FILE_BYTES) == AV_B64_LEN, "b64 len %zu", bkB64Len(AV_FILE_BYTES));
  // CRC32 vektor standar
  CHECK(avCrc32((const uint8_t*)"123456789", 9) == 0xCBF43926u, "crc32 standar");
  CHECK(avCrc32((const uint8_t*)"", 0) == 0u, "crc32 kosong");
  { uint32_t c = avCrcUpd(0xFFFFFFFFu, (const uint8_t*)"1234", 4); c = avCrcUpd(c, (const uint8_t*)"56789", 5);
    CHECK(~c == 0xCBF43926u, "crc32 bertahap"); }
  char rv[9]; avRevStr(0xABu, rv); CHECK(!strcmp(rv, "000000ab"), "rev %s", rv);

  // nama
  CHECK(avNameOk("Ren_01"), "nama ok"); CHECK(avNameOk("a.b-c"), "nama titik strip");
  CHECK(!avNameOk("ab"), "terlalu pendek"); CHECK(!avNameOk("abcdefghijklmnopq"), "17 huruf");
  CHECK(!avNameOk("a b c"), "spasi"); CHECK(!avNameOk("na\"me"), "kutip"); CHECK(!avNameOk(""), "kosong"); CHECK(!avNameOk(nullptr), "null");
  CHECK(!avNameOk("a/b\\c"), "pemisah path");
  CHECK(avNameEq("Ren", "rEN") && !avNameEq("Ren", "Rens"), "nama tanpa beda huruf");
  char k[17]; avNameKey("ReN_X", k); CHECK(!strcmp(k, "ren_x"), "key");

  // header + base64 prefix harus "TkEB" (dicek juga di avatar.sql)
  std::vector<uint8_t> f; makeFile(f, 1);
  CHECK(avHeaderOk(f.data()), "header");
  std::vector<char> b(AV_B64_LEN + 1); size_t bl = bkB64Enc(f.data(), f.size(), b.data(), b.size());
  CHECK(bl == AV_B64_LEN && !strncmp(b.data(), "TkEB", 4), "prefix b64 '%.4s'", b.data());
  CHECK(b[AV_B64_LEN - 1] == '=' && b[AV_B64_LEN - 2] == '=', "padding");

  // JSON put
  std::vector<char> out(AV_PUT_CAP + 8);
  const char* dev = "0123456789abcdef"; char tok[65]; memset(tok, 'a', 64); tok[64] = 0;
  size_t n = avBuildPut(f.data(), dev, tok, out.data(), AV_PUT_CAP);
  CHECK(n > AV_B64_LEN && n < AV_PUT_CAP, "put len %zu", n);
  CHECK(n == strlen(out.data()), "put NUL");
  CHECK(strstr(out.data(), "\"p_device_id\":\"0123456789abcdef\"") && strstr(out.data(), "\"p_rev\":\""), "put isi");
  CHECK(avBuildPut(f.data(), dev, tok, out.data(), AV_PUT_CAP - 1) == 0, "put ruang kurang");
  {  // p_data pada JSON = tepat base64 file, p_rev = CRC file
    std::string j(out.data()); size_t a = j.find("\"p_data\":\"") + 10, e = j.find('"', a);
    CHECK(e - a == AV_B64_LEN && j.compare(a, AV_B64_LEN, b.data()) == 0, "p_data cocok");
    char want[9]; avRevStr(avCrc32(f.data(), f.size()), want);
    CHECK(j.find(std::string("\"p_rev\":\"") + want + "\"") != std::string::npos, "p_rev cocok");
  }

  // JSON get publik
  char g[160];
  CHECK(avBuildGetPublic("Ren", nullptr, g, sizeof(g)) && !strcmp(g, "{\"p_username\":\"Ren\",\"p_have\":null}"), "get tanpa rev: %s", g);
  CHECK(avBuildGetPublic("Ren", "00112233", g, sizeof(g)) && strstr(g, "\"p_have\":\"00112233\""), "get dgn rev");
  CHECK(avBuildGetPublic("Ren", "bad", g, sizeof(g)) && strstr(g, "null"), "rev salah diabaikan");
  CHECK(avBuildGetPublic("a\"b", nullptr, g, sizeof(g)) == 0, "nama berbahaya ditolak (injeksi JSON)");
  CHECK(avBuildGetPublic("ab", nullptr, g, sizeof(g)) == 0, "nama pendek ditolak");

  // parser balasan
  char rev[9]; std::vector<uint8_t> got(AV_FILE_BYTES);
  char want[9]; avRevStr(avCrc32(f.data(), f.size()), want);
  std::string ok = reply("ok", &f, want);
  CHECK(avParseGet(ok.c_str(), ok.size(), got.data(), rev) == AV_R_OK && got == f && !strcmp(rev, want), "parse ok");
  std::string same = reply("same", nullptr, want);
  CHECK(avParseGet(same.c_str(), same.size(), got.data(), rev) == AV_R_SAME && !strcmp(rev, want), "parse same");
  std::string none = "{\"status\":\"none\"}";
  CHECK(avParseGet(none.c_str(), none.size(), got.data(), rev) == AV_R_NONE, "parse none");
  std::string inv = "{\"status\":\"invalid\"}";
  CHECK(avParseGet(inv.c_str(), inv.size(), got.data(), rev) == AV_R_NONE, "parse invalid");
  std::string bad1 = reply("ok", &f, "deadbeef");                      // rev tidak cocok isi
  CHECK(avParseGet(bad1.c_str(), bad1.size(), got.data(), rev) == AV_R_FAIL, "rev tak cocok ditolak");
  std::vector<uint8_t> f2 = f; f2[0] = 'X';                            // header rusak
  std::string bad2 = reply("ok", &f2, nullptr);
  CHECK(avParseGet(bad2.c_str(), bad2.size(), got.data(), rev) == AV_R_FAIL, "header rusak ditolak");
  std::vector<uint8_t> f3(f.begin(), f.end() - 3);                     // terpotong
  std::string bad3 = reply("ok", &f3, nullptr);
  CHECK(avParseGet(bad3.c_str(), bad3.size(), got.data(), rev) == AV_R_FAIL, "terpotong ditolak");
  std::string bad4 = "{\"status\":\"ok\",\"rev\":\"00112233\"}";       // tanpa data
  CHECK(avParseGet(bad4.c_str(), bad4.size(), got.data(), rev) == AV_R_FAIL, "tanpa data ditolak");
  std::string bad5 = "{\"status\":\"ok\",\"rev\":\"ZZZZZZZZ\",\"data\":\"x\"}";
  CHECK(avParseGet(bad5.c_str(), bad5.size(), got.data(), rev) == AV_R_FAIL, "rev non-hex ditolak");
  CHECK(avParseGet("", 0, got.data(), rev) == AV_R_FAIL && avParseGet("garbage", 7, got.data(), rev) == AV_R_FAIL, "sampah");
  std::string bad6 = "{\"status\":\"weird\"}";
  CHECK(avParseGet(bad6.c_str(), bad6.size(), got.data(), rev) == AV_R_FAIL, "status asing");
  // fuzz: balasan acak tidak boleh crash / dianggap OK
  srand(9); int fz = 0;
  for (int it = 0; it < 4000; it++) {
    std::string s = ok; int m = 1 + rand() % 6;
    for (int q = 0; q < m; q++) s[rand() % s.size()] = (char)(32 + rand() % 90);
    if (rand() % 5 == 0) s.resize(rand() % s.size());
    int r = avParseGet(s.c_str(), s.size(), got.data(), rev);
    if (r == AV_R_OK) { char w2[9]; avRevStr(avCrc32(got.data(), AV_FILE_BYTES), w2); if (!avHeaderOk(got.data())) fz++; }
  }
  CHECK(fz == 0, "fuzz: OK tapi header salah %d", fz);

  // balasan teks put/delete
  CHECK(avReplyOk("\"ok\"", 4) && avReplyOk(" \"ok\"\n", 6), "reply ok");
  CHECK(!avReplyOk("\"denied\"", 8) && !avReplyOk("ok", 2) && !avReplyOk("", 0), "reply bukan ok");

  // cache LRU
  AvEntry c[3]; memset(c, 0, sizeof(c));
  CHECK(avCacheFind(c, 3, "abc") == -1, "cache kosong");
  int s0 = avCacheSlot(c, 3); CHECK(s0 == 0, "slot kosong pertama"); avNameKey("Alice", c[0].key); c[0].used = 10;
  int s1 = avCacheSlot(c, 3); CHECK(s1 == 1, "slot kosong kedua"); avNameKey("Bobby", c[1].key); c[1].used = 5;
  int s2 = avCacheSlot(c, 3); CHECK(s2 == 2, "slot kosong ketiga"); avNameKey("Carol", c[2].key); c[2].used = 20;
  CHECK(avCacheSlot(c, 3) == 1, "korban = paling lama (Bobby)");
  CHECK(avCacheFind(c, 3, "ALICE") == 0 && avCacheFind(c, 3, "carol") == 2 && avCacheFind(c, 3, "dave") == -1, "find tanpa beda huruf");
  AvEntry e; memset(&e, 0, sizeof(e));
  CHECK(avNeedCheck(e, 1000, 600000, 1800000), "belum pernah dicek");
  e.checked = 1000;
  CHECK(!avNeedCheck(e, 1000 + 599999, 600000, 1800000) && avNeedCheck(e, 1000 + 600000, 600000, 1800000), "ttl");
  e.none = 1;
  CHECK(!avNeedCheck(e, 1000 + 600000, 600000, 1800000) && avNeedCheck(e, 1000 + 1800000, 600000, 1800000), "ttl none lebih lama");
  e.checked = 0xFFFFFF00u; CHECK(!avNeedCheck(e, 0xFFFFFF00u + 100, 600000, 1800000), "millis wrap");

  // antrean
  char q[4][AV_USER_MAX + 1]; int qn = 0;
  CHECK(avQueuePush(q, qn, 4, "Alice") && !avQueuePush(q, qn, 4, "alice") && qn == 1, "dedup");
  CHECK(!avQueuePush(q, qn, 4, "x y") && !avQueuePush(q, qn, 4, "ab") && qn == 1, "nama salah ditolak");
  avQueuePush(q, qn, 4, "bobby"); avQueuePush(q, qn, 4, "carol"); avQueuePush(q, qn, 4, "dave");
  CHECK(qn == 4 && !avQueuePush(q, qn, 4, "erin"), "antrean penuh");
  char pk[17]; avQueuePop(q, qn, pk); CHECK(!strcmp(pk, "alice") && qn == 3 && !strcmp(q[0], "bobby"), "pop FIFO");
  while (qn) { avQueuePop(q, qn, pk); }
  avQueuePop(q, qn, pk); CHECK(pk[0] == 0, "pop kosong");

  printf("%s: %d cek, %d gagal\n", fails ? "GAGAL" : "OK", checks, fails);
  return fails ? 1 : 0;
}
