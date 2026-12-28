#pragma once
/* AGPU_LAPP_V1: tes aplikasi yang dirender penuh di Luckfox tiap frame (tanpa potret dari S3), tampilan bersih.
 * Gulir otomatis supaya angkanya adil; sentuh untuk menggeser sendiri. Dipakai sesudah gulir.h. */
#include "font6x11.h"
/* gl_lang (0 = English, 1 = Indonesia) dideklarasikan di app.c */
static void la_text(int x, int y, int sz, const char *s, int col, int ymin){
  for(int i = 0; s[i]; i++){
    if(s[i] < 32 || s[i] > 126) continue;
    const uint8_t *g = FONT6X11[s[i] - 32];
    for(int r = 0; r < 11; r++){ if(y + r*sz < ymin) continue; for(int k = 0; k < 6; k++) if(g[r] & (32 >> k)) rect2(x + (i*6 + k)*sz, y + r*sz, sz, sz, (uint8_t)col); }
  }
}
static void la_card(int x, int y, int w, int h, int r, int col, int ymin){
  for(int j = 0; j < h; j++){
    if(y + j < ymin || y + j >= 320) continue;
    const int e = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0;
    const int in = e ? r - (int)sqrtf((float)(r*r - e*e)) : 0;
    rect2(x + in, y + j, w - 2*in, 1, (uint8_t)col);
  }
}
/* 0..63 latar gradasi, lalu warna UI */
enum { LA_CARD = 64, LA_TEXT, LA_SUB, LA_BAR, LA_C0 };
static void la_palette(void){
  memset(pal, 0, sizeof pal);
  for(int i = 0; i < 64; i++){ const float c[3] = { 16.0f + i*0.5f, 24.0f + i*1.3f, 56.0f + i*2.0f }; pal[i] = rgb(c); }
  static const float U[10][3] = { {36,40,56}, {240,242,250}, {146,154,176}, {18,22,38}, {10,132,255}, {255,55,95}, {48,209,88}, {255,159,10}, {175,82,222}, {142,142,147} };
  for(int i = 0; i < 10; i++) pal[LA_CARD + i] = rgb(U[i]);
  pal[240] = 0; pal[241] = 0xFFFF;
}
static void la_draw(int off, unsigned fps){
  static const char *N[2][12] = {
    { "Display", "Pet", "Performance", "Wi-Fi", "Sensors & Screen", "System", "Brightness", "Language", "Rotation", "Wallpaper", "Backup", "About" },
    { "Tampilan", "Pet", "Kinerja", "Wi-Fi", "Sensor & Layar", "Sistem", "Kecerahan", "Bahasa", "Rotasi", "Wallpaper", "Cadangan", "Tentang" } };
  const int L = gl_lang ? 1 : 0, TOP = 44;
  for(int y = 0; y < 320; y++) memset(fb + y*480, y/5, 480);
  for(int i = 0; i < 12; i++){
    const int y = TOP + 6 + i*58 - off; if(y >= 320 || y + 50 <= TOP) continue;
    la_card(10, y, 460, 50, 14, LA_CARD, TOP);
    la_card(22, y + 11, 28, 28, 8, LA_C0 + i % 6, TOP);
    la_card(29, y + 18, 14, 14, 7, LA_TEXT, TOP);
    la_text(64, y + 14, 2, N[L][i], LA_TEXT, TOP);
    la_text(446, y + 14, 2, ">", LA_SUB, TOP);
  }
  rect2(0, 0, 480, TOP, LA_BAR);
  la_text(16, 10, 2, "<", LA_TEXT, 0);
  la_text(60, 10, 2, L ? "Pengaturan" : "Settings", LA_TEXT, 0);
  char s[16]; snprintf(s, sizeof s, "%u FPS", fps); la_text(372, 10, 2, s, LA_SUB, 0);
}
static int lapp_main(uint32_t hz, int gpio){
  const char *ppm = getenv("GULIR_PPM");
  W = 480; H = 320; la_palette();
  if(!ppm){
    if(vtx_open("/dev/spidev0.0", hz, gpio) < 0) return 1;
    sem_init(&s_free, 0, 2); sem_init(&s_full, 0, 0);
    pthread_t t; if(pthread_create(&t, NULL, tx_thread, NULL)) return 1;
  }
  vtx_hd_rle = 1;
  const float maxs = 12*58 + 8 - (320 - 44);
  float scroll = ppm && getenv("GULIR_Y") ? (float)atof(getenv("GULIR_Y")) : 0, vel = 0, dir = 1;
  int was = 0, lasty = 0; unsigned fps = 0, sent0 = 0; double rd = 0; unsigned rn = 0;
  double last = now_s(), rep = last, touched = 0; t_ok = last;
  for(int s = 0;; s ^= 1){
    if(!ppm){ sem_wait(&s_free); if(now_s() - t_ok > 8 || (vtx_buttons & BTN_QUIT)) return 0; }
    const double now = now_s(); float dt = (float)(now - last); last = now; if(dt > 0.1f) dt = 0.1f;
    const unsigned tc = __atomic_load_n(&gl_touch, __ATOMIC_RELAXED);
    const int down = tc >> 16 & 1, ty = tc & 0xFFFF;
    if(down){
      if(!was){ vel = 0; lasty = ty; }
      const int d = lasty - ty; lasty = ty; scroll += d; touched = now;
      if(dt > 0) vel = vel * 0.7f + (d / dt) * 0.3f;
    } else if(!ppm && now - touched > 3){ scroll += dir * 260 * dt; if(scroll >= maxs) dir = -1; if(scroll <= 0) dir = 1; vel = 0; }
    else { scroll += vel * dt; vel *= powf(0.04f, dt); }
    was = down;
    if(scroll < 0) scroll = 0;
    if(scroll > maxs) scroll = maxs;
    fb = out[s];
    { const double t0 = now_s(); la_draw((int)(scroll + 0.5f), fps); rd += now_s() - t0; rn++; }
    if(ppm){
      FILE *o = fopen(ppm, "wb"); if(!o) return 1;
      fprintf(o, "P6 480 320 255\n");
      for(int i = 0; i < 480 * 320; i++){ const uint16_t c = pal[fb[i]]; const unsigned char p[3] = { (unsigned char)((c>>11)*255/31), (unsigned char)(((c>>5)&63)*255/63), (unsigned char)((c&31)*255/31) }; fwrite(p, 1, 3, o); }
      fclose(o); return 0;
    }
    sem_post(&s_full);
    if(now - rep >= 1){
      const unsigned k = sent; fps = (unsigned)((k - sent0) / (now - rep) + 0.5); sent0 = k; rep = now;
      printf("app: %u fps  render=%.1f ms  S3 bongkar=%.1f tunggu=%.1f lcd=%.1f ms core=%u\n", fps, rd*1000/rn,
             gl_stat[0]/10.0, gl_stat[1]/10.0, gl_stat[2]/10.0, gl_stat[3] + 1); rd = 0; rn = 0; fflush(stdout);
    }
  }
}
