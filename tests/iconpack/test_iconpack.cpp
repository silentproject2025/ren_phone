// Uji iconpack_core.h di PC:  sh tests/iconpack/run.sh
#include "iconpack_core.h"
#include <vector>
#include <string>
static int g_fail = 0, g_n = 0;
#define CHECK(c) do { g_n++; if (!(c)) { g_fail++; printf("GAGAL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static std::vector<uint8_t> mk(const char* syms) {
  int n = (int)strlen(syms);
  std::vector<uint8_t> b = { 'N','Y','X','I', ICP_VER, ICP_SIDE, (uint8_t)(n & 255), (uint8_t)(n >> 8) };
  for (int i = 0; i < n; i++) { b.push_back((uint8_t)syms[i]); for (int k = 0; k < ICP_MASK_BYTES; k++) b.push_back((uint8_t)(syms[i] + k)); }
  return b;
}
static const char* SHA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

int main() {
  // ---- validate / find ----
  auto b = mk("kmp@");
  int cnt = 0;
  CHECK(iconpack::validate(b.data(), b.size(), &cnt) && cnt == 4);
  const uint8_t* m = iconpack::find(b.data(), cnt, 'p');
  CHECK(m && m[0] == 'p' && m[5] == (uint8_t)('p' + 5));
  CHECK(iconpack::find(b.data(), cnt, 'Z') == nullptr);
  CHECK(iconpack::find(nullptr, 0, 'p') == nullptr);
  auto bad = b; bad[0] = 'X';              CHECK(!iconpack::validate(bad.data(), bad.size(), &cnt));
  bad = b; bad[4] = 9;                     CHECK(!iconpack::validate(bad.data(), bad.size(), &cnt));
  bad = b; bad[5] = 24;                    CHECK(!iconpack::validate(bad.data(), bad.size(), &cnt));
  bad = b; bad.pop_back();                 CHECK(!iconpack::validate(bad.data(), bad.size(), &cnt));
  bad = b; bad.push_back(0);               CHECK(!iconpack::validate(bad.data(), bad.size(), &cnt));
  bad = b; bad[6] = 0; bad[7] = 0;         CHECK(!iconpack::validate(bad.data(), bad.size(), &cnt));
  auto dup = mk("kk");                     CHECK(!iconpack::validate(dup.data(), dup.size(), &cnt));
  auto sp = mk(" k");                      CHECK(!iconpack::validate(sp.data(), sp.size(), &cnt));
  CHECK(!iconpack::validate(b.data(), 3, &cnt));
  for (size_t cut = 0; cut < b.size(); cut += 97) CHECK(!iconpack::validate(b.data(), cut, &cnt));

  // ---- UI_ICONS_V1: simbol UI 0x80..0xFE ----
  { std::string u = "kp"; u += (char)UIC_WIFI_HI; u += (char)UIC_CHECK; u += (char)0xFE;
    auto bu = mk(u.c_str()); int c2 = 0;
    CHECK(iconpack::validate(bu.data(), bu.size(), &c2) && c2 == 5);
    const uint8_t* mu = iconpack::find(bu.data(), c2, (char)UIC_CHECK);
    CHECK(mu && mu[0] == (uint8_t)UIC_CHECK);
    CHECK(iconpack::find(bu.data(), c2, (char)UIC_PLAY) == nullptr);
    CHECK(iconpack::symOk(0x21) && iconpack::symOk(0x7E) && iconpack::symOk(0x80) && iconpack::symOk(0xFE));
    CHECK(!iconpack::symOk(0x20) && !iconpack::symOk(0x7F) && !iconpack::symOk(0xFF) && !iconpack::symOk(0x00));
    auto b7f = mk("k\x7F");   CHECK(!iconpack::validate(b7f.data(), b7f.size(), &c2));
    auto bff = mk("k\xFF");   CHECK(!iconpack::validate(bff.data(), bff.size(), &c2));
    // batas jumlah: 160 lolos, 161 ditolak (UIC dipakai sbg simbol sungguhan)
    std::vector<uint8_t> big = { 'N','Y','X','I', ICP_VER, ICP_SIDE, 160, 0 };
    for (int i = 0; i < 160; i++) { big.push_back((uint8_t)(i < 90 ? 0x21 + i : 0x80 + (i - 90))); big.resize(big.size() + ICP_MASK_BYTES, 7); }
    CHECK(iconpack::validate(big.data(), big.size(), &c2) && c2 == 160);
    CHECK(ICP_MAX_FILE == ICP_HDR + 160 * ICP_ENTRY_BYTES);
    big[6] = 161; CHECK(!iconpack::validate(big.data(), big.size(), &c2));
    // semua UIC_* unik (dibaca dari berkas header)
    FILE* hf = fopen("firmware/phone/iconpack_core.h", "r"); if (!hf) hf = fopen("../firmware/phone/iconpack_core.h", "r");
    if (hf) { char ln[256]; int seen[256] = {0}; int nd = 0;
      while (fgets(ln, sizeof ln, hf)) { unsigned v; if (sscanf(ln, "#define UIC_%*s 0x%x", &v) == 1) { nd++; CHECK(v >= 0x80 && v < 0xFF); CHECK(!seen[v & 255]); seen[v & 255] = 1; } }
      fclose(hf); CHECK(nd >= 50); }
  }

  // ---- parseIndex ----
  std::string j = std::string("{\"v\":1,\"packs\":[") +
    "{\"id\":\"tabler\",\"name\":\"Tabler\",\"license\":\"MIT\",\"style\":\"outline\",\"icons\":52,\"size\":26697,\"sha256\":\"" + SHA + "\",\"file\":\"tabler.icp\",\"extra\":{\"a\":[1,2]}},"
    "{\"id\":\"bad id\",\"name\":\"X\",\"sha256\":\"" + SHA + "\",\"size\":1000},"          // id tak sah
    "{\"id\":\"nosha\",\"name\":\"N\",\"size\":1000},"                                        // tanpa sha
    "{\"id\":\"tabler\",\"name\":\"Dup\",\"sha256\":\"" + SHA + "\",\"size\":1000},"          // ganda
    "{\"id\":\"lucide\",\"name\":\"Lucide\",\"sha256\":\"" + std::string(SHA).substr(0,63) + "G\",\"size\":1000},"
    "{\"id\":\"feather\",\"name\":\"Feather\",\"license\":\"MIT\",\"sha256\":\"ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef0123456789\",\"size\":9000}"
    "]}";
  iconpack::Pack out[ICP_MAX_PACKS]; int sk = 0;
  int n = iconpack::parseIndex(j.c_str(), j.size(), out, ICP_MAX_PACKS, &sk);
  CHECK(n == 2); CHECK(sk == 4);
  CHECK(!strcmp(out[0].id, "tabler") && out[0].icons == 52 && out[0].size == 26697 && !strcmp(out[0].file, "tabler.icp"));
  CHECK(!strcmp(out[1].id, "feather") && !strcmp(out[1].file, "feather.icp") && out[1].sha[0] == 'a');   // file diturunkan dari id, sha dikecilkan
  CHECK(iconpack::parseIndex("", 0, out, 4, &sk) == -1);
  CHECK(iconpack::parseIndex("[]", 2, out, 4, &sk) == -1);
  CHECK(iconpack::parseIndex("{\"v\":1}", 7, out, 4, &sk) == -1);
  CHECK(iconpack::parseIndex("{\"packs\":[]}", 12, out, 4, &sk) == 0);
  // maxN dihormati
  n = iconpack::parseIndex(j.c_str(), j.size(), out, 1, &sk); CHECK(n == 1);
  // fuzz: potong di setiap posisi + bit-flip -> tidak boleh crash (jalankan dgn ASan/UBSan)
  for (size_t cut = 0; cut <= j.size(); cut++) iconpack::parseIndex(j.c_str(), cut, out, ICP_MAX_PACKS, &sk);
  unsigned seed = 12345;
  for (int it = 0; it < 4000; it++) {
    std::string t = j; seed = seed * 1103515245u + 12345u;
    t[(seed >> 8) % t.size()] = (char)(seed >> 3);
    iconpack::parseIndex(t.c_str(), t.size(), out, ICP_MAX_PACKS, &sk);
  }
  printf("%d cek, %d gagal\n", g_n, g_fail);
  return g_fail ? 1 : 0;
}
