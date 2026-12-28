#pragma once
/* AGPU_GULIR_V1: S3 memotret Setting asli ke .update/setting.scr; di sini gambarnya hanya digeser.
 * Berkas: "SCR1", u16 w, atas, bawah, tinggiIsi; lalu latar 480x320 dan isi 480xtinggi, RGB565 big-endian.
 * Piksel isi 0xF81F = tembus. */
#include <stdio.h>
#include <unistd.h>
#define GL_KEY 0xF81F
static unsigned gl_touch;   /* bit 16 = jari menempel, 0..15 = y (0..319) */
typedef struct { int r0, r1, g0, g1, b0, b1; unsigned n; } GlBox;
static unsigned gl_hist[32768];
static void gl_shrink(GlBox *x){
  GlBox t = { 31, 0, 31, 0, 31, 0, 0 };
  for(int r = x->r0; r <= x->r1; r++) for(int g = x->g0; g <= x->g1; g++) for(int b = x->b0; b <= x->b1; b++){
    const unsigned n = gl_hist[r << 10 | g << 5 | b]; if(!n) continue;
    if(r < t.r0) t.r0 = r; if(r > t.r1) t.r1 = r; if(g < t.g0) t.g0 = g; if(g > t.g1) t.g1 = g; if(b < t.b0) t.b0 = b; if(b > t.b1) t.b1 = b; t.n += n;
  }
  *x = t;
}
#define GL15(c) ((((c) >> 1) & 0x7FE0) | ((c) & 31))
/* median cut 254 warna; 240 = hitam dan 241 = putih dipakai angka FPS */
static void gl_palette(const uint16_t *px, size_t n, uint8_t *map){
  memset(gl_hist, 0, sizeof gl_hist);
  for(size_t i = 0; i < n; i++) if(px[i] != GL_KEY) gl_hist[GL15(px[i])]++;
  GlBox bx[254]; int nb = 1; bx[0] = (GlBox){ 0, 31, 0, 31, 0, 31, 0 }; gl_shrink(&bx[0]);
  while(nb < 254){
    int best = -1; double score = 0;
    for(int i = 0; i < nb; i++){
      int d = bx[i].r1 - bx[i].r0; if(bx[i].g1 - bx[i].g0 > d) d = bx[i].g1 - bx[i].g0; if(bx[i].b1 - bx[i].b0 > d) d = bx[i].b1 - bx[i].b0;
      if(d > 0 && (double)d * d * bx[i].n > score){ score = (double)d * d * bx[i].n; best = i; }
    }
    if(best < 0) break;
    GlBox a = bx[best], b = a;
    const int dr = a.r1 - a.r0, dg = a.g1 - a.g0, db = a.b1 - a.b0, axis = dr >= dg && dr >= db ? 0 : dg >= db ? 1 : 2;
    int *lo = axis == 0 ? &a.r0 : axis == 1 ? &a.g0 : &a.b0, *hi = lo + 1;
    unsigned sum = 0; int cut = *lo;
    for(; cut < *hi; cut++){
      GlBox s = a; int *sl = axis == 0 ? &s.r0 : axis == 1 ? &s.g0 : &s.b0; sl[0] = sl[1] = cut; gl_shrink(&s);
      sum += s.n; if(sum >= a.n / 2) break;
    }
    if(cut >= *hi) cut = *hi - 1;
    (axis == 0 ? &b.r0 : axis == 1 ? &b.g0 : &b.b0)[0] = cut + 1; *hi = cut;
    gl_shrink(&a); gl_shrink(&b); bx[best] = a; bx[nb++] = b;
  }
  memset(pal, 0, sizeof pal); pal[241] = 0xFFFF;
  for(int i = 0; i < nb; i++){
    double r = 0, g = 0, b = 0; const int slot = i < 240 ? i : i + 2;
    for(int x = bx[i].r0; x <= bx[i].r1; x++) for(int y = bx[i].g0; y <= bx[i].g1; y++) for(int z = bx[i].b0; z <= bx[i].b1; z++){
      const double w = gl_hist[x << 10 | y << 5 | z]; r += w * x; g += w * y; b += w * z;
      map[x << 10 | y << 5 | z] = (uint8_t)slot;
    }
    const double k = bx[i].n ? 1.0 / bx[i].n : 0;
    pal[slot] = (uint16_t)((int)(r*k + .5) << 11 | ((int)(g*k + .5) * 2) << 5 | (int)(b*k + .5));
  }
}
static int gulir_main(uint32_t hz, int gpio){
  FILE *f = fopen(".update/setting.scr", "rb"); if(!f){ printf("gulir: .update/setting.scr tidak ada\n"); return 1; }
  char magic[4]; uint16_t h[4];
  if(fread(magic, 1, 4, f) != 4 || memcmp(magic, "SCR1", 4) || fread(h, 2, 4, f) != 4 || h[0] != 480 || h[1] > h[2] || h[2] > 320 || h[3] > 4000){ fclose(f); return 1; }
  const int top = h[1], bot = h[2], th = h[3];
  const size_t n = (size_t)480 * (320 + th);
  uint16_t *px = malloc(n * 2), *isi = malloc((size_t)480 * th * 2 + 2);
  if(!px || !isi || fread(px, 2, n, f) != n){ fclose(f); printf("gulir: berkas terpotong\n"); return 1; }
  fclose(f);
  for(size_t i = 0; i < n; i++) px[i] = (uint16_t)(px[i] >> 8 | px[i] << 8);
  static uint8_t map[32768], latar[480 * 320];
  gl_palette(px, n, map);
  for(int i = 0; i < 480 * 320; i++) latar[i] = map[GL15(px[i])];
  for(size_t i = 0; i < (size_t)480 * th; i++){ const uint16_t c = px[480 * 320 + i]; isi[i] = c == GL_KEY ? 256 : map[GL15(c)]; }
  free(px);
  const char *ppm = getenv("GULIR_PPM");
  W = 480; H = 320;
  if(!ppm){
    if(vtx_open("/dev/spidev0.0", hz, gpio) < 0) return 1;
    sem_init(&s_free, 0, 2); sem_init(&s_full, 0, 0);
    pthread_t t; if(pthread_create(&t, NULL, tx_thread, NULL)) return 1;
  }
  vtx_hd_rle = 1;
  const float maxs = th > bot - top ? (float)(th - (bot - top)) : 0;
  float scroll = ppm && getenv("GULIR_Y") ? (float)atof(getenv("GULIR_Y")) : 0, vel = 0;
  int was = 0, lasty = 0; unsigned fps = 0, sent0 = 0;
  double last = now_s(), rep = last; t_ok = last;
  for(int s = 0;; s ^= 1){
    if(!ppm){
      sem_wait(&s_free);
      if(now_s() - t_ok > 8 || (vtx_buttons & BTN_QUIT)) return 0;
    }
    const double now = now_s(); float dt = (float)(now - last); last = now; if(dt > 0.1f) dt = 0.1f;
    const unsigned tc = __atomic_load_n(&gl_touch, __ATOMIC_RELAXED);
    const int down = tc >> 16 & 1, ty = tc & 0xFFFF;
    if(down){
      if(!was){ vel = 0; lasty = ty; }
      const int d = lasty - ty; lasty = ty; scroll += d;
      if(dt > 0) vel = vel * 0.7f + (d / dt) * 0.3f;
    } else { scroll += vel * dt; vel *= powf(0.04f, dt); }
    was = down;
    if(scroll < 0){ scroll = 0; vel = 0; }
    if(scroll > maxs){ scroll = maxs; vel = 0; }
    fb = out[s];
    memcpy(fb, latar, sizeof latar);
    const int off = (int)(scroll + 0.5f);
    for(int y = top; y < bot && off + y - top < th; y++){
      const uint16_t *src = isi + (size_t)(off + y - top) * 480; uint8_t *dst = fb + y * 480;
      for(int x = 0; x < 480; x++) if(src[x] < 256) dst[x] = (uint8_t)src[x];
    }
    {   /* GULIR_PROF_V1: angka hanya diperbarui selama bergerak, jadi sesudah berhenti bisa difoto */
      static unsigned tampil[5];
      if(down || vel > 20 || vel < -20){ tampil[0] = fps; for(int i = 0; i < 4; i++) tampil[i+1] = __atomic_load_n(&gl_stat[i], __ATOMIC_RELAXED); }
      static const char *nama[5] = { "FPS", "DEC MS", "WAIT MS", "LCD MS", "CORE" };
      rect2(360, 236, 120, 84, 240);
      for(int i = 0; i < 5; i++){
        text2(366, 240 + i*16, 2, (const uint8_t *)nama[i], (int)strlen(nama[i]), 241);
        number(430, 240 + i*16, i == 0 ? tampil[0] : i == 4 ? tampil[4] + 1 : (tampil[i] + 5) / 10, 2);
      }
    }
    if(ppm){
      FILE *o = fopen(ppm, "wb"); if(!o) return 1;
      fprintf(o, "P6 480 320 255\n");
      for(int i = 0; i < 480 * 320; i++){ const uint16_t c = pal[fb[i]]; const unsigned char p[3] = { (unsigned char)((c>>11)*255/31), (unsigned char)(((c>>5)&63)*255/63), (unsigned char)((c&31)*255/31) }; fwrite(p, 1, 3, o); }
      fclose(o); return 0;
    }
    sem_post(&s_full);
    if(now - rep >= 1){ const unsigned k = sent; fps = (unsigned)((k - sent0) / (now - rep) + 0.5); sent0 = k; rep = now; printf("gulir: %u fps\n", fps);
      char line[200]; if(vtx_prof_line(line, sizeof line)) printf("agpu %s\n", line); fflush(stdout); }
  }
}
