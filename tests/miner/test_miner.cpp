// Tes PC miner_core.h -- MINER_APP_V1
#include "miner_core.h"
#include <cstdio>
#include <string>
#include <ctime>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL baris %d: %s\n", __LINE__, #c); fails++; } } while (0)

static std::string hex(const uint8_t* d, size_t n) { char b[200]; mnHexEncode(d, n, b); return b; }
static std::string rev(const uint8_t* d, size_t n) { uint8_t t[64]; for (size_t i = 0; i < n; i++) t[i] = d[n-1-i]; return hex(t, n); }

int main() {
  // 1. SHA256 vektor standar
  uint8_t o[32];
  mnSha256((const uint8_t*)"abc", 3, o);
  CHECK(hex(o, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  mnSha256((const uint8_t*)"", 0, o);
  CHECK(hex(o, 32) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  const char* two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  mnSha256((const uint8_t*)two, strlen(two), o);
  CHECK(hex(o, 32) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

  // 2. Blok genesis: header 80 byte -> hash
  uint8_t hdr[80];
  const char* gen = "0100000000000000000000000000000000000000000000000000000000000000000000003ba3edfd7a7b12b27ac72c3e67768f617fc81bc3888a51323a9fb8aa4b1e5e4a29ab5f49ffff001d1dac2b7c";
  CHECK(mnHexDecode(gen, 160, hdr, 80) == 80);
  mnSha256d(hdr, 80, o);
  CHECK(rev(o, 32) == "000000000019d6689c085ae165831e934ff763ae46a2a6c172b3f1b60a8ce26f");

  // 3. Pemindaian nonce dengan midstate: genesis, nonce 0x7c2bac1d, diff 1 harus ketemu
  MnCtx c; memset(&c, 0xFF, sizeof(c));
  c.bestTop64 = ~0ULL;
  hdr[76] = hdr[77] = hdr[78] = hdr[79] = 0;
  mnCtxInit(&c, hdr, 1.0);
  uint32_t found = 0;
  CHECK(mnScan(&c, 0x7c2bac1dU - 1000, 2000, &found));
  CHECK(found == 0x7c2bac1dU);
  CHECK(!mnScan(&c, 0x7c2bac1dU - 1000, 1000, &found));   // sebelum nonce yg benar: tidak ada
  CHECK(mnBestDiff(c.bestTop64) >= 1.0);

  // 4. Stratum: blok 1 lewat notify palsu (coinbase dipecah acak)
  const char* cbtx = "01000000010000000000000000000000000000000000000000000000000000000000000000ffffffff0704ffff001d0104ffffffff0100f2052a0100000043410496b538e853519c726a2c91e61ec11600ae1390813a627c66fb8be7947be63c52da7589379515d4e0a604f8141781e62294721166bf621e73a82cbf2342c858eeac00000000";
  size_t L = strlen(cbtx);
  std::string c1(cbtx, 90), en1x(cbtx + 90, 8), en2x(cbtx + 98, 8), c2(cbtx + 106);
  CHECK(L == 90 + 8 + 8 + c2.size());
  std::string line = std::string("{\"id\":null,\"method\":\"mining.notify\",\"params\":[\"job42\","
    "\"0a8ce26f72b3f1b646a2a6c14ff763ae65831e939c085ae10019d66800000000\",\"") + c1 + "\",\"" + c2 +
    "\",[],\"00000001\",\"1d00ffff\",\"4966bc61\",true]}";
  MnJob job; memset(&job, 0, sizeof(job));
  CHECK(mnParseNotify(line.c_str(), &job));
  CHECK(strcmp(job.id, "job42") == 0);
  CHECK(job.version == 1 && job.nbits == 0x1d00ffff && job.ntime == 0x4966bc61 && job.clean && job.brn == 0);
  uint8_t en1[8], en2[8];
  mnHexDecode(en1x.c_str(), 8, en1, 8); mnHexDecode(en2x.c_str(), 8, en2, 8);
  uint8_t h2[80];
  CHECK(mnBuildHeader(&job, en1, 4, en2, 4, h2));
  CHECK(hex(h2, 76) == "010000006fe28c0ab6f1b372c1a6a246ae63f74f931e8365e15a089c68d6190000000000982051fd1e4ba744bbbe680e1fee14677ba1a3c3540bf7b1cdb606e857233e0e61bc6649ffff001d");
  MnCtx c2x; c2x.bestTop64 = ~0ULL;
  mnCtxInit(&c2x, h2, 1.0);
  found = 0;
  CHECK(mnScan(&c2x, 0x9962e301U - 50, 100, &found));
  CHECK(found == 0x9962e301U);

  // 5. Cabang merkle: root = H(root || cabang)
  MnJob j2 = job; j2.brn = 1; for (int i = 0; i < 32; i++) j2.br[0][i] = (uint8_t)i;
  uint8_t h3[80]; CHECK(mnBuildHeader(&j2, en1, 4, en2, 4, h3));
  uint8_t cat[64], r[32]; memcpy(cat, h2 + 36, 32); memcpy(cat + 32, j2.br[0], 32); mnSha256d(cat, 64, r);
  CHECK(memcmp(r, h3 + 36, 32) == 0);

  // 6. subscribe & difficulty
  uint8_t e1[8]; int e1n = 0, e2s = 0;
  CHECK(mnParseSubscribe("{\"id\":1,\"result\":[[[\"mining.set_difficulty\",\"a\"],[\"mining.notify\",\"b\"]],\"08000002\",4],\"error\":null}", e1, &e1n, &e2s));
  CHECK(e1n == 4 && e1[0] == 0x08 && e1[3] == 0x02 && e2s == 4);
  double d = 0;
  CHECK(mnParseDifficulty("{\"id\":null,\"method\":\"mining.set_difficulty\",\"params\":[0.0025]}", &d) && fabs(d - 0.0025) < 1e-12);
  CHECK(!mnParseDifficulty("{\"id\":null,\"method\":\"mining.notify\",\"params\":[1]}", &d));
  CHECK(mnMsgId("{\"id\":12,\"result\":true,\"error\":null}") == 12 && mnResultTrue("{\"id\":12,\"result\":true,\"error\":null}"));
  CHECK(!mnResultTrue("{\"id\":12,\"result\":null,\"error\":[23,\"Low difficulty\",null]}"));
  CHECK(mnMsgId("{\"id\":null,\"method\":\"x\"}") == -1);

  // 7. target
  uint8_t t[32]; mnTargetFromDiff(1.0, t);
  CHECK(hex(t, 32) == "00000000ffff0000000000000000000000000000000000000000000000000000");
  mnTargetFromDiff(2.0, t);
  CHECK(hex(t, 32) == "000000007fff8000000000000000000000000000000000000000000000000000");
  mnTargetFromDiff(1e-9, t);   // sangat mudah -> tetap valid (tidak crash)
  uint8_t gh[32]; mnSha256d(hdr, 80, gh);
  hdr[76] = 0x1d; hdr[77] = 0xac; hdr[78] = 0x2b; hdr[79] = 0x7c;
  mnSha256d(hdr, 80, gh);
  uint8_t be[32]; for (int i = 0; i < 32; i++) be[i] = gh[31 - i];
  CHECK(mnDiffOfHash(be) > 1.0 && mnDiffOfHash(be) < 1e4);

  // 8. alamat & format
  CHECK(mnAddrOk("1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa"));
  CHECK(mnAddrOk("bc1qar0srrr7xfkvy5l643lydnw9re59gtzzwf5mdq"));
  CHECK(!mnAddrOk("hello") && !mnAddrOk("0x1234567890123456789012345678901234567890"));
  char b[32]; mnFmtRate(42345.0, b, sizeof(b)); CHECK(strcmp(b, "42.3 KH/s") == 0);
  mnFmtDiff(1234567.0, b, sizeof(b)); CHECK(strcmp(b, "1.23M") == 0);

  // 9. Kecepatan (informasi)
  MnCtx cs; cs.bestTop64 = ~0ULL; mnCtxInit(&cs, hdr, 1e9);
  clock_t t0 = clock(); uint32_t f2; mnScan(&cs, 0, 2000000, &f2);
  double sec = (double)(clock() - t0) / CLOCKS_PER_SEC;
  printf("info: PC %.0f kH/s (bukan angka ESP32)\n", 2000000.0 / sec / 1000.0);


  // 10. SHA1 + Duino-Coin
  { uint8_t s1[20]; mnSha1Short((const uint8_t*)"abc", 3, s1);
    CHECK(hex(s1, 20) == "a9993e364706816aba3e25717850c26c9cd0d89d");
    MnDuco dj; uint32_t df = 0, fn = 0;
    CHECK(mnDucoParseJob("a1b2c3d4e5f60718293a4b5c6d7e8f9012345678,c17fd3dcdaf0ecfc05f3d469d846b9a68188e3d0,5000", &dj, &df) && df == 5000);
    CHECK(mnDucoScan(&dj, 0, 100000, &fn) && fn == 1234);
    CHECK(!mnDucoScan(&dj, 1235, 5000, &fn));                       // di luar jangkauan: tidak ketemu
    CHECK(mnDucoScan(&dj, 1000, 500, &fn) && fn == 1234);            // mulai di tengah
    MnDuco d2;
    CHECK(mnDucoParseJob("0123456789abcdef0123456789abcdef01234567,107c6fa6990db583a0a717b7d4ffbda9cc844651,7500\n", &d2, &df));
    CHECK(mnDucoScan(&d2, 0, 200000, &fn) && fn == 98765);
    CHECK(mnDucoParseJob("0123456789abcdef0123456789abcdef01234567,ce5171a04903ae0e69341a689496d1b6b5e376a0,7500", &d2, &df));
    CHECK(mnDucoScan(&d2, 99990, 100, &fn) && fn == 100000);         // melewati 99999 -> 100000 (digit bertambah)
    // MINER_DUCO_FAST_V1: SHA1 cepat == SHA1 referensi, acak, di semua batas digit (1..10 digit)
    { uint32_t seed = 12345; int bad = 0;
      const uint32_t st[] = {0, 7, 95, 990, 9995, 99990, 999990, 9999990, 99999990, 999999990};
      for (int t = 0; t < 2000; t++) {
        char last[41]; for (int i = 0; i < 40; i++) { seed = seed * 1103515245u + 12345u; last[i] = "0123456789abcdef"[(seed >> 16) & 15]; } last[40] = 0;
        seed = seed * 1103515245u + 12345u; uint32_t base = st[t % 10], non = base + (seed >> 16) % 50;
        char msg[64]; int ml = snprintf(msg, sizeof(msg), "%s%u", last, (unsigned)non);
        uint8_t hh[20]; mnSha1Short((const uint8_t*)msg, (size_t)ml, hh);
        std::string ln = std::string(last) + "," + hex(hh, 20) + ",100";
        MnDuco jr; uint32_t dr = 0, fr = 0;
        if (!mnDucoParseJob(ln.c_str(), &jr, &dr) || !mnDucoScan(&jr, base, 50, &fr) || fr != non) bad++;
      }
      CHECK(bad == 0);
    }
    CHECK(!mnDucoParseJob("zzzz", &d2, &df));
    CHECK(!mnDucoParseJob("BAD,Wrong mining key", &d2, &df));
    char jb[64]; long jv = 0;
    const char* gp = "{\"client\":\"213.29.28.253\",\"ip\":\"194.59.183.28\",\"name\":\"europe-node-2\",\"port\":4273,\"region\":\"EU\",\"success\":true}";
    CHECK(mnJsonStr(gp, "ip", jb, sizeof(jb)) && strcmp(jb, "194.59.183.28") == 0);
    CHECK(mnJsonInt(gp, "port", &jv) && jv == 4273);
    CHECK(!mnJsonStr(gp, "nokey", jb, sizeof(jb)));
    CHECK(mnDucoNameOk("accretion-labs") && !mnDucoNameOk("a b") && !mnDucoNameOk("x"));
  }

  if (fails) { printf("%d GAGAL\n", fails); return 1; }
  printf("OK: semua tes miner_core lulus\n");
  return 0;
}
