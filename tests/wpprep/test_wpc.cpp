// Tes format cache (wpblur_core.h, WPPIPE_V1) + salinan buram di berkas buatan wpprep.   Pakai: test_wpc [berkas.wp W H]
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "wpblur_core.h"
int main(int argc, char** argv) {
  char n[200];
  assert(wpcName("/wallpaper2.jpg", 480, 320, n, sizeof n) == 0 && !strcmp(n, "/.wpc/wallpaper2.jpg_480x320.wp"));
  assert(wpcName("/apps/theme/data/wallpaper1.jpg", 320, 480, n, sizeof n) == 0 && !strcmp(n, "/.wpc/apps_theme_data_wallpaper1.jpg_320x480.wp"));
  char tiny[12]; assert(wpcName("/wallpaper2.jpg", 480, 320, tiny, sizeof tiny) != 0);
  uint8_t h[WPC_HDR]; wpcPutHdr(h, 480, 320, 123456);
  const size_t sz = wpcFileSize(480, 320);
  assert(sz == 16 + 480 * 320 * 2 + wpbDimW(480) * wpbDimH(320) * 2);
  assert(wpcCheckHdr(h, 480, 320, 123456, sz) == 0 && wpcBlurMatches(h));
  assert(wpcCheckHdr(h, 480, 320, 123456, 16 + 480 * 320 * 2) == 0);     // tanpa salinan buram pun gambar boleh dipakai
  assert(wpcCheckHdr(h, 320, 480, 123456, sz) != 0);                     // layar lain
  assert(wpcCheckHdr(h, 480, 320, 123457, sz) != 0);                     // sumber berubah
  assert(wpcCheckHdr(h, 480, 320, 123456, sz - 1) != 0);                 // terpotong
  h[0] = 'X'; assert(wpcCheckHdr(h, 480, 320, 123456, sz) != 0);
  h[0] = 'R'; h[12]++; assert(wpcBlurMatches(h) == 0);
  if (argc == 4) {                                                       // salinan buram di berkas = hasil wpbDownscaleBE + wpbBlur pada gambarnya
    int W = atoi(argv[2]), H = atoi(argv[3]); FILE* f = fopen(argv[1], "rb"); assert(f);
    size_t tot = wpcFileSize(W, H); uint8_t* d = (uint8_t*)malloc(tot); assert(fread(d, 1, tot, f) == tot); fclose(f);
    int bw = wpbDimW(W), bh = wpbDimH(H); size_t bb = (size_t)bw * bh * 2;
    uint16_t* a = (uint16_t*)malloc(bb); uint16_t* b = (uint16_t*)malloc(bb); int32_t* s = (int32_t*)malloc(bw * 3 * 4);
    wpbDownscaleBE((const uint16_t*)(d + WPC_HDR), W, H, a); wpbBlur(a, b, bw, bh, WPB_RADIUS, WPB_PASSES, s);
    assert(memcmp(a, d + WPC_HDR + wpcImgBytes(W, H), bb) == 0);
    printf("  salinan buram di berkas sama dgn hitungan HP\n");
  }
  printf("LULUS test_wpc\n"); return 0;
}
