#!/usr/bin/env python3
# AGPU_V2: near-plane clipping, shader per objek, 2D (kotak + teks), 160 objek, 32 mesh.
# Jalankan dari akar repo ren_phone: python apply_agpu_v2.py
import sys
H='firmware/phone/agpu_s3.h'; A='firmware/spi_link/agpu/app.c'; G='firmware/phone/agame.h'
src={p:open(p,encoding='utf-8',newline='').read() for p in (H,A,G)}
if 'AGPU_V2' in src[A]: sys.exit('Patch sudah terpasang.')
def rep(p,old,new,n=1):
    if src[p].count(old)!=n: sys.exit('GAGAL, kode berbeda di %s: %r (tidak ada file yang diubah)'%(p,old[:60]))
    src[p]=src[p].replace(old,new)

# ---------- sisi S3 ----------
rep(H,'#define GPU_MESHES 16','#define GPU_MESHES 32      // AGPU_V2')
rep(H,'#define GPU_DRAWS  96','#define GPU_DRAWS  160\n#define GPU_2D     384     // byte untuk kotak + teks')
rep(H,'static int gpuND, gpuNT, gpuNext;','static int gpuND, gpuNT, gpuNext;\nstatic uint8_t gpu2[GPU_2D]; static int gpu2Len, gpu2N;\nenum { GPU_FLAT = 0, GPU_GLOW = 1, GPU_TOON = 2, GPU_SMOOTH = 3 };   // shader per objek\n#define GPU_WHITE 11\n#define GPU_BG    12')
rep(H,'gpuND = 0; gpuNT = 0; gpuNext = 0;','gpuND = 0; gpuNT = 0; gpuNext = 0; gpu2Len = 0; gpu2N = 0;')
rep(H,'nv <= 128 && nt > 0','nv <= 128 && t && v && nt > 0')
rep(H,'static void gpuBegin(){ gpuND = 0; gpuNT = 0; gpuFlags = 0; }','static void gpuBegin(){ gpuND = 0; gpuNT = 0; gpuFlags = 0; gpu2Len = 0; gpu2N = 0; }')
rep(H,'float roll = 0, float scale = 1){','float roll = 0, float scale = 1, int shader = GPU_FLAT){')
rep(H,'p[10] = gpuAng(roll); p[11] = 0;','p[10] = gpuAng(roll); p[11] = (uint8_t)shader;')
rep(H,'static void gpuBorder(){ gpuFlags |= 1; }','''static void gpuBorder(){ gpuFlags |= 1; }
// 2D di atas 3D, koordinat 480x320. warna = bahan 0..10, GPU_WHITE, atau GPU_BG.
static void gpuRect(int x, int y, int w, int h, int warna){
  if(gpu2Len + 10 > GPU_2D || gpu2N >= 255) return;
  uint8_t* p = gpu2 + gpu2Len; p[0] = 0; p[1] = (uint8_t)warna;
  sl_put16(p + 2, (uint16_t)x); sl_put16(p + 4, (uint16_t)y); sl_put16(p + 6, (uint16_t)w); sl_put16(p + 8, (uint16_t)h);
  gpu2Len += 10; gpu2N++;
}
static void gpuText(int x, int y, int size, const char* s, int warna = GPU_WHITE){   // A-Z, 0-9, spasi
  const int n = (int)strnlen(s, 40);
  if(gpu2Len + 8 + n > GPU_2D || gpu2N >= 255) return;
  uint8_t* p = gpu2 + gpu2Len; p[0] = 1; p[1] = (uint8_t)warna;
  sl_put16(p + 2, (uint16_t)x); sl_put16(p + 4, (uint16_t)y); p[6] = (uint8_t)size; p[7] = (uint8_t)n;
  memcpy(p + 8, s, n); gpu2Len += 8 + n; gpu2N++;
}''')
rep(H,'memcpy(o, gpuT, gpuNT * 7); o += gpuNT * 7;','''memcpy(o, gpuT, gpuNT * 7); o += gpuNT * 7;
  *o++ = 'X'; *o++ = (uint8_t)gpu2N; memcpy(o, gpu2, gpu2Len); o += gpu2Len;''')

