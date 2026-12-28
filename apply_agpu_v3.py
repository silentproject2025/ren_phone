#!/usr/bin/env python3
# AGPU_V3: tekstur 32x32 (4 slot), UV kotak otomatis, perspektif benar. Pasang sesudah apply_agpu_v2.py.
import sys
H='firmware/phone/agpu_s3.h'; A='firmware/spi_link/agpu/app.c'; G='firmware/phone/agame.h'
src={p:open(p,encoding='utf-8',newline='').read() for p in (H,A,G)}
if 'AGPU_V2' not in src[A]: sys.exit('Jalankan apply_agpu_v2.py dulu.')
if 'AGPU_V3' in src[A]: sys.exit('Patch sudah terpasang.')
def rep(p,old,new,n=1):
    if src[p].count(old)!=n: sys.exit('GAGAL, kode berbeda di %s: %r (tidak ada file yang diubah)'%(p,old[:60]))
    src[p]=src[p].replace(old,new)

# ---------- S3 ----------
rep(H,'#define GPU_BG    12','''#define GPU_BG    12
#define GPU_TEXS  4                          // AGPU_V3
#define GPU_TEX(n) (((n) + 1) << 4)          // gabungkan dengan shader: GPU_TOON | GPU_TEX(0)
static const uint8_t* gpuTx[GPU_TEXS]; static int gpuTxNext; static uint8_t gpuTick;
// px = 32x32 = 1024 byte, tiap byte nomor bahan 0..10. Array harus tetap hidup selama game jalan.
static void gpuTexture(int id, const uint8_t* px){ if(id >= 0 && id < GPU_TEXS) gpuTx[id] = px; }''')
rep(H,'gpu2Len = 0; gpu2N = 0;\n  gpuND','gpu2Len = 0; gpu2N = 0;\n  gpuND') if False else None
rep(H,'gpuFlags = 0; gpuPitch = -0.3f;','gpuFlags = 0; memset(gpuTx, 0, sizeof gpuTx); gpuTxNext = 0; gpuTick = 0; gpuPitch = -0.3f;')
rep(H,'  for(int k = 0; k < GPU_MESHES; k++){','''  int tx = -1;   // tiap paket ke-4 membawa satu tekstur, bukan mesh
  if(++gpuTick % 4 == 0) for(int k = 0; k < GPU_TEXS; k++){ const int i = (gpuTxNext + k) % GPU_TEXS; if(gpuTx[i]){ tx = i; gpuTxNext = i + 1; break; } }
  for(int k = 0; k < GPU_MESHES && tx < 0; k++){''')
rep(H,"  *o++ = 'X';","""  if(tx >= 0){ *o++ = 'T'; *o++ = (uint8_t)tx; for(int i = 0; i < 1024; i += 2) *o++ = (uint8_t)((gpuTx[tx][i] & 15) | (gpuTx[tx][i+1] << 4)); }
  *o++ = 'X';""")

# ---------- Luckfox ----------
rep(A,'typedef struct { float x, y, iz, l, z; } P;','typedef struct { float x, y, iz, l, z, u, v; } P;   /* AGPU_V3 */')
rep(A,'static void scene_rx(const uint8_t *p, uint16_t len){\n  if','static uint8_t tex[4][1024];\nstatic void scene_rx(const uint8_t *p, uint16_t len){\n  if')
rep(A,"  if(o + n + 2 <= end && o[n] == 'X'){\n    const size_t len2 = (size_t)(end - (o + n + 2));\n    sc_2n = o[n+1]; sc_2len = (int)(len2 > G2 ? G2 : len2); memcpy(sc_2d, o + n + 2, sc_2len);\n  }",
"""  const uint8_t *x = o + n;
  if(x + 514 <= end && x[0] == 'T' && x[1] < 4){
    for(int i = 0; i < 512; i++){ const int a = x[2+i] & 15, b = x[2+i] >> 4; tex[x[1]][i*2] = a < NMAT ? a : 0; tex[x[1]][i*2+1] = b < NMAT ? b : 0; }
    x += 514;
  }
  if(x + 2 <= end && x[0] == 'X'){
    const size_t len2 = (size_t)(end - (x + 2));
    sc_2n = x[1]; sc_2len = (int)(len2 > G2 ? G2 : len2); memcpy(sc_2d, x + 2, sc_2len);
  }""")
