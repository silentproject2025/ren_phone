// Uji wpblur_core.h (WP_BLUR_V1): downscale, box blur (H/V), pencampuran warna, komposisi potongan baris.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "wpblur_core.h"

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } } while (0)

static uint16_t rgb(int r, int g, int b) { return (uint16_t)(((r & 31) << 11) | ((g & 63) << 5) | (b & 31)); }

int main() {
  // 1) wpbMix: a5=0 -> b, a5=32 -> warna, tengah ~ rata-rata; tidak ada kanal yg meluap
  {
    uint16_t b = rgb(10, 20, 30), c = rgb(30, 60, 2);
    CHECK(wpbMix(b, wpbSpread(c), 0) == b, "mix a5=0");
    CHECK(wpbMix(b, wpbSpread(c), 32) == c, "mix a5=32");
    uint16_t m = wpbMix(b, wpbSpread(c), 16);
    CHECK(((m >> 11) & 31) == 20 && ((m >> 5) & 63) == 40 && (m & 31) == 16, "mix a5=16 rata-rata");
    for (int i = 0; i < 20000; i++) {
      uint16_t x = (uint16_t)(rand() & 0xFFFF), y = (uint16_t)(rand() & 0xFFFF); uint32_t a = (uint32_t)(rand() % 40);
      uint16_t o = wpbMix(x, wpbSpread(y), a);
      int rx = (x >> 11) & 31, ry = (y >> 11) & 31, ro = (o >> 11) & 31;
      int lo = rx < ry ? rx : ry, hi = rx > ry ? rx : ry;
      CHECK(ro >= lo && ro <= hi, "mix kanal merah di antara dua warna");
    }
  }
  // 2) downscale: blok seragam tetap sama, layar ganjil tidak keluar batas
  {
    const int sw = 7, sh = 5; uint16_t src[sw * sh];
    for (int i = 0; i < sw * sh; i++) src[i] = wpbSwap(rgb(8, 16, 24));
    int bw = wpbDimW(sw), bh = wpbDimH(sh); uint16_t dst[16 * 16];
    wpbDownscaleBE(src, sw, sh, dst);
    bool ok = true; for (int i = 0; i < bw * bh; i++) ok = ok && dst[i] == rgb(8, 16, 24);
    CHECK(ok, "downscale warna seragam");
    CHECK(bw == (7 + WPB_DIV - 1) / WPB_DIV, "dim lebar");
  }
  // 3) blur: gambar rata tetap rata; garis tajam melebar & energi (jumlah) terjaga; hasil akhir ada di buffer a
  {
    const int w = 64, h = 48; static uint16_t a[w * h], b[w * h]; static int32_t sums[3 * w];
    for (int i = 0; i < w * h; i++) a[i] = rgb(12, 24, 12);
    wpbBlur(a, b, w, h, 4, 3, sums);
    bool flat = true; for (int i = 0; i < w * h; i++) flat = flat && a[i] == rgb(12, 24, 12);
    CHECK(flat, "blur gambar rata tetap rata");

    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) a[y * w + x] = (x >= 30 && x < 34) ? rgb(31, 63, 31) : 0;
    long before = 0; for (int i = 0; i < w * h; i++) before += (a[i] >> 11) & 31;
    wpbBlur(a, b, w, h, 4, 3, sums);
    long after = 0; for (int i = 0; i < w * h; i++) after += (a[i] >> 11) & 31;
    CHECK(labs(after - before) < before / 20, "blur menjaga total energi (<5% selisih)");
    int peak = (a[24 * w + 32] >> 11) & 31, far = (a[24 * w + 2] >> 11) & 31, side = (a[24 * w + 27] >> 11) & 31;
    CHECK(peak < 31, "puncak garis turun");
    CHECK(side > far, "tepi garis jadi lebih terang dari area jauh (melebar)");
    CHECK(peak > side, "profil masih mulus: puncak > sisi");
    // kolom 1 baris ke-0 vs ke-47: tepi atas/bawah tidak gelap sendiri (pengulangan tepi, bukan nol)
    for (int i = 0; i < w * h; i++) a[i] = rgb(20, 40, 20);
    wpbBlur(a, b, w, h, 4, 3, sums);
    CHECK(a[0] == rgb(20, 40, 20) && a[w * h - 1] == rgb(20, 40, 20), "tepi tidak menggelap");
  }
  // 4) blur 1 piksel tinggi / radius 0 tidak crash
  {
    static uint16_t a[8], b[8]; static int32_t sums[24];
    for (int i = 0; i < 8; i++) a[i] = rgb(i, i * 2, i);
    wpbBlur(a, b, 8, 1, 3, 2, sums);
    wpbBlur(a, b, 8, 1, 0, 2, sums);
  }
  // 5) wpbAt jepit tepi; wpbComposeSpan: a5=0 -> salin (big-endian), potongan di luar layar tidak keluar buffer
  {
    const int bw = 4, bh = 3; uint16_t blur[bw * bh];
    for (int i = 0; i < bw * bh; i++) blur[i] = rgb(i, i, i);
    CHECK(wpbAt(blur, bw, bh, -5, -5) == blur[0], "wpbAt jepit kiri-atas");
    CHECK(wpbAt(blur, bw, bh, 9999, 9999) == blur[bw * bh - 1], "wpbAt jepit kanan-bawah");
    uint16_t out[10];
    wpbComposeSpan(blur, bw, bh, 2, 2, 10, wpbSpread(0), 0, out);
    bool ok = true;
    for (int i = 0; i < 10; i++) ok = ok && out[i] == wpbSwap(wpbAt(blur, bw, bh, 2 + i, 2));
    CHECK(ok, "compose a5=0 = salinan big-endian");
    wpbComposeSpan(blur, bw, bh, 0, 0, 10, wpbSpread(rgb(31, 63, 31)), 32, out);
    CHECK(out[3] == wpbSwap(rgb(31, 63, 31)), "compose a5=32 = warna penuh");
  }
  // 6) ukuran layar nyata 320x480 dan 480x320
  CHECK(wpbBytes(320, 480) == (size_t)160 * 240 * 2 && wpbBytes(480, 320) == (size_t)240 * 160 * 2, "ukuran bake 1/2 res");
  CHECK(wpbDimW(480) <= WPB_MAX_W, "lebar muat di penampung");

  if (fails) { printf("%d GAGAL\n", fails); return 1; }
  printf("wpblur_core: semua lulus\n");
  return 0;
}
