// v3d_core.h -- inti 3D Viewer lokal ESP32-S3 (C++ murni, bisa diuji di PC): muat STL/OBJ + rasterizer. // V3D_S3_V1
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define V3D_MAXV 6000
#define V3D_MAXT 8000
#define V3D_HS   16384
#define V3D_HALUS  0
#define V3D_RATA   1
#define V3D_RANGKA 2
#define V3D_CREASE 0.64f      // cos ~50 derajat: sudut lebih tajam dari ini tetap bersiku   // V3D_ZBUF_V2
struct V3dModel { float v[V3D_MAXV][3]; int16_t n[V3D_MAXT][3]; int8_t cn[V3D_MAXT][3][3]; uint16_t t[V3D_MAXT][3]; int nv, nt; };
struct V3dWork  { int16_t x[V3D_MAXV], y[V3D_MAXV]; uint16_t z[V3D_MAXV];
                  uint16_t hs[V3D_HS]; uint32_t key[V3D_MAXV]; uint8_t shade[V3D_MAXT][3], vis[V3D_MAXT]; };
struct V3dBox   { int x0, y0, x1, y1; };

// ---- pemuat: titik dibulatkan ke kisi (grid^3); model terlalu besar otomatis disederhanakan ----
struct V3dLoad { V3dModel* m; V3dWork* w; float lo[3], sc; int grid; bool full; };
static int v3dVert(V3dLoad& L, const float* p){
  uint32_t q[3];
  for(int k = 0; k < 3; k++){ float f = (p[k] - L.lo[k]) * L.sc * (L.grid - 1) + 0.5f; q[k] = f > 0 ? (f < L.grid - 1 ? (uint32_t)f : L.grid - 1) : 0; }
  const uint32_t key = q[0] | (q[1] << 10) | (q[2] << 20);
  uint32_t h = (key * 2654435761u) >> 18;
  for(; L.w->hs[h]; h = (h + 1) & (V3D_HS - 1)) if(L.w->key[L.w->hs[h] - 1] == key) return L.w->hs[h] - 1;
  if(L.m->nv >= V3D_MAXV){ L.full = true; return 0; }
  const int i = L.m->nv++; L.w->hs[h] = i + 1; L.w->key[i] = key;
  for(int k = 0; k < 3; k++) L.m->v[i][k] = p[k];
  return i;
}
static void v3dTri(V3dLoad& L, int a, int b, int c){
  if(a == b || b == c || a == c) return;               // gepeng setelah disederhanakan
  if(L.m->nt >= V3D_MAXT){ L.full = true; return; }
  uint16_t* t = L.m->t[L.m->nt++]; t[0] = a; t[1] = b; t[2] = c;
}
// baris teks berikutnya (disalin supaya berakhiran nol)
static bool v3dLine(const char*& p, const char* end, char* out, int cap){
  if(p >= end) return false;
  int n = 0;
  while(p < end && *p != '\n'){ if(n < cap - 1) out[n++] = *p; p++; }
  if(p < end) p++;
  out[n] = 0; return true;
}
static bool v3dFloats(const char* s, float* f){
  for(int k = 0; k < 3; k++){ char* e; f[k] = strtof(s, &e); if(e == s || !isfinite(f[k])) return false; s = e; }
  return true;
}
// Satu lintasan file. pass 0 = cari batas; pass 1 = isi model. obj memakai map[] (indeks file -> indeks model).
static void v3dParse(const uint8_t* d, size_t len, bool obj, V3dLoad& L, int pass, float* hi, uint16_t* map, int mapCap){
  auto bound = [&](const float* f){ for(int k = 0; k < 3; k++){ if(f[k] < L.lo[k]) L.lo[k] = f[k]; if(f[k] > hi[k]) hi[k] = f[k]; } };
  uint32_t n = 0; if(len >= 84) memcpy(&n, d + 80, 4);
  if(!obj && len >= 84 && (uint64_t)n * 50 + 84 == len){          // STL biner
    for(uint32_t i = 0; i < n && !L.full; i++){
      float f[9]; memcpy(f, d + 84 + (size_t)i * 50 + 12, 36);
      bool ok = true; for(int k = 0; k < 9; k++) ok = ok && isfinite(f[k]);
      if(!ok) continue;
      if(!pass){ bound(f); bound(f + 3); bound(f + 6); }
      else { const int a = v3dVert(L, f), b = v3dVert(L, f + 3), c = v3dVert(L, f + 6); v3dTri(L, a, b, c); }
    }
    return;
  }
  const char* p = (const char*)d; const char* end = p + len; char ln[256];
  int nv = 0, c = 0, id[3];
  while(!L.full && v3dLine(p, end, ln, sizeof ln)){
    const char* s = ln; while(*s == ' ' || *s == '\t') s++;
    float f[3];
    if(!obj){                                                       // STL teks
      if(strncmp(s, "vertex", 6) || !v3dFloats(s + 6, f)) continue;
      if(!pass) bound(f); else { id[c] = v3dVert(L, f); if(++c == 3){ v3dTri(L, id[0], id[1], id[2]); c = 0; } }
    } else if(s[0] == 'v' && (s[1] == ' ' || s[1] == '\t')){
      if(!v3dFloats(s + 1, f)) f[0] = f[1] = f[2] = 0;
      if(!pass) bound(f); else if(nv < mapCap) map[nv] = v3dVert(L, f);
      nv++;
    } else if(pass && s[0] == 'f' && (s[1] == ' ' || s[1] == '\t')){
      int first = -1, prev = -1; s++;
      while(*s){
        char* e; long i = strtol(s, &e, 10); if(e == s) break;
        s = e; while(*s && *s != ' ' && *s != '\t') s++;              // lewati /vt/vn
        i = i < 0 ? nv + i : i - 1;
        if(i < 0 || i >= nv || i >= mapCap) continue;
        const int v = map[i];
        if(first < 0) first = v; else { if(prev >= 0) v3dTri(L, first, prev, v); prev = v; }
      }
    }
  }
}
// Normal per sudut: rata-rata (berbobot luas) muka tetangga yang sudutnya tidak tajam
static void v3dCorners(V3dModel* m){
  for(int i = 0; i < m->nt; i++) for(int c = 0; c < 3; c++) for(int k = 0; k < 3; k++) m->cn[i][c][k] = (int8_t)(m->n[i][k] / 258);
  int32_t* st = (int32_t*)calloc(m->nv + 1, sizeof(int32_t));
  uint16_t* adj = (uint16_t*)malloc((size_t)m->nt * 3 * sizeof(uint16_t));
  float* area = (float*)malloc((size_t)m->nt * sizeof(float));
  if(st && adj && area){
    for(int i = 0; i < m->nt; i++){
      const float *a = m->v[m->t[i][0]], *b = m->v[m->t[i][1]], *c = m->v[m->t[i][2]];
      const float e[3] = { b[0]-a[0], b[1]-a[1], b[2]-a[2] }, g[3] = { c[0]-a[0], c[1]-a[1], c[2]-a[2] };
      const float x = e[1]*g[2]-e[2]*g[1], y = e[2]*g[0]-e[0]*g[2], z = e[0]*g[1]-e[1]*g[0];
      area[i] = sqrtf(x*x + y*y + z*z);
      for(int k = 0; k < 3; k++) st[m->t[i][k]]++;
    }
    for(int v = 1; v <= m->nv; v++) st[v] += st[v-1];
    for(int i = 0; i < m->nt; i++) for(int k = 0; k < 3; k++) adj[--st[m->t[i][k]]] = i;
    for(int i = 0; i < m->nt; i++) for(int c = 0; c < 3; c++){
      const int v = m->t[i][c];
      const int16_t* f = m->n[i];
      float s[3] = { 0, 0, 0 };
      for(int j = st[v]; j < st[v+1]; j++){
        const int16_t* o = m->n[adj[j]];
        const float d = ((float)f[0]*o[0] + (float)f[1]*o[1] + (float)f[2]*o[2]) / (32767.0f * 32767.0f);
        if(d >= V3D_CREASE) for(int k = 0; k < 3; k++) s[k] += o[k] * area[adj[j]];
      }
      const float q = sqrtf(s[0]*s[0] + s[1]*s[1] + s[2]*s[2]);
      if(q > 0) for(int k = 0; k < 3; k++) m->cn[i][c][k] = (int8_t)(s[k] / q * 127);
    }
  }
  free(st); free(adj); free(area);
}
// map: buffer sementara (OBJ). Kembali false bila tidak ada segitiga. *simplified = model disederhanakan.
static bool v3dLoadMem(const uint8_t* d, size_t len, bool obj, V3dModel* m, V3dWork* w, uint16_t* map, int mapCap, bool* simplified){
  static const int GRID[] = { 1024, 96, 64, 48, 32, 24, 16 };
  V3dLoad L; L.m = m; L.w = w; L.full = false; float hi[3];
  for(int k = 0; k < 3; k++){ L.lo[k] = 1e30f; hi[k] = -1e30f; }
  v3dParse(d, len, obj, L, 0, hi, map, mapCap);
  float ext = 0; for(int k = 0; k < 3; k++) if(hi[k] - L.lo[k] > ext) ext = hi[k] - L.lo[k];
  if(!(ext > 0)) return false;
  L.sc = 1.0f / ext;
  int gi = 0;
  for(; gi < 7; gi++){
    L.grid = GRID[gi]; L.full = false; m->nv = m->nt = 0; memset(w->hs, 0, sizeof w->hs);
    v3dParse(d, len, obj, L, 1, hi, map, mapCap);
    if(!L.full) break;
  }
  *simplified = gi > 0;
  if(!m->nt) return false;
  // pusatkan, radius = 1
  float r = 1e-9f;
  for(int i = 0; i < m->nv; i++){
    float q = 0; for(int k = 0; k < 3; k++){ m->v[i][k] -= (L.lo[k] + hi[k]) * 0.5f; q += m->v[i][k] * m->v[i][k]; }
    if(q > r) r = q;
  }
  r = 1.0f / sqrtf(r);
  for(int i = 0; i < m->nv; i++) for(int k = 0; k < 3; k++) m->v[i][k] *= r;
  if(!obj) for(int i = 0; i < m->nv; i++){ const float y = m->v[i][1]; m->v[i][1] = m->v[i][2]; m->v[i][2] = -y; }   // STL: Z ke atas
  for(int i = 0; i < m->nt; i++){
    const float *a = m->v[m->t[i][0]], *b = m->v[m->t[i][1]], *c = m->v[m->t[i][2]];
    const float e[3] = { b[0]-a[0], b[1]-a[1], b[2]-a[2] }, g[3] = { c[0]-a[0], c[1]-a[1], c[2]-a[2] };
    const float n[3] = { e[1]*g[2]-e[2]*g[1], e[2]*g[0]-e[0]*g[2], e[0]*g[1]-e[1]*g[0] };
    const float q = sqrtf(n[0]*n[0] + n[1]*n[1] + n[2]*n[2]) + 1e-20f;
    for(int k = 0; k < 3; k++) m->n[i][k] = (int16_t)(n[k] / q * 32767);
  }
  v3dCorners(m);
  return true;
}

