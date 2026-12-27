#pragma once
/* AGPU_V5: inti renderer, dipakai app.c (penampil + mode S3) dan agpu.c (library). */
#include <string.h>
#include <math.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdint.h>
#include <stdlib.h>
#include "vtx.h"
#include "vtx_hd.h"
static int W = VF_W, H = VF_H;   /* AGPU_HD_V1: 480x320 kalau HP memintanya */
#define NMAT 11
typedef struct { float x, y, iz, l, z, u, v; } P;   /* AGPU_V3 */
static float Kd[NMAT][3];
static char mname[NMAT][64];
static int nmat;
static uint16_t dep[VFH_W*VFH_H*4], pal[256]; static uint8_t out[2][VFH_W*VFH_H], *fb;
static volatile unsigned tx_us;   /* AGPU_PROF_V1: total waktu kirim */
static sem_t s_free, s_full; static volatile unsigned sent; static volatile double t_ok;

static const float BG[3] = {14,20,40};
static uint16_t rgb(const float *c){ return (uint16_t)((((int)c[0] >> 3) << 11) | (((int)c[1] >> 2) << 5) | ((int)c[2] >> 3)); }
/* 0..219 warna model (11 bahan x 20 terang), 220..231 lantai (2 x 6 kabut) */
static uint8_t lut[32768];
static void lut_build(void);
static void pal_init(void){
  static const float FL[2][3] = {{40,80,125},{75,155,225}};
  float c[3];
  for(int m = 0; m < NMAT; m++) for(int l = 0; l < 20; l++){
    for(int k = 0; k < 3; k++) c[k] = Kd[m][k]*255*(0.18f + 0.82f*l/19.0f);
    pal[m*20 + l] = rgb(c);
  }
  for(int m = 0; m < 2; m++) for(int f = 0; f < 6; f++){
    for(int k = 0; k < 3; k++) c[k] = FL[m][k] + (BG[k]-FL[m][k])*f/7.0f;
    pal[220 + m*6 + f] = rgb(c);
  }
  pal[240] = rgb(BG); pal[241] = 0xFFFF;
  /* AGPU_AA_V1: 242..255 = warna campuran model + latar. 242..245 = bahan bawaan (4 terang), 246..255 = bahan 1..10 */
  for(int i = 0; i < 14; i++){
    const int m = i < 4 ? 0 : i - 3; const float sh = 0.18f + 0.82f*(i < 4 ? i*5 + 2 : 13)/19.0f;
    for(int k = 0; k < 3; k++) c[k] = (Kd[m][k]*255*sh + BG[k])*0.5f;
    pal[242 + i] = rgb(c);
  }
  lut_build();
}
static void def_mat(void){ nmat = 1; mname[0][0] = 0; for(int m = 0; m < NMAT; m++){ Kd[m][0] = 1; Kd[m][1] = 0.63f; Kd[m][2] = 0.2f; } }
/* segitiga Gouraud: depan = searah jarum jam di layar */
static int rw = VF_W, rh = VF_H, ss = 1; static uint8_t *rb, big[VFH_W*VFH_H*4];   /* AGPU_AA_V3 */
static void tri(const P *a, const P *b, const P *c, int mat){
  if(a->z < 0.2f || b->z < 0.2f || c->z < 0.2f) return;
  const float area = (b->x-a->x)*(c->y-a->y) - (c->x-a->x)*(b->y-a->y);
  if(area <= 0.01f) return;
  int fog = (int)(((a->z+b->z+c->z)/3 - 4.5f)*1.3f); fog = fog < 0 ? 0 : fog > 5 ? 5 : fog;
  const int base = mat >= 0 ? mat*20 : 220 + (mat == -2)*6 + fog;
  const int top = mat >= 0 ? 19 : 0;
  const float ia = 1/area;
  const float zx = ((b->iz-a->iz)*(c->y-a->y) - (c->iz-a->iz)*(b->y-a->y))*ia, zy = ((c->iz-a->iz)*(b->x-a->x) - (b->iz-a->iz)*(c->x-a->x))*ia;
  const float lx = ((b->l-a->l)*(c->y-a->y) - (c->l-a->l)*(b->y-a->y))*ia, ly = ((c->l-a->l)*(b->x-a->x) - (b->l-a->l)*(c->x-a->x))*ia;
  const P *p = a, *q = b, *r = c, *s;
  if(q->y < p->y){ s = p; p = q; q = s; }
  if(r->y < p->y){ s = p; p = r; r = s; }
  if(r->y < q->y){ s = q; q = r; r = s; }
  int y0 = (int)ceilf(p->y-0.5f), y1 = (int)ceilf(r->y-0.5f);
  if(y0 < 0) y0 = 0;
  if(y1 > rh) y1 = rh;
  for(int y = y0; y < y1; y++){
    const float cy = y+0.5f;
    float l = p->x + (r->x-p->x)*(cy-p->y)/(r->y-p->y);
    float m = cy < q->y ? p->x + (q->x-p->x)*(cy-p->y)/(q->y-p->y) : q->x + (r->x-q->x)*(cy-q->y)/(r->y-q->y);
    if(l > m){ const float k = l; l = m; m = k; }
    int x = (int)ceilf(l-0.5f), xe = (int)ceilf(m-0.5f);
    if(x < 0) x = 0;
    if(xe > rw) xe = rw;
    if(x >= xe) continue;
    const float dx = x+0.5f-a->x, dy = cy-a->y;
    int32_t z = (int32_t)((a->iz + zx*dx + zy*dy)*12000*65536), li = (int32_t)((a->l + lx*dx + ly*dy)*65536);
    const int32_t dz = (int32_t)(zx*12000*65536), dl = (int32_t)(lx*65536);
    uint16_t *d = dep + y*rw; uint8_t *o = rb + y*rw;
    for(; x < xe; x++, z += dz, li += dl){
      const uint16_t z16 = (uint16_t)(z >> 16);
      if(z16 > d[x]){ int v = li >> 16; v = v < 0 ? 0 : v > top ? top : v; d[x] = z16; o[x] = (uint8_t)(base+v); }
    }
  }
}
static int no_floor = 0;   /* AGPU_FLOOR_V1 */
static float cyw = 1, syw, cpt = 1, spt, camz = 5.5f;
static P proj(float X, float Y, float Z, float light){
  const float x = X*cyw + Z*syw, z0 = -X*syw + Z*cyw, y = Y*cpt - z0*spt, z = Y*spt + z0*cpt + camz;
  const float iz = 1/(z < 0.05f ? 0.05f : z);
  const P p = { rw*0.5f + x*(1.3f*H)*ss*iz, rh*0.5f - y*(1.3f*H)*ss*iz, iz, light, z };
  return p;
}
/* AGPU_AA_V3: tombol OK = AA tepi pintar (bawaan) -> supersampling 2x -> mati.
 * Keluaran tetap palet 256 warna: campuran dicarikan warna palet terdekat lewat tabel RGB555. */
