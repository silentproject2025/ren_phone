// Uji wallpaper_core.h di komputer:  g++ -std=c++11 -Wall -Wextra -I../../firmware/phone -o /tmp/t_wall test_wallcore.cpp && /tmp/t_wall <folder-keluaran>
// Folder keluaran dipakai check.py (membaca JPEG hasil encoder dengan PIL).
#include "wallpaper_core.h"
#include <assert.h>
#include <string>
#include <vector>

static int g_fail = 0, g_n = 0;
#define CHECK(c) do { g_n++; if (!(c)) { g_fail++; printf("GAGAL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

// Respons /search/photos berbentuk asli (dipersingkat): \u0026 utk '&', objek bersarang, null, larik tags, sponsorship
static const char* SEARCH_JSON =
"{\"total\":1234,\"total_pages\":124,\"results\":["
"{\"id\":\"AbC_123-x\",\"slug\":\"a-photo\",\"created_at\":\"2020-01-01T00:00:00Z\",\"width\":4000,\"height\":6000,"
"\"alt_description\":null,\"description\":\"na\\u00efve \\\"quoted\\\"\","
"\"urls\":{\"raw\":\"https://images.unsplash.com/photo-111-aaa?ixid=M3wx\\u0026ixlib=rb-4.1.0\",\"full\":\"https://images.unsplash.com/photo-111-aaa?q=85\\u0026fm=jpg\","
"\"regular\":\"x\",\"small\":\"x\",\"thumb\":\"x\"},"
"\"links\":{\"self\":\"x\",\"html\":\"x\",\"download\":\"x\",\"download_location\":\"https://api.unsplash.com/photos/AbC_123-x/download\"},"
"\"likes\":12,\"tags\":[{\"type\":\"search\",\"title\":\"mountain\"}],"
"\"sponsorship\":{\"impression_urls\":[],\"tagline\":\"t\",\"sponsor\":{\"id\":\"s1\",\"name\":\"WRONG SPONSOR\",\"links\":{\"self\":\"x\"}}},"
"\"user\":{\"id\":\"u1\",\"username\":\"jdoe\",\"name\":\"Jos\\u00e9 \\ud83d\\ude00 Doe\",\"links\":{\"self\":\"x\"},\"profile_image\":{\"small\":\"x\"}}},"
"{\"id\":\"Second2\",\"urls\":{\"raw\":\"https:\\/\\/images.unsplash.com\\/photo-222-bbb\"},\"user\":{\"name\":\"Ann\"}},"
"{\"id\":\"NoUrls\",\"user\":{\"name\":\"Skip me\"}},"
"{\"id\":\"Third3\",\"urls\":{\"raw\":\"https://images.unsplash.com/photo-333-ccc?ixid=Q\"},\"user\":{\"name\":\"Cy\"}}"
"]}";

// /photos/random?count=N : larik di akar
static const char* RANDOM_JSON =
"[{\"id\":\"R1\",\"urls\":{\"raw\":\"https://images.unsplash.com/photo-r1?ixid=1\"},\"user\":{\"name\":\"Rina\"}},"
"{\"id\":\"R2\",\"urls\":{\"raw\":\"https://images.unsplash.com/photo-r2?ixid=2\"},\"user\":{\"name\":\"Rudi\"}}]";

static void testQuery() {
  char o[64];
  CHECK(wlCleanQuery("  hello   world \n", o, sizeof(o)) == 11 && !strcmp(o, "hello world"));
  CHECK(wlCleanQuery("", o, sizeof(o)) == 0 && o[0] == 0);
  CHECK(wlCleanQuery("   ", o, sizeof(o)) == 0);
  CHECK(wlCleanQuery("caf\xC3\xA9", o, sizeof(o)) == 5 && !strcmp(o, "caf\xC3\xA9"));            // é utuh tidak dibuang
  std::string longq(100, 'a'); CHECK(wlCleanQuery(longq.c_str(), o, sizeof(o)) == WL_QUERY_LEN);
  // batas jatuh di tengah huruf 2-byte -> huruf dibuang utuh
  std::string cut(WL_QUERY_LEN - 1, 'a'); cut += "\xC3\xA9";
  int n = wlCleanQuery(cut.c_str(), o, sizeof(o)); CHECK(n == WL_QUERY_LEN - 1);
  char e[128]; wlUrlEncode("sunset beach & \xC3\xA9", e, sizeof(e));
  CHECK(!strcmp(e, "sunset%20beach%20%26%20%C3%A9"));
  wlUrlEncode("a-b_c.d~e", e, sizeof(e)); CHECK(!strcmp(e, "a-b_c.d~e"));
}