// ---- rasterizer: framebuffer 8-bit (0 = latar, 1..32 = terang), urut kedalaman per ember (tanpa z-buffer) ----
static inline void v3dSpanLine(uint8_t* fb, int W, int H, int x0, int y0, int x1, int y1, uint8_t c){
  const int dx = abs(x1-x0), dy = -abs(y1-y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1; int e = dx + dy;
  for(int guard = 0; guard < 2048; guard++){
    if((unsigned)x0 < (unsigned)W && (unsigned)y0 < (unsigned)H) fb[y0*W + x0] = c;
    if(x0 == x1 && y0 == y1) break;
    const int e2 = 2*e; if(e2 >= dy){ e += dy; x0 += sx; } if(e2 <= dx){ e += dx; y0 += sy; }
  }
}
// Segitiga dengan uji kedalaman per piksel; kedalaman dan terang diinterpolasi.
static inline float v3dClamp(float v, float lo, float hi){ return v < lo ? lo : v > hi ? hi : v; }
static void v3dFill(uint8_t* fb, uint16_t* zb, int W, int H, int x0, int y0, int x1, int y1, int x2, int y2,
                    int z0, int z1, int z2, int s0, int s1, int s2){
  int t;
#define SW(a,b) { t = a; a = b; b = t; }
  if(y0 > y1){ SW(y0,y1) SW(x0,x1) SW(z0,z1) SW(s0,s1) } if(y1 > y2){ SW(y1,y2) SW(x1,x2) SW(z1,z2) SW(s1,s2) }
  if(y0 > y1){ SW(y0,y1) SW(x0,x1) SW(z0,z1) SW(s0,s1) }
#undef SW
  if(y2 < 0 || y0 >= H) return;
  const float det = (float)(x1-x0)*(y2-y0) - (float)(x2-x0)*(y1-y0);
  if(det == 0) return;
  const float id = 1.0f / det;
  const float zx = ((float)(z1-z0)*(y2-y0) - (float)(z2-z0)*(y1-y0)) * id, zy = ((float)(z2-z0)*(x1-x0) - (float)(z1-z0)*(x2-x0)) * id;
  const float sx = ((float)(s1-s0)*(y2-y0) - (float)(s2-s0)*(y1-y0)) * id, sy = ((float)(s2-s0)*(x1-x0) - (float)(s1-s0)*(x2-x0)) * id;
  const int32_t dl = y2 > y0 ? (int32_t)(x2 - x0) * 65536 / (y2 - y0) : 0;
  for(int half = 0; half < 2; half++){
    const int ya = half ? y1 : y0, yb = half ? y2 : y1, xa = half ? x1 : x0, xb = half ? x2 : x1;
    const int32_t ds = yb > ya ? (int32_t)(xb - xa) * 65536 / (yb - ya) : 0;
    const int from = ya < 0 ? 0 : ya, to = half ? (yb < H - 1 ? yb : H - 1) : (yb - 1 < H - 1 ? yb - 1 : H - 1);
    for(int y = from; y <= to; y++){
      int a = (x0 * 65536 + dl * (y - y0) + 32768) >> 16, b = (xa * 65536 + ds * (y - ya) + 32768) >> 16;
      if(a > b){ t = a; a = b; b = t; }
      if(a < 0) a = 0; if(b >= W) b = W - 1;
      if(b < a) continue;
      // nilai dijepit di kedua ujung baris, jadi segitiga sangat tipis tidak bisa meluap
      const float zr = z0 + zy * (y - y0), sr = s0 + sy * (y - y0);
      const int32_t za = (int32_t)(v3dClamp(zr + zx * (a - x0), 1, 65535) * 16384), ze = (int32_t)(v3dClamp(zr + zx * (b - x0), 1, 65535) * 16384);
      const int32_t ca = (int32_t)(v3dClamp(sr + sx * (a - x0), 1, 32) * 65536), ce = (int32_t)(v3dClamp(sr + sx * (b - x0), 1, 32) * 65536);
      const int len = b - a;
      const int32_t dz = len ? (ze - za) / len : 0, dc = len ? (ce - ca) / len : 0;
      int32_t z = za, c = ca + 32768;
      uint8_t* p = fb + y*W + a; uint16_t* q = zb + y*W + a;
      for(int n = 0; n <= len; n++, z += dz, c += dc){
        const uint16_t d = (uint16_t)(z >> 14);
        if(d >= q[n]){ q[n] = d; p[n] = (uint8_t)(c >> 16); }
      }
    }
  }
}
static inline uint8_t v3dLit(const float* L, float x, float y, float z, float div){
  const float l = v3dClamp((L[0]*x + L[1]*y + L[2]*z) / div, 0, 1);
  return 1 + (uint8_t)(6 + 25.0f * l);
}
// Sekali per frame: proyeksi, buang muka belakang, hitung terang. Kembalikan kotak yang berisi piksel model.
static V3dBox v3dPrepare(const V3dModel* m, V3dWork* w, int W, int H, float yaw, float pitch, float zoom, int mode){
  const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
  const float R[3][3] = { { cy, 0, sy }, { sp*sy, cp, -sp*cy }, { -cp*sy, sp, cp*cy } };
  const float f = (W < H ? W : H) * 0.48f * zoom * 3.0f;
  V3dBox bx = { W, H, 0, 0 };
  for(int i = 0; i < m->nv; i++){
    const float* p = m->v[i];
    const float x = R[0][0]*p[0] + R[0][2]*p[2], y = R[1][0]*p[0] + R[1][1]*p[1] + R[1][2]*p[2], z = R[2][0]*p[0] + R[2][1]*p[1] + R[2][2]*p[2];
    const float iz = 1.0f / (3.0f - z), k = f * iz;                  // kamera di z = 3, radius model 1
    const int X = (int)(W*0.5f + x*k), Y = (int)(H*0.5f - y*k);
    w->x[i] = X; w->y[i] = Y;
    w->z[i] = (uint16_t)(1 + v3dClamp((iz - 0.25f) * 4.0f, 0, 1) * 65534);   // makin besar = makin dekat
    if(X < bx.x0) bx.x0 = X; if(X + 1 > bx.x1) bx.x1 = X + 1; if(Y < bx.y0) bx.y0 = Y; if(Y + 1 > bx.y1) bx.y1 = Y + 1;
  }
  float L[3];                                       // arah cahaya di ruang model
  for(int k = 0; k < 3; k++) L[k] = -0.4f*R[0][k] + 0.55f*R[1][k] + 0.73f*R[2][k];
  for(int i = 0; i < m->nt; i++){
    const uint16_t* t = m->t[i];
    w->vis[i] = 1;
    if(mode == V3D_RANGKA) continue;
    // buang muka belakang (layar y ke bawah: muka depan berlawanan jarum jam -> negatif)
    const int32_t a = (int32_t)(w->x[t[1]] - w->x[t[0]]) * (w->y[t[2]] - w->y[t[0]]) - (int32_t)(w->y[t[1]] - w->y[t[0]]) * (w->x[t[2]] - w->x[t[0]]);
    if(a >= 0){ w->vis[i] = 0; continue; }
    if(mode == V3D_HALUS) for(int c = 0; c < 3; c++) w->shade[i][c] = v3dLit(L, m->cn[i][c][0], m->cn[i][c][1], m->cn[i][c][2], 127);
    else w->shade[i][0] = w->shade[i][1] = w->shade[i][2] = v3dLit(L, m->n[i][0], m->n[i][1], m->n[i][2], 32767);
  }
  if(bx.x0 < 0) bx.x0 = 0; if(bx.y0 < 0) bx.y0 = 0; if(bx.x1 > W) bx.x1 = W; if(bx.y1 > H) bx.y1 = H;
  return bx;
}
// Gambar satu pita (baris top .. top+rows-1) ke fb + zb berukuran W x rows.
static void v3dDraw(const V3dModel* m, const V3dWork* w, uint8_t* fb, uint16_t* zb, int W, int top, int rows, int mode){
  memset(fb, 0, (size_t)W * rows);
  if(mode != V3D_RANGKA) memset(zb, 0, (size_t)W * rows * sizeof(uint16_t));
  for(int i = 0; i < m->nt; i++){
    if(!w->vis[i]) continue;
    const uint16_t* t = m->t[i];
    const int x0 = w->x[t[0]], y0 = w->y[t[0]] - top, x1 = w->x[t[1]], y1 = w->y[t[1]] - top, x2 = w->x[t[2]], y2 = w->y[t[2]] - top;
    if((y0 < 0 && y1 < 0 && y2 < 0) || (y0 >= rows && y1 >= rows && y2 >= rows)) continue;
    if(mode == V3D_RANGKA){ v3dSpanLine(fb,W,rows,x0,y0,x1,y1,30); v3dSpanLine(fb,W,rows,x1,y1,x2,y2,30); v3dSpanLine(fb,W,rows,x2,y2,x0,y0,30); }
    else v3dFill(fb, zb, W, rows, x0, y0, x1, y1, x2, y2, w->z[t[0]], w->z[t[1]], w->z[t[2]], w->shade[i][0], w->shade[i][1], w->shade[i][2]);
  }
}