static int aa_mode = 1;   /* AGPU_AA_V4: bawaan SS (0 = AA tepi, 2 = mati) */
static void lut_build(void){
  for(int i = 0; i < 32768; i++){
    const int r = i >> 10, g = (i >> 5) & 31, b = i & 31; int best = 0, bd = 1 << 30;
    for(int c = 0; c < 256; c++){
      if(c == 241 || (c > 231 && c < 240)) continue;
      const int dr = r - (pal[c] >> 11), dg = g - ((pal[c] >> 6) & 31), db = b - (pal[c] & 31), d = 2*dr*dr + 4*dg*dg + db*db;
      if(d < bd){ bd = d; best = c; }
    }
    lut[i] = (uint8_t)best;
  }
}
static uint8_t mix(uint8_t a, uint8_t b, float t){   /* t = porsi warna b */
  const uint16_t p = pal[a], q = pal[b];
  const int r = (int)((p >> 11) + ((int)(q >> 11) - (int)(p >> 11))*t), g = (int)(((p >> 6) & 31) + ((int)((q >> 6) & 31) - (int)((p >> 6) & 31))*t),
            bl = (int)((p & 31) + ((int)(q & 31) - (int)(p & 31))*t);
  return lut[(r << 10) | (g << 5) | bl];
}
typedef struct { int x0, y0, x1, y1, w; } Box;       /* w = lebar buffer saat ditulis, 0 = belum pernah */
static void box_clear(void *buf, size_t el, const Box *b, int w, int h, int val){
  if(b->w != w){ memset(buf, val, (size_t)w*h*el); return; }
  for(int y = b->y0; y < b->y1; y++) memset((uint8_t *)buf + ((size_t)y*w + b->x0)*el, val, (size_t)(b->x1 - b->x0)*el);
}
static void downsample(const Box *r){
  for(int y = r->y0; y < r->y1; y++){
    const uint8_t *a = big + (size_t)y*2*W*2 + r->x0*2, *b = a + W*2; uint8_t *o = fb + y*W;
    for(int x = r->x0; x < r->x1; x++, a += 2, b += 2){
      if(a[0] == a[1] && a[0] == b[0] && a[0] == b[1]){ o[x] = a[0]; continue; }
      const uint16_t c[4] = { pal[a[0]], pal[a[1]], pal[b[0]], pal[b[1]] };
      int r = 0, g = 0, bl = 0;
      for(int k = 0; k < 4; k++){ r += c[k] >> 11; g += (c[k] >> 6) & 31; bl += c[k] & 31; }
      o[x] = lut[((r/4) << 10) | ((g/4) << 5) | (bl/4)];
    }
  }
}
#ifndef GM
#define GM 32
#endif   /* AGPU_V2 */
typedef struct { uint8_t nv, nt; float v[128][3]; uint8_t t[200][4]; } Mesh;
static Mesh gsnap[GM];   /* salinan untuk thread gambar */
#define NEARZ 0.4f   /* di bawah ~0.37 kedalaman 16.16 di tri() meluap */
typedef struct { float x, y, z, l, u, v; } CV;
static P cam(const CV *v){
  const float iz = 1/v->z;
  const P p = { rw*0.5f + v->x*(1.3f*H)*ss*iz, rh*0.5f - v->y*(1.3f*H)*ss*iz, iz, v->l, v->z, v->u, v->v };
  return p;
}
static void face_n(const float *a, const float *b, const float *c, float *n){
  const float e[3] = {b[0]-a[0],b[1]-a[1],b[2]-a[2]}, g[3] = {c[0]-a[0],c[1]-a[1],c[2]-a[2]};
  n[0] = e[1]*g[2]-e[2]*g[1]; n[1] = e[2]*g[0]-e[0]*g[2]; n[2] = e[0]*g[1]-e[1]*g[0];
  const float s = 1/(sqrtf(n[0]*n[0] + n[1]*n[1] + n[2]*n[2]) + 1e-12f);
  n[0] *= s; n[1] *= s; n[2] *= s;
}
static float lit(const float *n){ const float l = -0.4f*n[0] + 0.6f*n[1] - 0.69f*n[2]; return 3 + 16*(l < 0 ? 0 : l); }
static uint8_t tsnap[4][1024];
/* seperti tri(), ditambah u,v yang benar secara perspektif */
static void tri_tex(const P *a, const P *b, const P *c, const uint8_t *tx){
  const float area = (b->x-a->x)*(c->y-a->y) - (c->x-a->x)*(b->y-a->y);
  if(area <= 0.01f) return;
  const float ia = 1/area;
  const float va[4] = { a->iz, a->l, a->u*a->iz, a->v*a->iz }, vb[4] = { b->iz, b->l, b->u*b->iz, b->v*b->iz }, vc[4] = { c->iz, c->l, c->u*c->iz, c->v*c->iz };
  float gx[4], gy[4];
  for(int k = 0; k < 4; k++){
    gx[k] = ((vb[k]-va[k])*(c->y-a->y) - (vc[k]-va[k])*(b->y-a->y))*ia;
    gy[k] = ((vc[k]-va[k])*(b->x-a->x) - (vb[k]-va[k])*(c->x-a->x))*ia;
  }
  const P *p = a, *q = b, *r = c, *s;
  if(q->y < p->y){ s = p; p = q; q = s; }
  if(r->y < p->y){ s = p; p = r; r = s; }
  if(r->y < q->y){ s = q; q = r; r = s; }
  int y0 = (int)ceilf(p->y-0.5f), y1 = (int)ceilf(r->y-0.5f);
  if(y0 < 0) y0 = 0;
  if(y1 > rh) y1 = rh;
  for(int y = y0; y < y1; y++){
    const float cy = y+0.5f;
    float l = p->x + (r->x-p->x)*(cy-p->y)/(r->y-p->y);
    float m = cy < q->y ? p->x + (q->x-p->x)*(cy-p->y)/(q->y-p->y) : q->x + (r->x-q->x)*(cy-q->y)/(r->y-q->y);
    if(l > m){ const float k = l; l = m; m = k; }
    int x = (int)ceilf(l-0.5f), xe = (int)ceilf(m-0.5f);
    if(x < 0) x = 0;
    if(xe > rw) xe = rw;
    float f[4];
    for(int k = 0; k < 4; k++) f[k] = va[k] + gx[k]*(x+0.5f-a->x) + gy[k]*(cy-a->y);
    uint16_t *d = dep + y*rw; uint8_t *o = rb + y*rw;
    for(; x < xe; x++){
      const uint16_t z16 = (uint16_t)(f[0]*12000);
      if(z16 > d[x]){
        const float w = 1/f[0];
        const int u = (int)(f[2]*w + 4096) & 31, v = (int)(f[3]*w + 4096) & 31;
        int li = (int)f[1]; li = li < 0 ? 0 : li > 19 ? 19 : li;
        d[x] = z16; o[x] = (uint8_t)(tx[v*32 + u]*20 + li);
      }
      for(int k = 0; k < 4; k++) f[k] += gx[k];
    }
  }
}
static void draw_obj(const Mesh *m, float sc, float ya, float pi, float ro, const float *pos, int sh, int ti){
  const float cr = cosf(ro), sr = sinf(ro), cp = cosf(pi), sp = sinf(pi), cy = cosf(ya), sy = sinf(ya);
  static float w[128][3];
  for(int i = 0; i < m->nv; i++){
    const float x0 = m->v[i][0]*sc, y0 = m->v[i][1]*sc, z0 = m->v[i][2]*sc;
    const float x1 = x0*cr - y0*sr, y1 = x0*sr + y0*cr, y2 = y1*cp - z0*sp, z2 = y1*sp + z0*cp;
    w[i][0] = x1*cy + z2*sy + pos[0]; w[i][1] = y2 + pos[1]; w[i][2] = -x1*sy + z2*cy + pos[2];
  }
  const float ey = -camz*spt, ez = -camz*cpt;   /* posisi kamera di dunia */
  static float vn[128][3];
  if(sh == 3){   /* halus: rata-rata normal per titik */
    memset(vn, 0, sizeof vn);
    for(int t = 0; t < m->nt; t++){
      const float *a = w[m->t[t][0]], *b = w[m->t[t][1]], *c = w[m->t[t][2]];
      float n[3]; face_n(a, b, c, n);
      for(int j = 0; j < 3; j++){
        float *v = vn[m->t[t][j]];
        const float s = v[0]*n[0] + v[1]*n[1] + v[2]*n[2] < 0 ? -1 : 1;
        for(int k = 0; k < 3; k++) v[k] += s*n[k];
      }
    }
  }
  for(int t = 0; t < m->nt; t++){
    const float *a = w[m->t[t][0]], *b = w[m->t[t][1]], *c = w[m->t[t][2]];
    float n[3]; face_n(a, b, c, n);
    if(-n[0]*a[0] + n[1]*(ey-a[1]) + n[2]*(ez-a[2]) < 0) for(int k = 0; k < 3; k++) n[k] = -n[k];   /* dua sisi */
    CV in[3], out_[4]; int no = 0;
    int ax = 2, ua = 0, va_ = 1;   /* UV kotak: proyeksi menurut sumbu muka paling dominan di ruang mesh */
    if(ti >= 0 && ti < 4){
      const float *la = m->v[m->t[t][0]], *lb = m->v[m->t[t][1]], *lc = m->v[m->t[t][2]];
      float ln[3]; face_n(la, lb, lc, ln);
      ax = fabsf(ln[0]) > fabsf(ln[1]) ? (fabsf(ln[0]) > fabsf(ln[2]) ? 0 : 2) : (fabsf(ln[1]) > fabsf(ln[2]) ? 1 : 2);
      ua = ax == 0 ? 2 : 0; va_ = ax == 1 ? 2 : 1;
    }
    for(int j = 0; j < 3; j++){
      const float *p = w[m->t[t][j]]; float l = lit(n);
      if(sh == 1) l = 19;
      else if(sh == 2) l = 4 + 5*(int)((l - 3)/5.5f);
      else if(sh == 3){
        float u[3] = { vn[m->t[t][j]][0], vn[m->t[t][j]][1], vn[m->t[t][j]][2] };
        const float s = (u[0]*n[0] + u[1]*n[1] + u[2]*n[2] < 0 ? -1 : 1) / (sqrtf(u[0]*u[0] + u[1]*u[1] + u[2]*u[2]) + 1e-12f);
        for(int k = 0; k < 3; k++) u[k] *= s;
        l = lit(u);
      }
      const float z0 = -p[0]*syw + p[2]*cyw;
      in[j].x = p[0]*cyw + p[2]*syw; in[j].y = p[1]*cpt - z0*spt; in[j].z = p[1]*spt + z0*cpt + camz; in[j].l = l;
      in[j].u = m->v[m->t[t][j]][ua]*32; in[j].v = m->v[m->t[t][j]][va_]*32;
    }
    for(int j = 0; j < 3; j++){   /* potong di bidang dekat */
      const CV *p = &in[j], *q = &in[(j+1)%3];
      const int pi_ = p->z >= NEARZ, qi = q->z >= NEARZ;
      if(pi_) out_[no++] = *p;
      if(pi_ != qi){
        const float f = (NEARZ - p->z)/(q->z - p->z);
        CV c_ = { p->x + (q->x-p->x)*f, p->y + (q->y-p->y)*f, NEARZ, p->l + (q->l-p->l)*f, p->u + (q->u-p->u)*f, p->v + (q->v-p->v)*f };
        out_[no++] = c_;
      }
    }
    for(int j = 1; j+1 < no; j++){
      P q0 = cam(&out_[0]), q1 = cam(&out_[j]), q2 = cam(&out_[j+1]);
      const int flip = (q1.x-q0.x)*(q2.y-q0.y) - (q2.x-q0.x)*(q1.y-q0.y) < 0;
      const P *s1 = flip ? &q2 : &q1, *s2_ = flip ? &q1 : &q2;
      if(ti >= 0 && ti < 4) tri_tex(&q0, s1, s2_, tsnap[ti]); else tri(&q0, s1, s2_, m->t[t][3]);
    }
  }
}
static void glyph(int x, int y, uint16_t bits, int sz){
  for(int i = 0; i < 15; i++) if(bits & (0x4000 >> i))
    for(int k = 0; k < sz; k++) memset(fb + (y + i/3*sz + k)*W + x + i%3*sz, 241, sz);
}
static void number(int x, int y, unsigned v, int sz){
  static const uint16_t F[10] = { 0x7B6F,0x2C97,0x73E7,0x73CF,0x5BC9,0x79CF,0x79EF,0x7249,0x7BEF,0x7BCF };
  char s[12]; snprintf(s, sizeof s, "%u", v);
  for(int k = 0; s[k]; k++) glyph(x + k*4*sz, y, F[s[k]-'0'], sz);
}
static void rect2(int x, int y, int w, int h, uint8_t col){
  int x1 = x + w, y1 = y + h;
  if(x < 0) x = 0;
  if(y < 0) y = 0;
  if(x1 > W) x1 = W;
  if(y1 > H) y1 = H;
  for(; y < y1 && x < x1; y++) memset(fb + y*W + x, col, (size_t)(x1 - x));
}
static void text2(int x, int y, int sz, const uint8_t *s, int nc, int col){
  static const uint16_t AZ[26] = { 025755,065656,034443,065556,074647,074644,034553,055755,072227,011152,055655,044447,057755,
    065555,025552,065644,025573,065655,034216,072222,055557,055552,055775,055255,055222,071247 };
  static const uint16_t D[10] = { 0x7B6F,0x2C97,0x73E7,0x73CF,0x5BC9,0x79CF,0x79EF,0x7249,0x7BEF,0x7BCF };
      for(int i = 0; i < nc; i++){
        const int c = s[i] & ~((s[i] >= 'a') ? 32 : 0);
        const uint16_t g = c >= 'A' && c <= 'Z' ? AZ[c-'A'] : c >= '0' && c <= '9' ? D[c-'0'] : 0;
        for(int k = 0; k < 15; k++) if(g & (0x4000 >> k)) rect2(x + i*4*sz + k%3*sz, y + k/3*sz, sz, sz, col);
      }
}
static void *tx_thread(void *a){
  (void)a;
  for(int s = 0;; s ^= 1){ sem_wait(&s_full); const double t0 = now_s(); if(!(W == VFH_W ? vtx_send_hd(out[s], pal) : vtx_send(out[s], pal))){ tx_us += (unsigned)((now_s()-t0)*1e6); sent++; t_ok = now_s(); } else usleep(20000); sem_post(&s_free); }
  return NULL;
}