static void testUrls() {
  char u[400];
  wlPicsumUrl(u, sizeof(u), 480, 320, 42, 0); CHECK(!strcmp(u, "https://picsum.photos/480/320.jpg?random=42"));
  wlPicsumUrl(u, sizeof(u), 320, 480, 7, 1);  CHECK(!strcmp(u, "https://picsum.photos/320/480.jpg?random=7&grayscale"));
  wlPicsumUrl(u, sizeof(u), 480, 320, 7, 2);  CHECK(!strcmp(u, "https://picsum.photos/480/320.jpg?random=7&blur=2"));
  wlUnsplashApiUrl(u, sizeof(u), "red fox", 2, 10, true, "KEY-1_x");
  CHECK(!strcmp(u, "https://api.unsplash.com/search/photos?query=red%20fox&page=2&per_page=10&orientation=landscape&client_id=KEY-1_x"));
  wlUnsplashApiUrl(u, sizeof(u), "", 1, 10, false, "K");
  CHECK(!strcmp(u, "https://api.unsplash.com/photos/random?count=10&orientation=portrait&client_id=K"));
  wlUnsplashApiUrl(u, sizeof(u), "x", 0, 10, true, "K"); CHECK(strstr(u, "page=1&"));                // halaman minimal 1
  wlUnsplashImageUrl(u, sizeof(u), "https://images.unsplash.com/photo-1?ixid=A&ixlib=B", 480, 320, 0);
  CHECK(!strcmp(u, "https://images.unsplash.com/photo-1?ixid=A&ixlib=B&w=480&h=320&fit=crop&crop=entropy&fm=jpg&q=80"));
  wlUnsplashImageUrl(u, sizeof(u), "https://images.unsplash.com/photo-1", 320, 480, 1);
  CHECK(!strcmp(u, "https://images.unsplash.com/photo-1?w=320&h=480&fit=crop&crop=entropy&fm=jpg&q=80&sat=-100"));
  wlUnsplashImageUrl(u, sizeof(u), "https://x/p?a=b", 480, 320, 2); CHECK(strstr(u, "&blur=80"));
  wlUnsplashTrackUrl(u, sizeof(u), "AbC_123-x", "KEY"); CHECK(!strcmp(u, "https://api.unsplash.com/photos/AbC_123-x/download?client_id=KEY"));
}

