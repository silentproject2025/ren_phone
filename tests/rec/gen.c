// gen.c -- uji rec.h tanpa perangkat: panggil rec_ctl/rec_frame/rec_audio seperti vtx.h, lalu periksa berkas yang dihasilkan.
#include <assert.h>
#include <stdio.h>
#include <math.h>
#include "rec.h"
static uint8_t pix[VF_W * VF_H]; static uint16_t pal[256];
static void mk(int k) {                                  // kotak bergerak + palet berubah di tengah
  for (int i = 0; i < 256; i++) pal[i] = (uint16_t)(k < 90 ? ((i >> 3) << 11 | (i >> 2) << 5 | (i >> 3)) : (((255 - i) >> 3) << 11 | (i >> 2) << 5 | (i >> 3)));
  memset(pix, 20, sizeof pix);
  for (int y = 60; y < 120; y++) for (int x = 0; x < 60; x++) pix[y * VF_W + (k * 3 + x) % (VF_W - 60) + 0] = 200;   // kotak merah/terang
  for (int y = 0; y < 20; y++) for (int x = 0; x < VF_W; x++) pix[y * VF_W + x] = (uint8_t)(x * 255 / VF_W);
}
int main(void) {
  rec_ctl(0);                                            // belum apa-apa
  rec_ctl(4 | 16);                                       // mulai rekam, HP menukar R/B
  usleep(150000); assert(rec_on);
  rec_ctl(16);                                           // denyut lepas
  int16_t pcm[1000]; double ph = 0;
  for (int k = 0; k < 180; k++) {                        // ~3 dtk pada ~60 fps
    mk(k); rec_frame(pix, pal);
    if (k % 3 == 0) { for (int i = 0; i < 1000; i++) { pcm[i] = (int16_t)(8000 * sin(ph)); ph += 2 * M_PI * 440 / 22050; } rec_audio(pcm, 1000, 2); }
    usleep(16000);
    if (k == 100) { rec_ctl(8 | 16); usleep(30000); rec_ctl(16); mk(k); rec_frame(pix, pal); }   // screenshot di tengah rekaman
  }
  rec_ctl(4 | 16); usleep(30000); rec_ctl(16); usleep(400000); assert(!rec_on);
  for (int i = 0; i < 500 && __atomic_load_n(&rec_lv_run, __ATOMIC_ACQUIRE); i++) usleep(20000);   // REC_LIVE_V1: tunggu encode live selesai (game sungguhan tetap jalan)
  printf("flags merekam=%d foto=%d\n", rec_flags() & 2, rec_flags() & 4);
  return 0;
}
