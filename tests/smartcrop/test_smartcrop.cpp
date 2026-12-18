// SMARTCROP_V1: tes inti saliency (smartcrop_core.h) pada gambar sintetis.
#include <stdio.h>
#include <vector>
#include "smartcrop_core.h"
static int fails = 0;
#define CHECK(c, ...) do { if (c) printf("ok: " __VA_ARGS__); else { printf("GAGAL: " __VA_ARGS__); fails++; } printf("\n"); } while (0)

static std::vector<uint8_t> img(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
  std::vector<uint8_t> v((size_t)w * h * 3);
  for (size_t i = 0; i < (size_t)w * h; i++) { v[i*3] = r; v[i*3+1] = g; v[i*3+2] = b; }
  return v;
}
static void box(std::vector<uint8_t>& v, int w, int x0, int y0, int bw, int bh, uint8_t r, uint8_t g, uint8_t b) {
  for (int y = y0; y < y0 + bh; y++) for (int x = x0; x < x0 + bw; x++) { size_t i = ((size_t)y * w + x) * 3; v[i] = r; v[i+1] = g; v[i+2] = b; }
}
static bool contains(const ScCrop& c, int x, int y, int bw, int bh) {
  return c.x <= x && c.y <= y && c.x + c.s >= x + bw && c.y + c.s >= y + bh;
}
int main() {
  { // 1. landscape, subjek merah kecil di kanan
    int w = 800, h = 600; auto v = img(w, h, 90, 110, 90); box(v, w, 640, 220, 100, 100, 230, 30, 30);
    ScCrop c; bool f = scCompute(v.data(), w, w, h, &c);
    CHECK(f, "subjek kanan ditemukan"); CHECK(contains(c, 640, 220, 100, 100), "jendela memuat subjek kanan (x=%d y=%d s=%d)", c.x, c.y, c.s);
    CHECK(c.x > (w - 600) / 2, "jendela bergeser ke kanan dari tengah"); CHECK(c.s >= 600 * SC_MINSIDE_PCT / 100 && c.s <= 600, "ukuran dalam batas (%d)", c.s);
    CHECK(c.x >= 0 && c.y >= 0 && c.x + c.s <= w && c.y + c.s <= h, "jendela di dalam gambar"); CHECK((c.x & 1) == 0 && (c.y & 1) == 0 && (c.s & 1) == 0, "genap (aman untuk RGA)");
  }
  { // 2. landscape, subjek di kiri
    int w = 800, h = 600; auto v = img(w, h, 120, 120, 130); box(v, w, 40, 200, 110, 110, 20, 40, 220);
    ScCrop c; scCompute(v.data(), w, w, h, &c); CHECK(contains(c, 40, 200, 110, 110), "subjek kiri termuat (x=%d s=%d)", c.x, c.s);
  }
  { // 3. portrait, subjek di bawah
    int w = 600, h = 900; auto v = img(w, h, 100, 100, 100); box(v, w, 250, 700, 120, 120, 240, 200, 20);
    ScCrop c; scCompute(v.data(), w, w, h, &c); CHECK(contains(c, 250, 700, 120, 120), "subjek bawah (portrait) termuat (y=%d s=%d)", c.y, c.s);
    CHECK(c.y > (h - 600) / 2, "jendela turun dari tengah");
  }
  { // 4. foto rata -> tengah persis
    int w = 640, h = 480; auto v = img(w, h, 128, 128, 128); ScCrop c; bool f = scCompute(v.data(), w, w, h, &c);
    CHECK(!f && c.s == 480 && c.x == 80 && c.y == 0, "foto rata tetap crop tengah");
  }
  { // 5. subjek besar di tengah -> tetap besar, tidak ngawur
    int w = 640, h = 480; auto v = img(w, h, 60, 60, 60); box(v, w, 160, 80, 320, 320, 220, 220, 220);
    ScCrop c; scCompute(v.data(), w, w, h, &c); CHECK(contains(c, 160, 80, 320, 320) || c.s >= 400, "subjek besar tidak terpotong parah (s=%d)", c.s);
  }
  { // 6. gambar persegi / kecil tidak crash
    int w = 300, h = 300; auto v = img(w, h, 50, 80, 50); box(v, w, 200, 50, 50, 50, 250, 250, 0);
    ScCrop c; scCompute(v.data(), w, w, h, &c); CHECK(c.x >= 0 && c.x + c.s <= w && c.s >= 180, "persegi aman (s=%d)", c.s);
    auto t = img(10, 10, 1, 2, 3); ScCrop d; bool f = scCompute(t.data(), 10, 10, 10, &d); CHECK(!f && d.s == 10, "gambar sangat kecil -> tengah");
  }
  { // 7. deterministik + stride lebih lebar dari lebar
    int w = 800, h = 600; auto v = img(w, h, 90, 110, 90); box(v, w, 600, 100, 80, 80, 230, 30, 30);
    ScCrop a, b; scCompute(v.data(), w, w, h, &a); scCompute(v.data(), w, w, h, &b);
    CHECK(a.x == b.x && a.y == b.y && a.s == b.s, "deterministik");
    int st = 832; std::vector<uint8_t> p((size_t)st * h * 3, 90); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { size_t i = ((size_t)y*st+x)*3, j = ((size_t)y*w+x)*3; p[i]=v[j]; p[i+1]=v[j+1]; p[i+2]=v[j+2]; }
    ScCrop c; scCompute(p.data(), st, w, h, &c); CHECK(c.x == a.x && c.y == a.y && c.s == a.s, "hasil sama dengan stride lebar");
  }
  { uint8_t fc[SC_FC_LEN]; ScCrop c = { 0, 0, 100, 77, 200, 85 }; scPutFc(fc, &c); int fx, fy, fs;
    CHECK(scGetFc(fc, &fx, &fy, &fs) && fx == 77 && fy == 200 && fs == 85, "format .fc bolak-balik"); fc[0] = 'X'; CHECK(!scGetFc(fc, &fx, &fy, &fs), "magic salah ditolak"); }
  { // 9. SMARTCROP_EDIT_V1: kotak potong editor (scBox) mengikuti subjek untuk tiap rasio
    const int w = 800, h = 600; auto v = img(w, h, 90, 110, 90); box(v, w, 640, 220, 100, 100, 230, 30, 30);
    const int sw = 192, sh = 144; std::vector<uint8_t> sm((size_t)sw * sh * 3);                        // peta kecil seperti di HP
    for (int y = 0; y < sh; y++) for (int x = 0; x < sw; x++) for (int k = 0; k < 3; k++) sm[((size_t)y * sw + x) * 3 + k] = v[((size_t)(y * h / sh) * w + x * w / sw) * 3 + k];
    ScCrop c; bool f = scCompute(sm.data(), sw, sw, sh, &c); CHECK(f, "subjek ditemukan di peta kecil");
    const float R[4] = { 1.0f, 4.0f / 3, 16.0f / 9, 480.0f / 320 };
    for (int i = 0; i < 4; i++) {
      int b[4]; scBox(&c, sw, sh, w, h, R[i], 60, b);
      const float bw = (b[2] - b[0]) * w / 1000.0f, bh = (b[3] - b[1]) * h / 1000.0f;
      CHECK(b[0] >= 0 && b[1] >= 0 && b[2] <= 1000 && b[3] <= 1000 && b[2] - b[0] >= 60 && b[3] - b[1] >= 60, "rasio %d: kotak di dalam gambar (%d,%d,%d,%d)", i, b[0], b[1], b[2], b[3]);
      CHECK(fabsf(bw / bh - R[i]) < 0.04f * R[i], "rasio %d: rasio terjaga (%.3f vs %.3f)", i, bw / bh, R[i]);
      CHECK(b[0] * w / 1000 <= 640 && b[2] * w / 1000 >= 740 && b[1] * h / 1000 <= 220 && b[3] * h / 1000 >= 320, "rasio %d: kotak memuat subjek", i);
    }
    int b[4]; scBox(&c, sw, sh, w, h, 1.0f, 60, b); CHECK(b[0] > 1000 - b[2] , "kotak persegi condong ke kanan (subjek di kanan)");
    int t[4]; ScCrop z; scCenter(100, 80, &z); scBox(&z, 100, 80, 1000, 800, 16.0f / 9, 60, t); CHECK(t[0] == 0 && t[2] == 1000, "tengah + 16:9 -> selebar gambar");
  }
  printf(fails ? "ADA YANG GAGAL\n" : "SEMUA OK\n"); return fails ? 1 : 0;
}