static void testParse() {
  WlItem it[WL_MAX_ITEMS]; int tp = 0;
  int n = wlParseUnsplash(SEARCH_JSON, (int)strlen(SEARCH_JSON), it, WL_MAX_ITEMS, &tp);
  CHECK(n == 3); CHECK(tp == 124);
  CHECK(!strcmp(it[0].id, "AbC_123-x"));
  CHECK(!strcmp(it[0].raw, "https://images.unsplash.com/photo-111-aaa?ixid=M3wx&ixlib=rb-4.1.0"));      // \u0026 -> &
  CHECK(!strcmp(it[0].author, "Jos\xC3\xA9 \xF0\x9F\x98\x80 Doe"));                                       // \u00e9 + pasangan surrogat
  CHECK(strcmp(it[0].author, "WRONG SPONSOR") != 0);                                                      // sponsor tidak tertukar
  CHECK(!strcmp(it[1].id, "Second2") && !strcmp(it[1].raw, "https://images.unsplash.com/photo-222-bbb")); // \/ -> /
  CHECK(!strcmp(it[1].author, "Ann"));
  CHECK(!strcmp(it[2].id, "Third3") && !strcmp(it[2].author, "Cy"));                                      // foto tanpa urls dilewati

  n = wlParseUnsplash(RANDOM_JSON, (int)strlen(RANDOM_JSON), it, WL_MAX_ITEMS, &tp);
  CHECK(n == 2 && tp == -1); CHECK(!strcmp(it[0].id, "R1") && !strcmp(it[1].author, "Rudi"));

  n = wlParseUnsplash(SEARCH_JSON, (int)strlen(SEARCH_JSON), it, 2, nullptr); CHECK(n == 2);              // batas max
  // JSON terpotong di tengah foto ke-2: hanya foto 1 yang lengkap
  std::string tr(SEARCH_JSON); size_t cutAt = tr.find("\"Second2\"") + 20; tr.resize(cutAt);
  n = wlParseUnsplash(tr.c_str(), (int)tr.size(), it, WL_MAX_ITEMS, &tp); CHECK(n == 1 && !strcmp(it[0].id, "AbC_123-x"));
  const char* err = "{\"errors\":[\"OAuth error: The access token is invalid\"]}";
  CHECK(wlParseUnsplash(err, (int)strlen(err), it, WL_MAX_ITEMS, &tp) == 0);
  CHECK(wlParseUnsplash("Rate Limit Exceeded", 19, it, WL_MAX_ITEMS, &tp) == 0);
  CHECK(wlParseUnsplash("", 0, it, WL_MAX_ITEMS, &tp) == 0);
  const char* empty = "{\"total\":0,\"total_pages\":0,\"results\":[]}";
  CHECK(wlParseUnsplash(empty, (int)strlen(empty), it, WL_MAX_ITEMS, &tp) == 0 && tp == 0);
  // fuzz: potongan acak tidak boleh crash
  srand(7);
  for (int i = 0; i < 4000; i++) {
    std::string s(SEARCH_JSON); s.resize((size_t)(rand() % (int)s.size()));
    if (!s.empty() && (rand() & 1)) s[(size_t)rand() % s.size()] = (char)(rand() & 0xFF);
    wlParseUnsplash(s.c_str(), (int)s.size(), it, WL_MAX_ITEMS, &tp);
  }
  // string terlalu panjang dipotong aman
  std::string big = "{\"results\":[{\"id\":\"x\",\"urls\":{\"raw\":\"https://a/" + std::string(600, 'z') + "\"},\"user\":{\"name\":\"" + std::string(100, 'n') + "\"}}]}";
  n = wlParseUnsplash(big.c_str(), (int)big.size(), it, WL_MAX_ITEMS, &tp);
  CHECK(n == 1 && strlen(it[0].raw) == WL_RAW_LEN - 1 && strlen(it[0].author) == WL_AUTH_LEN - 1);
}

