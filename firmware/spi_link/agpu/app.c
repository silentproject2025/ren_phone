/* agpu: penampil model .obj (cahaya halus + kabut) di Luckfox. Model: berkas .obj / .stl di folder 3D (folder lama .sgpu tetap dibaca).
 * HAN/TAR = ganti model, LIHAT = tegakkan model (sumbu Z ke atas), stik = putar/zoom, geser = putar. -hs N, -spihz N, -ppm FILE, -obj FILE. */
#include <string.h>
#include <math.h>
#include <dirent.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdint.h>
static void scene_rx(const uint8_t *p, uint16_t len);   /* AGPU_GAME_V1 */
#define VTX_RX_HOOK(p, len) scene_rx(p, len)
#include "vtx.h"
#include "vtx_hd.h"
static int W = VF_W, H = VF_H;   /* AGPU_HD_V1: 480x320 kalau HP memintanya */
#include <stdlib.h>
#define MV 150000      /* posisi di file */
#define MT 150000      /* segitiga */
#define MS 250000      /* titik sesudah dipecah di sudut tajam */
#define NMAT 11
typedef struct { float x, y, iz, l, z, u, v; } P;   /* AGPU_V3 */
static float R[MV][3], V[MS][3], N[MS][3], Kd[NMAT][3]; static int T[MT][3], M[MT], src[MS], head[MV], link_[MS], nr, nv, nt, nmat, zup;
static char mname[NMAT][64];
static P pv[MS]; static uint16_t dep[VFH_W*VFH_H*4], pal[256]; static uint8_t out[2][VFH_W*VFH_H], *fb;
static char files[32][272]; static int nfile, cur;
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
/* bahan: newmtl + Kd. Lebih dari 10 bahan: sisanya ikut warna bawaan */
static void load_mtl(const char *obj, const char *name){
  char path[600], line[256], w[64]; const char *sl = strrchr(obj, '/');
  snprintf(path, sizeof path, "%.*s%s", sl ? (int)(sl-obj+1) : 0, obj, name);
  FILE *f = fopen(path, "r"); if(!f) return;
  int m = -1;
  while(fgets(line, sizeof line, f)){
    char *p = line + strspn(line, " \t"); float a, b, c;
    if(sscanf(p, "newmtl %63s", w) == 1){ m = -1; if(nmat < NMAT){ m = nmat++; strcpy(mname[m], w); } }
    else if(m >= 0 && sscanf(p, "Kd %f %f %f", &a, &b, &c) == 3){
      Kd[m][0] = a < 0 ? 0 : a > 1 ? 1 : a; Kd[m][1] = b < 0 ? 0 : b > 1 ? 1 : b; Kd[m][2] = c < 0 ? 0 : c > 1 ? 1 : c;
    }
  }
  fclose(f);
}
/* pusatkan, skala ke radius 1.5, lalu normal halus; titik dipecah kalau sudut antar muka > 50 derajat */
static void finish(void){
  float lo[3] = {1e30f,1e30f,1e30f}, hi[3] = {-1e30f,-1e30f,-1e30f}, r = 1e-9f;
  for(int i = 0; i < nr; i++) for(int k = 0; k < 3; k++){ if(R[i][k] < lo[k]) lo[k] = R[i][k]; if(R[i][k] > hi[k]) hi[k] = R[i][k]; }
  for(int i = 0; i < nr; i++){
    for(int k = 0; k < 3; k++) R[i][k] -= (lo[k]+hi[k])*0.5f;
    const float d = sqrtf(R[i][0]*R[i][0] + R[i][1]*R[i][1] + R[i][2]*R[i][2]); if(d > r) r = d;
    head[i] = -1;
  }
  for(int i = 0; i < nr; i++) for(int k = 0; k < 3; k++) R[i][k] *= 1.5f/r;
  static float first[MS][3]; nv = 0;
  for(int t = 0; t < nt; t++){
    const float *a = R[T[t][0]], *b = R[T[t][1]], *c = R[T[t][2]];
    const float e[3] = {b[0]-a[0],b[1]-a[1],b[2]-a[2]}, g[3] = {c[0]-a[0],c[1]-a[1],c[2]-a[2]};
    float n[3] = { e[1]*g[2]-e[2]*g[1], e[2]*g[0]-e[0]*g[2], e[0]*g[1]-e[1]*g[0] }, u[3];
    const float len = sqrtf(n[0]*n[0] + n[1]*n[1] + n[2]*n[2]) + 1e-20f;
    for(int k = 0; k < 3; k++) u[k] = n[k]/len;
    for(int j = 0; j < 3; j++){
      const int p = T[t][j]; int v = head[p];
      while(v >= 0 && first[v][0]*u[0] + first[v][1]*u[1] + first[v][2]*u[2] < 0.64f) v = link_[v];
      if(v < 0){
        if(nv >= MS) v = head[p];
        if(v < 0){
          v = nv < MS ? nv++ : 0; src[v] = p; link_[v] = head[p]; head[p] = v;
          for(int k = 0; k < 3; k++){ V[v][k] = R[p][k]; N[v][k] = 0; first[v][k] = u[k]; }
        }
      }
      for(int k = 0; k < 3; k++) N[v][k] += n[k];
      T[t][j] = v;
    }
  }
  for(int i = 0; i < nv; i++){
    const float d = sqrtf(N[i][0]*N[i][0] + N[i][1]*N[i][1] + N[i][2]*N[i][2]) + 1e-12f;
    for(int k = 0; k < 3; k++) N[i][k] /= d;
  }
}
/* STL tidak berbagi titik: gabungkan titik yang sama lewat tabel hash supaya bisa dihaluskan */
#define HS (1 << 19)
static int hash_[HS];
static int weld(const float *v){
  uint32_t k[3]; memcpy(k, v, 12);
  uint32_t h = ((k[0]*73856093u) ^ (k[1]*19349663u) ^ (k[2]*83492791u));
  for(h = (h ^ (h >> 15)) & (HS-1); hash_[h]; h = (h+1) & (HS-1)) if(!memcmp(R[hash_[h]-1], v, 12)) return hash_[h]-1;
  if(nr >= MV) return -1;
  memcpy(R[nr], v, 12); hash_[h] = nr+1; return nr++;
}
static void stl_tri(float v[3][3], int *cut_){
  int id[3];
  for(int j = 0; j < 3; j++){
    const int up = !zup;                                  /* STL umumnya sumbu Z ke atas */
    const float w[3] = { v[j][0] + 0.0f, (up ? v[j][2] : v[j][1]) + 0.0f, (up ? v[j][1] : -v[j][2]) + 0.0f };
    id[j] = weld(w);
  }
  if(nt >= MT || id[0] < 0 || id[1] < 0 || id[2] < 0){ *cut_ = 1; return; }
  T[nt][0] = id[0]; T[nt][1] = id[2]; T[nt][2] = id[1]; M[nt] = 0; nt++;
}
static int load_stl(const char *path){
  FILE *f = fopen(path, "rb"); if(!f) return -1;
  unsigned char hd[84]; float v[3][3]; int cut_ = 0; nr = nt = 0; def_mat(); memset(hash_, 0, sizeof hash_);
  const size_t got = fread(hd, 1, 84, f);
  fseek(f, 0, SEEK_END); const long size = ftell(f);
  uint32_t n = 0; if(got == 84) memcpy(&n, hd+80, 4);
  if(got == 84 && (uint64_t)size == 84 + (uint64_t)n*50){             /* biner */
    unsigned char rec[50]; fseek(f, 84, SEEK_SET);
    for(uint32_t i = 0; i < n && fread(rec, 1, 50, f) == 50; i++){ memcpy(v, rec+12, 36); stl_tri(v, &cut_); }
  } else {                                                              /* teks */
    char line[256]; int c = 0; rewind(f);
    while(fgets(line, sizeof line, f))
      if(sscanf(line, " vertex %f %f %f", &v[c][0], &v[c][1], &v[c][2]) == 3 && ++c == 3){ stl_tri(v, &cut_); c = 0; }
  }
  fclose(f);
  if(!nt) return -1;
  finish(); pal_init();
  printf("model %s: %d titik, %d segitiga%s\n", path, nv, nt, cut_ ? " (TERPOTONG)" : ""); return 0;
}
/* OBJ: tangan kanan -> z dibalik; urutan muka (a,c,b) menghadap keluar */
static int load(const char *path){
  const size_t len = strlen(path);
  if(len > 4 && !strcasecmp(path+len-4, ".stl")) return load_stl(path);
  FILE *f = fopen(path, "r"); if(!f) return -1;
  char line[4096], w[256]; int mat = 0, cut_ = 0; nr = nt = 0; def_mat();
  while(fgets(line, sizeof line, f)){
    if(line[0] == 'v' && line[1] == ' '){
      float x, y, z;
      if(nr < MV && sscanf(line+2, "%f %f %f", &x, &y, &z) == 3){
        R[nr][0] = x; R[nr][1] = zup ? z : y; R[nr][2] = zup ? y : -z; nr++;      /* zup: putar -90 di X */
      } else cut_ = 1;
    } else if(line[0] == 'f' && line[1] == ' '){
      int first = -1, prev = -1; char *save = NULL;
      for(char *p = strtok_r(line+2, " \t\r\n", &save); p; p = strtok_r(NULL, " \t\r\n", &save)){
        int i = atoi(p); i = i < 0 ? nr + i : i - 1; if(i < 0 || i >= nr) continue;
        if(first < 0) first = i;
        else if(prev >= 0){ if(nt < MT){ T[nt][0] = first; T[nt][1] = i; T[nt][2] = prev; M[nt] = mat; nt++; } else cut_ = 1; prev = i; }
        else prev = i;
      }
    } else if(sscanf(line, "mtllib %255[^\r\n]", w) == 1) load_mtl(path, w);
    else if(sscanf(line, "usemtl %255s", w) == 1){
      mat = 0; for(int m = 1; m < nmat; m++) if(!strncmp(mname[m], w, 63)) mat = m;
    }
  }
  fclose(f);
  if(!nt) return -1;
  finish(); pal_init();
  printf("model %s: %d titik, %d segitiga, %d bahan%s\n", path, nv, nt, nmat-1, cut_ ? " (TERPOTONG)" : ""); return 0;
}
static void donut(void){
  nr = nt = 0; def_mat();
  for(int i = 0; i < 48; i++) for(int j = 0; j < 24; j++){
    const float a = i*6.2831853f/48, b = j*6.2831853f/24, r = 1.0f + 0.42f*cosf(b);
    R[nr][0] = r*cosf(a); R[nr][1] = 0.42f*sinf(b); R[nr][2] = r*sinf(a); nr++;
    const int p = i*24+j, q = i*24+(j+1)%24, s = ((i+1)%48)*24+(j+1)%24, u = ((i+1)%48)*24+j;
    T[nt][0] = p; T[nt][1] = q; T[nt][2] = s; M[nt] = 0; nt++;
    T[nt][0] = p; T[nt][1] = s; T[nt][2] = u; M[nt] = 0; nt++;
  }
  finish(); pal_init();
}
static void next_model(int d){
  for(int k = 0; k < nfile; k++){ cur = (cur + d + nfile) % nfile; if(!load(files[cur])) return; printf("gagal: %s\n", files[cur]); }
  donut();
}
static void scan1(const char *dir, const char *pre){
  DIR *d = opendir(dir); if(!d) return;
  struct dirent *e;
  while((e = readdir(d)) && nfile < 32){ const size_t n = strlen(e->d_name); if(n > 4 && (!strcasecmp(e->d_name+n-4, ".obj") || !strcasecmp(e->d_name+n-4, ".stl"))) snprintf(files[nfile++], sizeof files[0], "%s%s", pre, e->d_name); }
  closedir(d);
}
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
/* Satu garis batas: piksel latar/lantai di baris p yang bersebelahan dengan model di baris p+side.
 * Panjang anak tangga menentukan gradasinya (seperti MLAA), bukan cuma satu piksel di sudut. */
