// Tes WPPAL_V1 (firmware/phone/wppal_core.h): palet, berkas .wpx, peran warna.
// Pakai: test_wppal                      (tes logika murni)
//        test_wppal <berkas.wpx> W H     (periksa berkas nyata buatan wpprep; ukuran sumber tak diperiksa)
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <vector>
#include "wppal_core.h"

static uint16_t rgb(int r, int g, int b) { return wppalPack565(r, g, b); }
static float hueOf(uint16_t c) { float h, s, v; accRgb565ToHsv(c, h, s, v); return h; }

int main(int argc, char** argv) {
  if (argc == 4) {
    FILE* f = fopen(argv[1], "rb"); assert(f);
    std::vector<uint8_t> d; uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n); fclose(f);
    int W = atoi(argv[2]), H = atoi(argv[3]);
    assert(d.size() >= WPX_HDR);
    uint32_t src = wpxGet32(d.data() + 8);
    assert(wpxCheckHdr(d.data(), W, H, src, d.size()) == 0);
    assert(wpxBlurUsable(d.data()));
    WpPal p; assert(wppalParse(d.data(), &p));
    int wsum = 0; for (int i = 0; i < p.n; i++) wsum += p.e[i].w;
    assert(wsum >= 240 && wsum <= 270);                         // bobot ~ 255
    for (int i = 1; i < p.n; i++) assert(p.e[i - 1].w >= p.e[i].w);
    printf("wpx nyata OK: %d warna, luma %d, %s, %zu byte\n", p.n, p.luma, p.light ? "terang" : "gelap", d.size());
    return 0;
  }
  // 1) dua warna: kiri merah, kanan biru -> 2 klaster, bobot ~ sama
  { const int W = 120, H = 80; std::vector<uint16_t> im((size_t)W * H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) im[(size_t)y * W + x] = x < W / 2 ? rgb(220, 30, 30) : rgb(30, 60, 220);
    WpPal p; wppalCompute(im.data(), W, H, &p);
    assert(p.n == 2); assert(p.e[0].w > 100 && p.e[1].w > 100);
    float h0 = hueOf(p.e[0].c), h1 = hueOf(p.e[1].c);
    assert((h0 < 20 || h0 > 340 || (h0 > 200 && h0 < 240)) && (h1 < 20 || h1 > 340 || (h1 > 200 && h1 < 240)));
    uint16_t a, b2, t;
    assert(wppalRoles(p, false, &a, &b2, &t));
    assert(wppalHueDist(hueOf(a), hueOf(b2)) > 60.0f);           // aksen & aksen2 beda hue (merah vs biru)
    assert(accLuma565(a) <= 170 && accLuma565(b2) <= 170);       // tetap terbaca dgn teks putih
    printf("ok 1: dua warna -> aksen hue %.0f / %.0f\n", hueOf(a), hueOf(b2)); }
  // 2) wallpaper abu-abu -> tidak ada peran (aksen tema dipertahankan)
  { const int W = 100, H = 60; std::vector<uint16_t> im((size_t)W * H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { int v = 40 + (x * 150) / W; im[(size_t)y * W + x] = rgb(v, v, v); }
    WpPal p; wppalCompute(im.data(), W, H, &p); uint16_t a, b2, t;
    assert(p.n >= 1); assert(!wppalRoles(p, false, &a, &b2, &t)); printf("ok 2: abu-abu -> tanpa peran\n"); }
  // 3) tint dijaga: wallpaper cerah di tema gelap tidak mengangkat kartu terlalu terang, dan sebaliknya
  { const int W = 90, H = 60; std::vector<uint16_t> im((size_t)W * H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) im[(size_t)y * W + x] = x < 60 ? rgb(250, 240, 120) : rgb(240, 120, 40);
    WpPal p; wppalCompute(im.data(), W, H, &p); uint16_t a, b2, t;
    assert(wppalRoles(p, false, &a, &b2, &t)); assert(accLuma565(t) <= 100);
    assert(wppalRoles(p, true, &a, &b2, &t)); assert(accLuma565(t) >= 180);
    printf("ok 3: tint terjaga\n"); }
  // 4) gelap pekat dgn satu titik warna kecil (<3%): tidak jadi aksen
  { const int W = 100, H = 100; std::vector<uint16_t> im((size_t)W * H, rgb(10, 10, 14));
    for (int y = 0; y < 2; y++) for (int x = 0; x < 100; x++) im[(size_t)y * W + x] = rgb(255, 0, 0);
    WpPal p; wppalCompute(im.data(), W, H, &p); uint16_t a, b2, t;
    assert(!wppalRoles(p, false, &a, &b2, &t)); printf("ok 4: warna kecil diabaikan\n"); }
  // 5) deterministik
  { const int W = 64, H = 64; std::vector<uint16_t> im((size_t)W * H); srand(7);
    for (auto& v : im) v = (uint16_t)(rand() & 0xFFFF);
    WpPal p1, p2; wppalCompute(im.data(), W, H, &p1); wppalCompute(im.data(), W, H, &p2);
    assert(memcmp(&p1, &p2, sizeof p1) == 0 && p1.n >= 1 && p1.n <= WPX_PAL_N); printf("ok 5: deterministik\n"); }
  // 6) berkas: header bolak-balik + semua kegagalan terdeteksi
  { WpPal p; memset(&p, 0, sizeof p); p.n = 3; p.light = true; p.luma = 200; p.e[0] = { 0xF800, 150 }; p.e[1] = { 0x07E0, 70 }; p.e[2] = { 0x001F, 35 };
    uint8_t h[WPX_HDR]; wpxPutHdr(h, 480, 320, 12345, &p, 1);
    const size_t fs = wpxFileSize(480, 320, 1);
    assert(fs == WPX_HDR + 240u * 160u * 2u);
    assert(wpxCheckHdr(h, 480, 320, 12345, fs) == 0 && wpxBlurUsable(h));
    assert(wpxCheckHdr(h, 320, 480, 12345, fs) == 2);           // layar lain
    assert(wpxCheckHdr(h, 480, 320, 12346, fs) == 3);           // sumber berubah
    assert(wpxCheckHdr(h, 480, 320, 12345, fs - 2) == 6);       // terpotong
    uint8_t bad[WPX_HDR]; memcpy(bad, h, sizeof bad); bad[0] = 'X'; assert(wpxCheckHdr(bad, 480, 320, 12345, fs) == 1);
    memcpy(bad, h, sizeof bad); bad[15] = 99; assert(wpxCheckHdr(bad, 480, 320, 12345, fs) == 4);
    memcpy(bad, h, sizeof bad); bad[16] = 9; assert(wpxCheckHdr(bad, 480, 320, 12345, fs) == 5);
    memcpy(bad, h, sizeof bad); bad[13] = WPX_CC_RADIUS + 1; assert(!wpxBlurUsable(bad));   // radius beda -> salinan tak dipakai
    WpPal q; assert(wppalParse(h, &q) && q.n == 3 && q.light && q.luma == 200 && q.e[0].c == 0xF800 && q.e[2].w == 35);
    memcpy(bad, h, sizeof bad); bad[16] = 0; assert(!wppalParse(bad, &q));
    char nm[64]; assert(wpxName("/.wpc/wallpaper.jpg_480x320.wp", nm, sizeof nm) == 0 && strcmp(nm, "/.wpc/wallpaper.jpg_480x320.wpx") == 0);
    assert(wpxName("/.wpc/wallpaper.jpg_480x320.wp", nm, 10) != 0);
    printf("ok 6: format berkas\n"); }
  printf("SEMUA OK\n");
  return 0;
}