rep(A,'typedef struct { float x, y, z, l; } CV;','typedef struct { float x, y, z, l, u, v; } CV;')
rep(A,'iz, v->l, v->z };','iz, v->l, v->z, v->u, v->v };')
rep(A,'static void game_mesh(const uint8_t *d){','''static uint8_t tsnap[4][1024];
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
static void game_mesh(const uint8_t *d){''')
rep(A,'const int sh = d[11];','const int sh = d[11] & 15, ti = (d[11] >> 4) - 1;')
rep(A,'    CV in[3], out_[4]; int no = 0;\n','''    CV in[3], out_[4]; int no = 0;
    int ax = 2, ua = 0, va_ = 1;   /* UV kotak: proyeksi menurut sumbu muka paling dominan di ruang mesh */
    if(ti >= 0 && ti < 4){
      const float *la = m->v[m->t[t][0]], *lb = m->v[m->t[t][1]], *lc = m->v[m->t[t][2]];
      float ln[3]; face_n(la, lb, lc, ln);
      ax = fabsf(ln[0]) > fabsf(ln[1]) ? (fabsf(ln[0]) > fabsf(ln[2]) ? 0 : 2) : (fabsf(ln[1]) > fabsf(ln[2]) ? 1 : 2);
      ua = ax == 0 ? 2 : 0; va_ = ax == 1 ? 2 : 1;
    }
''')
rep(A,'in[j].l = l;\n','in[j].l = l;\n      in[j].u = m->v[m->t[t][j]][ua]*32; in[j].v = m->v[m->t[t][j]][va_]*32;\n')
rep(A,'p->l + (q->l-p->l)*f };','p->l + (q->l-p->l)*f, p->u + (q->u-p->u)*f, p->v + (q->v-p->v)*f };')
rep(A,'      if((q1.x-q0.x)*(q2.y-q0.y) - (q2.x-q0.x)*(q1.y-q0.y) < 0) tri(&q0, &q2, &q1, m->t[t][3]);\n      else tri(&q0, &q1, &q2, m->t[t][3]);',
'''      const int flip = (q1.x-q0.x)*(q2.y-q0.y) - (q2.x-q0.x)*(q1.y-q0.y) < 0;
      const P *s1 = flip ? &q2 : &q1, *s2_ = flip ? &q1 : &q2;
      if(ti >= 0 && ti < 4) tri_tex(&q0, s1, s2_, tsnap[ti]); else tri(&q0, s1, s2_, m->t[t][3]);''')
rep(A,'memcpy(gsnap, gmesh, sizeof gsnap);','memcpy(gsnap, gmesh, sizeof gsnap);\n  memcpy(tsnap, tex, sizeof tsnap);')

# ---------- contoh: batu bertekstur ----------
rep(G,'  gpuColor(0, 255,165,38);','''  static uint8_t rockTx[1024];
  for(int i = 0; i < 1024; i++){ const uint32_t h = (uint32_t)(i/32/4*7919 + i%32/4*104729) * 2654435761u; rockTx[i] = (h >> 28) < 5 ? 4 : (h >> 28) < 13 ? 1 : 5; }
  gpuTexture(0, rockTx); gpuColor(4, 100,82,70); gpuColor(5, 205,190,170);
  gpuColor(0, 255,165,38);''')
rep(G,'1, GPU_TOON);','1, GPU_TOON | GPU_TEX(0));')

for p,s in src.items(): open(p,'w',encoding='utf-8',newline='').write(s)
print('AGPU_V3 terpasang.')
