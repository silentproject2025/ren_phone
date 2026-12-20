// gen_exit.c -- meniru KELUAR GAME: proses berhenti tepat setelah STOP (mode 1) atau saat masih merekam tanpa STOP (mode 2), tanpa menunggu apa pun.
#include <assert.h>
#include <stdio.h>
#include <math.h>
#include "rec.h"
static uint8_t pix[VF_W * VF_H]; static uint16_t pal[256];
static void mk(int k) {
  for (int i = 0; i < 256; i++) pal[i] = (uint16_t)((i >> 3) << 11 | (i >> 2) << 5 | (i >> 3));
  memset(pix, 20, sizeof pix);
  for (int y = 60; y < 120; y++) for (int x = 0; x < 60; x++) pix[y * VF_W + (k * 3 + x) % (VF_W - 60)] = 200;
}
int main(int argc, char** argv) {
  const int mode = argc > 1 ? atoi(argv[1]) : 1;
  rec_ctl(4 | 16); usleep(150000); assert(rec_on); rec_ctl(16);
  int16_t pcm[1000]; double ph = 0;
  for (int k = 0; k < 120; k++) {
    mk(k); rec_frame(pix, pal);
    if (k % 3 == 0) { for (int i = 0; i < 1000; i++) { pcm[i] = (int16_t)(8000 * sin(ph)); ph += 2 * M_PI * 440 / 22050; } rec_audio(pcm, 1000, 2); }
    usleep(16000);
  }
  if (mode == 1 || mode == 4) { rec_ctl(4 | 16); usleep(30000); rec_ctl(16); }   // STOP lalu game langsung keluar
  if (mode == 4) sleep(6);                                            // game MASIH berjalan: MP4 harus sudah ada sebelum ini habis
  return 0;                                                          // keluar: tidak menunggu thread rec
}