# ---------- sisi Luckfox ----------
rep(A,'#define GM 16','#define GM 32   /* AGPU_V2 */\n#define GD 160\n#define G2 384')
rep(A,'static uint8_t sc_buf[96*12 + 8*7], sc_col','static uint8_t sc_2d[G2]; static int sc_2n, sc_2len;\nstatic uint8_t sc_buf[GD*12 + 8*7], sc_col')
rep(A,'p[28] > 96 ||','p[28] > GD ||')
rep(A,'memcpy(sc_buf, o, n);\n','''memcpy(sc_buf, o, n);
  sc_2n = 0; sc_2len = 0;
  if(o + n + 2 <= end && o[n] == 'X'){
    const size_t len2 = (size_t)(end - (o + n + 2));
    sc_2n = o[n+1]; sc_2len = (int)(len2 > G2 ? G2 : len2); memcpy(sc_2d, o + n + 2, sc_2len);
  }
''')
# near-plane clipping + shader
a=src[A].index('  const float ey = -camz*spt'); b=src[A].index('static void glyph(')
src[A]=src[A][:a]+'''  const float ey = -camz*spt, ez = -camz*cpt;   /* posisi kamera di dunia */
  const int sh = d[11];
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
    }
    for(int j = 0; j < 3; j++){   /* potong di bidang dekat */
      const CV *p = &in[j], *q = &in[(j+1)%3];
      const int pi_ = p->z >= NEARZ, qi = q->z >= NEARZ;
      if(pi_) out_[no++] = *p;
      if(pi_ != qi){
        const float f = (NEARZ - p->z)/(q->z - p->z);
        CV c_ = { p->x + (q->x-p->x)*f, p->y + (q->y-p->y)*f, NEARZ, p->l + (q->l-p->l)*f };
        out_[no++] = c_;
      }
    }
    for(int j = 1; j+1 < no; j++){
      P q0 = cam(&out_[0]), q1 = cam(&out_[j]), q2 = cam(&out_[j+1]);
      if((q1.x-q0.x)*(q2.y-q0.y) - (q2.x-q0.x)*(q1.y-q0.y) < 0) tri(&q0, &q2, &q1, m->t[t][3]);
      else tri(&q0, &q1, &q2, m->t[t][3]);
    }
  }
}
'''+src[A][b:]
rep(A,'static void game_mesh(const uint8_t *d){','''#define NEARZ 0.4f   /* di bawah ~0.37 kedalaman 16.16 di tri() meluap */
typedef struct { float x, y, z, l; } CV;
static P cam(const CV *v){
  const float iz = 1/v->z;
  const P p = { rw*0.5f + v->x*(1.3f*H)*ss*iz, rh*0.5f - v->y*(1.3f*H)*ss*iz, iz, v->l, v->z };
  return p;
}
static void face_n(const float *a, const float *b, const float *c, float *n){
  const float e[3] = {b[0]-a[0],b[1]-a[1],b[2]-a[2]}, g[3] = {c[0]-a[0],c[1]-a[1],c[2]-a[2]};
  n[0] = e[1]*g[2]-e[2]*g[1]; n[1] = e[2]*g[0]-e[0]*g[2]; n[2] = e[0]*g[1]-e[1]*g[0];
  const float s = 1/(sqrtf(n[0]*n[0] + n[1]*n[1] + n[2]*n[2]) + 1e-12f);
  n[0] *= s; n[1] *= s; n[2] *= s;
}
static float lit(const float *n){ const float l = -0.4f*n[0] + 0.6f*n[1] - 0.69f*n[2]; return 3 + 16*(l < 0 ? 0 : l); }
static void game_mesh(const uint8_t *d){''')
# 2D
rep(A,'static float g_ms, g_tx;','''static float g_ms, g_tx;
static void rect2(int x, int y, int w, int h, uint8_t col){
  int x1 = x + w, y1 = y + h;
  if(x < 0) x = 0;
  if(y < 0) y = 0;
  if(x1 > W) x1 = W;
  if(y1 > H) y1 = H;
  for(; y < y1 && x < x1; y++) memset(fb + y*W + x, col, (size_t)(x1 - x));
}
static void draw_2d(const uint8_t *p, int len, int n){
  static const uint16_t AZ[26] = { 025755,065656,034443,065556,074647,074644,034553,055755,072227,011152,055655,044447,057755,
    065555,025552,065644,025573,065655,034216,072222,055557,055552,055775,055255,055222,071247 };
  static const uint16_t D[10] = { 0x7B6F,0x2C97,0x73E7,0x73CF,0x5BC9,0x79CF,0x79EF,0x7249,0x7BEF,0x7BCF };
  const uint8_t *end = p + len;
  while(n-- > 0 && p + 8 <= end){
    const int col = p[1] < NMAT ? p[1]*20 + 19 : p[1] == 12 ? 240 : 241;
    const int x = (int16_t)(p[2] | (p[3] << 8))*W/480, y = (int16_t)(p[4] | (p[5] << 8))*H/320;
    if(p[0] == 0){
      if(p + 10 > end) return;
      rect2(x, y, (p[6] | (p[7] << 8))*W/480, (p[8] | (p[9] << 8))*H/320, col); p += 10;
    } else if(p[0] == 1){
      const int sz = p[6] < 1 ? 1 : p[6] > 12 ? 12 : p[6], nc = p[7];
      if(p + 8 + nc > end) return;
      for(int i = 0; i < nc; i++){
        const int c = p[8+i] & ~((p[8+i] >= 'a') ? 32 : 0);
        const uint16_t g = c >= 'A' && c <= 'Z' ? AZ[c-'A'] : c >= '0' && c <= '9' ? D[c-'0'] : 0;
        for(int k = 0; k < 15; k++) if(g & (0x4000 >> k)) rect2(x + i*4*sz + k%3*sz, y + k/3*sz, sz, sz, col);
      }
      p += 8 + nc;
    } else return;
  }
}''')
rep(A,'memcpy(sc, sc_buf, sizeof sc);','memcpy(sc, sc_buf, sizeof sc);\n  static uint8_t s2[G2]; const int n2 = sc_2n, l2 = sc_2len; memcpy(s2, sc_2d, sizeof s2);')
rep(A,'  if(fl & 1) for(int y = 0; y < H; y++){','  draw_2d(s2, l2, n2);\n  if(fl & 1) for(int y = 0; y < H; y++){')

# ---------- contoh di Hindari Batu ----------
rep(G,'agRock[i].a, 0, agRock[i].a * 0.7f);','agRock[i].a, 0, agRock[i].a * 0.7f, 1, GPU_TOON);')
rep(G,'12.0f - fmodf(agDist + i * 3.5f, 14.0f));','12.0f - fmodf(agDist + i * 3.5f, 14.0f), 0, 0, 0, 1, GPU_GLOW);')
rep(G,'  return gpuSubmit(payload);','''  if(agDeadAt){ gpuRect(120, 130, 240, 60, GPU_BG); gpuText(136, 145, 6, "GAME OVER"); }
  return gpuSubmit(payload);''')

for p,s in src.items(): open(p,'w',encoding='utf-8',newline='').write(s)
print('AGPU_V2 terpasang.')