static void testCover() {
  // sumber 8x4, tujuan 8x4: identitas
  uint8_t src[8 * 4 * 3]; for (int i = 0; i < 8 * 4; i++) { src[i * 3] = (uint8_t)(i * 8); src[i * 3 + 1] = (uint8_t)(255 - i * 8); src[i * 3 + 2] = 40; }
  uint16_t row[16];
  wlCoverRow565(src, 8, 4, 8, 4, 2, row, false);
  for (int x = 0; x < 8; x++) { int i = 2 * 8 + x; CHECK(row[x] == wlRgb565(src[i * 3], src[i * 3 + 1], src[i * 3 + 2], false)); }
  // sumber 16x8 -> tujuan 8x4: rata-rata blok 2x2 (gambar rata satu warna tetap satu warna)
  uint8_t flat[16 * 8 * 3]; for (int i = 0; i < 16 * 8; i++) { flat[i * 3] = 200; flat[i * 3 + 1] = 100; flat[i * 3 + 2] = 50; }
  wlCoverRow565(flat, 16, 8, 8, 4, 1, row, false);
  for (int x = 0; x < 8; x++) CHECK(row[x] == wlRgb565(200, 100, 50, false));
  // sumber 100x100 -> tujuan 40x20: "cover" memotong atas-bawah. Baris 0 tujuan harus berasal dari bagian TENGAH sumber
  std::vector<uint8_t> tall(100 * 100 * 3);
  for (int y = 0; y < 100; y++) for (int x = 0; x < 100; x++) { uint8_t* p = &tall[((size_t)y * 100 + (size_t)x) * 3]; p[0] = (uint8_t)(y * 255 / 99); p[1] = 0; p[2] = 0; }
  wlCoverRow565(tall.data(), 100, 100, 40, 20, 0, row, false);
  // skala 0.4 -> tinggi 40, dipotong 10 di atas dan bawah -> jendela sumber y=25..75: baris 0 ~ y=26 (26%), baris 19 ~ y=73 (74%)
  int r0 = (row[0] >> 11) * 255 / 31; CHECK(r0 > 255 * 21 / 100 && r0 < 255 * 31 / 100);
  wlCoverRow565(tall.data(), 100, 100, 40, 20, 19, row, false);
  int r19 = (row[0] >> 11) * 255 / 31; CHECK(r19 > 255 * 69 / 100 && r19 < 255 * 79 / 100);
  // big-endian = tukar byte
  uint16_t a, b; wlCoverRow565(flat, 16, 8, 1, 1, 0, &a, false); wlCoverRow565(flat, 16, 8, 1, 1, 0, &b, true);
  CHECK(b == (uint16_t)((a >> 8) | (a << 8)));
  // diperbesar (sumber lebih kecil dari tujuan): tidak keluar batas
  wlCoverRow565(src, 8, 4, 16, 8, 7, row, false);
  // fuzz ukuran
  srand(3);
  for (int i = 0; i < 3000; i++) {
    int sw = 1 + rand() % 40, sh = 1 + rand() % 40, dw = 1 + rand() % 16, dh = 1 + rand() % 16;
    std::vector<uint8_t> s((size_t)sw * (size_t)sh * 3, 90); uint16_t o[16];
    for (int y = 0; y < dh; y++) wlCoverRow565(s.data(), sw, sh, dw, dh, y, o, false);
  }
}

static void testHuffTables() {
  uint16_t c[256]; uint8_t l[256];
  const uint8_t* bitsT[2] = { WL_AC_L_BITS, WL_AC_C_BITS };
  const uint8_t* valsT[2] = { WL_AC_L_VALS, WL_AC_C_VALS };
  for (int t = 0; t < 2; t++) {
    int sum = 0; for (int i = 0; i < 16; i++) sum += bitsT[t][i]; CHECK(sum == 162);
    memset(l, 0, sizeof(l)); wlBuildHuff(bitsT[t], valsT[t], c, l);
    int missing = 0;
    for (int run = 0; run < 16; run++) for (int sz = 1; sz <= 10; sz++) if (!l[(run << 4) | sz]) missing++;
    if (!l[0x00]) missing++;
    if (!l[0xF0]) missing++;
    CHECK(missing == 0);                                                  // 160 kombinasi + EOB + ZRL harus ada tepat sekali
    int distinct = 0; bool seen[256]; memset(seen, 0, sizeof(seen));
    for (int i = 0; i < 162; i++) if (!seen[valsT[t][i]]) { seen[valsT[t][i]] = true; distinct++; }
    CHECK(distinct == 162);
    // tidak ada kode semua-1 (dilarang JPEG)
    for (int s = 0; s < 256; s++) if (l[s] && c[s] == ((1u << l[s]) - 1u)) CHECK(false);
  }
  int sum = 0; for (int i = 0; i < 16; i++) sum += WL_DC_L_BITS[i]; CHECK(sum == 12);
  sum = 0; for (int i = 0; i < 16; i++) sum += WL_DC_C_BITS[i]; CHECK(sum == 12);
}