static void aa_line(const uint8_t *src, int p, int side, int step, int len){
  for(int i = 1; i < len-1; ){
    if(src[p+i*step] < 220 || src[p+side+i*step] >= 220){ i++; continue; }
    int e = i; while(e < len-1 && src[p+e*step] >= 220 && src[p+side+e*step] < 220) e++;
    const int n = e - i, lo = src[p+(i-1)*step] < 220, hi = src[p+e*step] < 220;
    for(int k = 0; k < n; k++){
      float a = 0, z = 0;
      if(lo) a = 0.5f - (k + 0.5f)/n;
      if(hi) z = 0.5f - (n - k - 0.5f)/n;
      const float w = a > z ? a : z;
      if(w > 0.03f) fb[p+i*step+k*step] = mix(fb[p+i*step+k*step], src[p+side+(i+k)*step], w);
    }
    i = e;
  }
}
/* AGPU_BOX_V1: hanya kotak model yang dibersihkan, di-AA, dan diperkecil. Di luar kotak, buffer tetap latar. */
typedef struct { int x0, y0, x1, y1, w; } Box;       /* w = lebar buffer saat ditulis, 0 = belum pernah */
static void box_clear(void *buf, size_t el, const Box *b, int w, int h, int val){
  if(b->w != w){ memset(buf, val, (size_t)w*h*el); return; }
  for(int y = b->y0; y < b->y1; y++) memset((uint8_t *)buf + ((size_t)y*w + b->x0)*el, val, (size_t)(b->x1 - b->x0)*el);
}
static void aa_edges(const Box *r){
  static uint8_t src[VFH_W*VFH_H];
  const int rows = r->y1 - r->y0, cols = r->x1 - r->x0;
  for(int y = r->y0; y < r->y1; y++) memcpy(src + y*W + r->x0, fb + y*W + r->x0, (size_t)cols);
  for(int y = r->y0 ? r->y0 : 1; y < r->y1 && y < H-1; y++){ aa_line(src, y*W + r->x0, -W, 1, cols); aa_line(src, y*W + r->x0, W, 1, cols); }
  for(int x = r->x0 ? r->x0 : 1; x < r->x1 && x < W-1; x++){ aa_line(src, r->y0*W + x, -1, W, rows); aa_line(src, r->y0*W + x, 1, W, rows); }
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
static void draw(unsigned fps){
  static Box bfb[2], bbig, bdep;
  ss = aa_mode == 1 ? 2 : 1; rw = W*ss; rh = H*ss; rb = ss == 2 ? big : fb;
  Box *bf = &bfb[fb == out[1]];
  for(int i = 0; i < nv; i++){
    const float *n = N[i];
    const float x = n[0]*cyw + n[2]*syw, z0 = -n[0]*syw + n[2]*cyw, y = n[1]*cpt - z0*spt, z = n[1]*spt + z0*cpt;
    float d = -0.4f*x + 0.6f*y - 0.69f*z; if(d < 0) d = 0;
    pv[i] = proj(V[i][0], V[i][1], V[i][2], 3 + 16*d);
  }
  P fl[36][4]; int nf = 0;
  if(!no_floor) for(int z = -3; z < 3; z++) for(int x = -3; x < 3; x++, nf++){
    const float a = x*0.8f, b = z*0.8f, l = 0;
    fl[nf][0] = proj(a,-1.6f,b+0.8f,l); fl[nf][1] = proj(a+0.8f,-1.6f,b+0.8f,l); fl[nf][2] = proj(a+0.8f,-1.6f,b,l); fl[nf][3] = proj(a,-1.6f,b,l);
  }
  /* kotak gambar sekarang, dalam piksel keluaran (margin 3 untuk AA) */
  float lx = 1e9f, ly = 1e9f, hx = -1e9f, hy = -1e9f;
#define GROW(p) do{ if((p).x < lx) lx = (p).x; if((p).x > hx) hx = (p).x; if((p).y < ly) ly = (p).y; if((p).y > hy) hy = (p).y; }while(0)
  for(int i = 0; i < nv; i++) GROW(pv[i]);
  for(int i = 0; i < nf; i++) for(int k = 0; k < 4; k++) GROW(fl[i][k]);
#undef GROW
#define CL(v, m) ((int)((v) < 0 ? 0 : (v) > (m) ? (m) : (v)))
  const Box cur_ = { CL(lx/ss - 3, W), CL(ly/ss - 3, H), CL(hx/ss + 4, W), CL(hy/ss + 4, H), W };
#undef CL
  const Box curb = { cur_.x0*ss, cur_.y0*ss, cur_.x1*ss, cur_.y1*ss, rw };
  /* bersihkan sisa frame sebelumnya */
  box_clear(dep, sizeof dep[0], &bdep, rw, rh, 0);
  if(ss == 2){ box_clear(big, 1, &bbig, rw, rh, 240); bbig = curb; if(bf->w != W) memset(fb, 240, (size_t)W*H); }
  else box_clear(fb, 1, bf, W, H, 240);
  for(int y = 40; y < 80; y++) memset(fb + y*W, 240, 48);   /* area angka FPS */
  bdep = curb;
  for(int t = 0; t < nt; t++) tri(&pv[T[t][0]], &pv[T[t][1]], &pv[T[t][2]], M[t]);
  for(int i = 0; i < nf; i++){
    const int fm = ((i%6 - 3 + i/6 - 3)&1) ? -2 : -1;
    tri(&fl[i][0], &fl[i][1], &fl[i][2], fm); tri(&fl[i][0], &fl[i][2], &fl[i][3], fm);
  }
  if(ss == 2){
    Box u = cur_;   /* gabungan: hapus juga jejak lama di buffer keluaran ini */
    if(bf->w == W){ if(bf->x0 < u.x0) u.x0 = bf->x0; if(bf->y0 < u.y0) u.y0 = bf->y0; if(bf->x1 > u.x1) u.x1 = bf->x1; if(bf->y1 > u.y1) u.y1 = bf->y1; }
    downsample(&u);
  } else if(aa_mode == 0) aa_edges(&cur_);
  *bf = cur_;
  /* angka FPS di bawah tombol kembali HP */
  if(aa_mode != 2){
    const uint16_t g = aa_mode ? 0x79CF : 0x2BED;
    for(int k = 0; k < 2; k++) for(int i = 0; i < 15; i++) if(g & (0x4000 >> i))      /* "AA" atau "SS" di bawah FPS */
      for(int y = 0; y < 3; y++) memset(fb + (62 + i/3*3 + y)*W + 4 + k*12 + i%3*3, 241, 3);
  }
  static const uint16_t F[10] = { 0x7B6F,0x2C97,0x73E7,0x73CF,0x5BC9,0x79CF,0x79EF,0x7249,0x7BEF,0x7BCF };
  char s[12]; snprintf(s, sizeof s, "%u", fps);
  for(int k = 0; s[k] && k < 3; k++) for(int i = 0; i < 15; i++) if(F[s[k]-'0'] & (0x4000 >> i))
    for(int y = 0; y < 3; y++) memset(fb + (42 + i/3*3 + y)*W + 4 + k*12 + i%3*3, 241, 3);
}
/* AGPU_API_V1: perintah gambar dari S3 (lihat firmware/phone/agpu_s3.h). */
#define GM 32   /* AGPU_V2 */
#define GD 160
#define G2 384
typedef struct { uint8_t nv, nt; float v[128][3]; uint8_t t[200][4]; } Mesh;
static Mesh gmesh[GM];
static pthread_mutex_t sc_mx = PTHREAD_MUTEX_INITIALIZER;
static uint8_t sc_2d[G2]; static int sc_2n, sc_2len;
static uint8_t sc_buf[GD*12 + 8*7], sc_col[33], sc_nd, sc_nt, sc_fl, sc_pitch, sc_dist; static int sc_on;
static uint8_t tex[4][1024];
static void scene_rx(const uint8_t *p, uint16_t len){
  if(len < 67 || p[26] != 'A' || p[27] != 'G' || p[28] > GD || p[29] > 8) return;
  const uint8_t *h = p + 26, *o = h + 41, *end = p + len;
  if(h[7] < GM){
    if(o + 2 > end) return;
    const int nv = o[0], nt = o[1]; o += 2;
    if(nv > 128 || nt > 200 || o + nv*6 + nt*4 > end) return;
    static Mesh m; memset(&m, 0, sizeof m); m.nv = nv; m.nt = nt;
    for(int i = 0; i < nv*3; i++, o += 2) m.v[i/3][i%3] = (int16_t)(o[0] | (o[1] << 8))/256.0f;
    memcpy(m.t, o, nt*4); o += nt*4;
    for(int i = 0; i < nt; i++) if(m.t[i][0] >= nv || m.t[i][1] >= nv || m.t[i][2] >= nv || m.t[i][3] >= NMAT) return;
    if(memcmp(&gmesh[h[7]], &m, sizeof m)){ pthread_mutex_lock(&sc_mx); gmesh[h[7]] = m; pthread_mutex_unlock(&sc_mx); }   /* hanya ditulis kalau berubah */
  }
  const size_t n = h[2]*12 + h[3]*7;
  if(o + n > end) return;
  pthread_mutex_lock(&sc_mx);
  sc_nd = h[2]; sc_nt = h[3]; sc_fl = h[4]; sc_pitch = h[5]; sc_dist = h[6]; memcpy(sc_col, h + 8, 33); memcpy(sc_buf, o, n);
  sc_2n = 0; sc_2len = 0;
  const uint8_t *x = o + n;
  if(x + 514 <= end && x[0] == 'T' && x[1] < 4){
    for(int i = 0; i < 512; i++){ const int a = x[2+i] & 15, b = x[2+i] >> 4; tex[x[1]][i*2] = a < NMAT ? a : 0; tex[x[1]][i*2+1] = b < NMAT ? b : 0; }
    x += 514;
  }
  if(x + 2 <= end && x[0] == 'X'){
    const size_t len2 = (size_t)(end - (x + 2));
    sc_2n = x[1]; sc_2len = (int)(len2 > G2 ? G2 : len2); memcpy(sc_2d, x + 2, sc_2len);
  }
  pthread_mutex_unlock(&sc_mx);
  __atomic_store_n(&sc_on, 1, __ATOMIC_RELEASE);
}
static uint8_t col_now[33];
static int game_pal_dirty(void){
  pthread_mutex_lock(&sc_mx); const int d = memcmp(col_now, sc_col, 33) != 0; pthread_mutex_unlock(&sc_mx); return d;
}
static void game_pal(void){
  pthread_mutex_lock(&sc_mx); memcpy(col_now, sc_col, 33); pthread_mutex_unlock(&sc_mx);
  def_mat(); for(int m = 0; m < NMAT; m++) for(int k = 0; k < 3; k++) Kd[m][k] = col_now[m*3+k]/255.0f;
  pal_init();
}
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
static void game_mesh(const uint8_t *d){
  if(d[0] >= GM) return;
  const Mesh *m = &gsnap[d[0]];
  const float sc = d[1]/64.0f, ya = (int8_t)d[8]/40.0f, pi = (int8_t)d[9]/40.0f, ro = (int8_t)d[10]/40.0f;
  float pos[3]; for(int k = 0; k < 3; k++) pos[k] = (int16_t)(d[2+k*2] | (d[3+k*2] << 8))/256.0f;
  const float cr = cosf(ro), sr = sinf(ro), cp = cosf(pi), sp = sinf(pi), cy = cosf(ya), sy = sinf(ya);
  static float w[128][3];
  for(int i = 0; i < m->nv; i++){
    const float x0 = m->v[i][0]*sc, y0 = m->v[i][1]*sc, z0 = m->v[i][2]*sc;
    const float x1 = x0*cr - y0*sr, y1 = x0*sr + y0*cr, y2 = y1*cp - z0*sp, z2 = y1*sp + z0*cp;
    w[i][0] = x1*cy + z2*sy + pos[0]; w[i][1] = y2 + pos[1]; w[i][2] = -x1*sy + z2*cy + pos[2];
  }
  const float ey = -camz*spt, ez = -camz*cpt;   /* posisi kamera di dunia */
  const int sh = d[11] & 15, ti = (d[11] >> 4) - 1;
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
static float g_ms, g_tx;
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
}
static void draw_game(unsigned fps){
  static uint8_t sc[sizeof sc_buf];
  pthread_mutex_lock(&sc_mx);
  const int nd = sc_nd, nn = sc_nt, fl = sc_fl; const float pitch = (int8_t)sc_pitch/40.0f, dist = sc_dist/16.0f;
  memcpy(sc, sc_buf, sizeof sc);
  static uint8_t s2[G2]; const int n2 = sc_2n, l2 = sc_2len; memcpy(s2, sc_2d, sizeof s2);
  memcpy(gsnap, gmesh, sizeof gsnap);
  memcpy(tsnap, tex, sizeof tsnap);
  pthread_mutex_unlock(&sc_mx);
  ss = (fl & 2) ? 2 : 1; rw = W*ss; rh = H*ss; rb = ss == 2 ? big : fb;
  cyw = 1; syw = 0; cpt = cosf(pitch); spt = sinf(pitch); camz = dist;
  memset(rb, 240, (size_t)rw*rh); memset(dep, 0, (size_t)rw*rh*sizeof dep[0]);
  for(int i = 0; i < nd; i++) game_mesh(sc + i*12);
  if(ss == 2){ const Box all = { 0, 0, W, H, W }; downsample(&all); }   /* angka HUD digambar sesudahnya */
  if(g_ms > 0){ number(6, 108, (unsigned)(g_ms + 0.5f), 4); number(6, 136, (unsigned)(g_tx + 0.5f), 4); }
  glyph(6, 44, 0x79E4, 4); glyph(22, 44, 0x7BE4, 4); glyph(38, 44, 0x79CF, 4);   /* FPS */
  number(6, 70, fps, 6);
  for(int i = 0; i < nn; i++){   /* angka kiriman S3, koordinat 480x320 */
    const uint8_t *t = sc + nd*12 + i*7;
    const int x = (t[0] | (t[1] << 8))*W/480, y = (t[2] | (t[3] << 8))*H/320, sz = t[4];
    if(sz >= 1 && sz <= 8 && x + 5*4*sz < W && y + 5*sz < H) number(x, y, t[5] | (t[6] << 8), sz);
  }
  draw_2d(s2, l2, n2);
  if(fl & 1) for(int y = 0; y < H; y++){                       /* kena: bingkai */
    if(y < 6 || y >= H-6) memset(fb + y*W, 241, W);
    else { memset(fb + y*W, 241, 6); memset(fb + y*W + W-6, 241, 6); }
  }
}
static void *tx_thread(void *a){
  (void)a;
  for(int s = 0;; s ^= 1){ sem_wait(&s_full); const double t0 = now_s(); if(!(W == VFH_W ? vtx_send_hd(out[s], pal) : vtx_send(out[s], pal))){ tx_us += (unsigned)((now_s()-t0)*1e6); sent++; t_ok = now_s(); } else usleep(20000); sem_post(&s_free); }
  return NULL;
}
int main(int argc, char **argv){
  for(int i = 1; i < argc; i++) if(!strcmp(argv[i], "-nofloor")) no_floor = 1;
  for(int i = 1; i < argc; i++) if(!strcmp(argv[i], "-hd")){ W = VFH_W; H = VFH_H; }   /* uji render: -hd -ppm FILE */
  uint32_t hz = 40000000; int gpio = 54; const char *ppm = NULL, *obj = NULL;
  for(int i = 1; i+1 < argc; i++){
    if(!strcmp(argv[i], "-hs")) gpio = atoi(argv[i+1]);
    else if(!strcmp(argv[i], "-spihz")) hz = (uint32_t)strtoul(argv[i+1], NULL, 0);
    else if(!strcmp(argv[i], "-ppm")) ppm = argv[i+1];
    else if(!strcmp(argv[i], "-obj")) obj = argv[i+1];
    else if(!strcmp(argv[i], "-aa")) aa_mode = atoi(argv[i+1]) % 3;
  }
  scan1(".", ""); scan1("3D", "3D/"); scan1(".sgpu", ".sgpu/");
  if(!obj || load(obj)){ cur = -1; if(nfile) next_model(1); else donut(); }
  else for(int i = 0; i < nfile; i++) if(!strcmp(files[i], obj)) cur = i;   /* AGPU_PICK_V1: ganti model lanjut dari pilihan */
  float yaw = 0.3f, pitch = -0.45f; fb = out[0];
  if(ppm && getenv("AGPU_SCENE")){   /* uji: AGPU_SCENE=paket.bin */
    static uint8_t pk[SL_PAYLOAD]; uint16_t n; FILE *g = fopen(getenv("AGPU_SCENE"), "rb"); if(!g) return 1;
    while(fread(&n, 2, 1, g) == 1 && n <= sizeof pk && fread(pk, 1, n, g) == n) scene_rx(pk, n);
    fclose(g); game_pal(); draw_game(123);
    FILE *o = fopen(ppm, "wb"); if(!o) return 1;
    fprintf(o, "P6 %d %d 255\n", W, H);
    for(int i = 0; i < W*H; i++){ const uint16_t c = pal[fb[i]]; const unsigned char px[3] = { (unsigned char)((c>>11)*255/31), (unsigned char)(((c>>5)&63)*255/63), (unsigned char)((c&31)*255/31) }; fwrite(px, 1, 3, o); }
    fclose(o); return 0;
  }
  cyw = cosf(yaw); syw = sinf(yaw); cpt = cosf(pitch); spt = sinf(pitch);
  if(ppm){
    const double a = now_s(); for(int i = 0; i < 100; i++) draw(30);
    printf("%.2f ms\n", (now_s()-a)*10);
    FILE *o = fopen(ppm, "wb"); if(!o) return 1;
    fprintf(o, "P6 %d %d 255\n", W, H);
    for(int i = 0; i < W*H; i++){ const uint16_t c = pal[fb[i]]; const unsigned char p[3] = { (unsigned char)((c>>11)*255/31), (unsigned char)(((c>>5)&63)*255/63), (unsigned char)((c&31)*255/31) }; fwrite(p, 1, 3, o); }
    fclose(o); return 0;
  }
  if(vtx_open("/dev/spidev0.0", hz, gpio) < 0) return 1;
  sem_init(&s_free, 0, 2); sem_init(&s_full, 0, 0);
  pthread_t th; if(pthread_create(&th, NULL, tx_thread, NULL)) return 1;
  double last = now_s(), rep = last; t_ok = last; unsigned sent0 = 0, fps = 0; uint16_t prev = 0;
  double rd_s = 0; unsigned rd_n = 0, tx0 = 0, pk0 = 0;   /* AGPU_PROF_V1 */
  for(int s = 0;; s ^= 1){
    sem_wait(&s_free);
    const int hd = (vtx_caps & VTX_CAP_HD) != 0;   /* AGPU_HD_V1 */
    if(hd != (W == VFH_W)){
      sem_wait(&s_free);                            /* pengirim diam dulu */
      W = hd ? VFH_W : VF_W; H = hd ? VFH_H : VF_H;
      sem_post(&s_free); t_ok = now_s();
    }
    no_floor = (vtx_caps & VTX_CAP_NOFLOOR) != 0;
    const double now = now_s(); float dt = (float)(now-last); last = now; if(dt > 0.1f) dt = 0.1f;
    const uint16_t b = vtx_buttons, rise = b & ~prev; prev = b;
    if(b & BTN_QUIT) return 0;
    if(__atomic_load_n(&sc_on, __ATOMIC_ACQUIRE)){   /* AGPU_GAME_V1: mode game, penampil model dilewati */
      static int ready; static double g_rd; static unsigned g_n, g_tx0;
      vtx_hd_rle = 1;
      if(now - t_ok > 8) return 1;
      if(!ready || game_pal_dirty()){ sem_wait(&s_free); game_pal(); sem_post(&s_free); ready = 1; t_ok = now_s(); }   /* pengirim diam dulu: palet ganti */
      fb = out[s]; { const double t0 = now_s(); draw_game(fps); g_rd += now_s() - t0; g_n++; } sem_post(&s_full);
      if(now - rep >= 1){ const unsigned n = sent; fps = (unsigned)((n-sent0)/(now-rep) + 0.5); sent0 = n; rep = now; static unsigned n1; const unsigned f = n - n1; n1 = n;
        g_ms = g_n ? (float)(g_rd*1000/g_n) : 0; g_tx = f ? (tx_us - g_tx0)/1000.0f/f : 0; g_rd = 0; g_n = 0; g_tx0 = tx_us;
        printf("agpu game: %u fps  gambar=%.1f ms  kirim=%.1f ms\n", fps, g_ms, g_tx);
        char line[200]; if(vtx_prof_line(line, sizeof line)) printf("agpu %s\n", line);
        fflush(stdout); }
      continue;
    }
    if(rise & BTN_OK) aa_mode = (aa_mode + 1) % 3;
    if(now - t_ok > 8) return 1;
    const int step = (rise & BTN_FIRE) ? 1 : (rise & BTN_USE) ? -1 : 0;
    if((nfile && step) || (nfile && (rise & BTN_MAP))){
      sem_wait(&s_free);                                  /* pengirim diam dulu: palet ikut ganti */
      if(rise & BTN_MAP){ zup = !zup; if(load(files[cur])) donut(); } else next_model(step);
      sem_post(&s_free); t_ok = now_s();
    }
    yaw += __atomic_exchange_n(&vtx_mouse_acc, 0, __ATOMIC_RELAXED)*0.008f + 0.3f*dt;
    pitch += __atomic_exchange_n(&vtx_mouse_y_acc, 0, __ATOMIC_RELAXED)*0.006f;
    if(b & (BTN_LEFT|BTN_SLEFT)) yaw -= 1.8f*dt;
    if(b & (BTN_RIGHT|BTN_SRIGHT)) yaw += 1.8f*dt;
    if(b & BTN_UP) camz -= 3*dt;
    if(b & BTN_DOWN) camz += 3*dt;
    camz = camz < 4 ? 4 : camz > 10 ? 10 : camz;
    pitch = pitch < -1.1f ? -1.1f : pitch > 0.2f ? 0.2f : pitch;
    cyw = cosf(yaw); syw = sinf(yaw); cpt = cosf(pitch); spt = sinf(pitch);
    fb = out[s]; { const double t0 = now_s(); draw(fps); rd_s += now_s() - t0; rd_n++; }
    sem_post(&s_full);
    if(now - rep >= 2){ const unsigned n = sent; fps = (unsigned)((n-sent0)/(now-rep) + 0.5); sent0 = n; rep = now; printf("agpu: %u fps, %d segitiga\n", fps, nt);
      const unsigned got = vtx_pkts - pk0, us = tx_us - tx0;
      static unsigned n0; const unsigned f = n - n0; n0 = n; pk0 = vtx_pkts; tx0 = tx_us;
      if(f && rd_n) printf("agpu prof/frame: render=%.1f ms  kirim=%.1f ms  paket=%.1f\n", rd_s*1000/rd_n, us/1000.0/f, (double)got/f);
      rd_s = 0; rd_n = 0;
      char line[200]; if(vtx_prof_line(line, sizeof line)) printf("agpu %s\n", line);
      fflush(stdout); }
  }
}