static void writeFile(const std::string& path, const uint8_t* d, size_t n) { FILE* f = fopen(path.c_str(), "wb"); assert(f); fwrite(d, 1, n, f); fclose(f); }

// gambar uji: gradasi + lingkaran + garis halus + noise, ukuran bebas
static std::vector<uint16_t> makeImage(int w, int h, uint32_t seed) {
  std::vector<uint16_t> px((size_t)w * (size_t)h); srand(seed);
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    int r = x * 255 / (w > 1 ? w - 1 : 1), g = y * 255 / (h > 1 ? h - 1 : 1), b = ((x / 16 + y / 16) & 1) ? 200 : 60;
    int dx = x - w / 2, dy = y - h / 2; if (dx * dx + dy * dy < (h / 3) * (h / 3)) { r = 240; g = 60; b = 30; }
    r += rand() % 9 - 4; g += rand() % 9 - 4; b += rand() % 9 - 4;
    r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
    px[(size_t)y * (size_t)w + (size_t)x] = wlRgb565(r, g, b, true);                       // big-endian seperti buffer sprite
  }
  return px;
}

static void testEncode(const std::string& dir) {
  struct { int w, h, q; const char* name; } cases[] = { {480, 320, 85, "e480x320"}, {320, 480, 80, "e320x480"}, {37, 21, 90, "e37x21"}, {8, 8, 90, "e8x8"}, {1, 1, 90, "e1x1"}, {321, 241, 75, "e321x241"} };
  for (auto& cs : cases) {
    std::vector<uint16_t> px = makeImage(cs.w, cs.h, 11);
    std::vector<uint8_t> out((size_t)cs.w * (size_t)cs.h * 3 + 2048);
    size_t n = wlJpegEncode565(px.data(), true, cs.w, cs.h, cs.q, out.data(), out.size());
    CHECK(n > 600 && n < out.size());
    CHECK(out[0] == 0xFF && out[1] == 0xD8 && out[n - 2] == 0xFF && out[n - 1] == 0xD9);
    writeFile(dir + "/" + cs.name + ".jpg", out.data(), n);
    writeFile(dir + "/" + cs.name + ".raw", (const uint8_t*)px.data(), px.size() * 2);      // referensi (RGB565 big-endian)
  }
  // buffer kekecilan -> 0, bukan menulis di luar batas
  std::vector<uint16_t> px = makeImage(64, 64, 5); uint8_t tiny[300];
  CHECK(wlJpegEncode565(px.data(), true, 64, 64, 85, tiny, sizeof(tiny)) == 0);
  CHECK(wlJpegEncode565(nullptr, true, 64, 64, 85, tiny, sizeof(tiny)) == 0);
  CHECK(wlJpegEncode565(px.data(), true, 0, 64, 85, tiny, sizeof(tiny)) == 0);
  // gambar hitam, putih, dan noise penuh tidak boleh rusak (kategori Huffman ekstrem)
  const char* names[3] = {"black", "white", "noise"};
  for (int k = 0; k < 3; k++) {
    std::vector<uint16_t> p((size_t)64 * 64); srand(99);
    for (auto& v : p) v = k == 0 ? 0 : k == 1 ? 0xFFFF : (uint16_t)(rand() & 0xFFFF);
    std::vector<uint8_t> out(64 * 64 * 6 + 2048);
    size_t n = wlJpegEncode565(p.data(), false, 64, 64, 95, out.data(), out.size());
    CHECK(n > 0);
    writeFile(dir + "/x_" + names[k] + ".jpg", out.data(), n);
    writeFile(dir + "/x_" + names[k] + ".raw", (const uint8_t*)p.data(), p.size() * 2);
  }
}

int main(int argc, char** argv) {
  std::string dir = argc > 1 ? argv[1] : "/tmp";
  testQuery(); testUrls(); testParse(); testCover(); testHuffTables(); testEncode(dir);
  printf("%d pemeriksaan, %d gagal\n", g_n, g_fail);
  return g_fail ? 1 : 0;
}
