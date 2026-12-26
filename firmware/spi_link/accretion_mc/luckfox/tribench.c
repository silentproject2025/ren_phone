// MC_TRI_V1: prototipe perender segitiga/poligon vs raycaster lama. HANYA benchmark, tidak mengubah game.
// Belum ada: obor, AO, efek air, awan, mob, greedy meshing.
// Pakai: ./mctri [file_save] [-ppm]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <stdint.h>
#include "../mc3_core.h"

#define MAXF 60000
#define NB 96
typedef struct { int16_t x, y, z; uint8_t blk, dir, sky; } face_t;   // x,z relatif sel kamera
static face_t F[MAXF], S[MAXF];
static int nf;
static float ZB[MC_OUT_W * MC_OUT_H];
static const int DIR[6][3] = { {-1,0,0}, {1,0,0}, {0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1} };

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

static void build(const mc_world_t* w, int cx, int cy, int cz, float maxt) {
  static uint8_t key[MAXF];
  const int R = (int)(maxt * 1.25f) + 1; int n = 0, cnt[NB] = {0}, pos[NB];
  for (int dz = -R; dz <= R; dz++) for (int dx = -R; dx <= R; dx++) {
    if (dx * dx + dz * dz > R * R) continue;
    for (int y = 0; y < w->hmax && y < MC_H; y++) {
      const int x = cx + dx, z = cz + dz, b = w->b[MC_IDX(x, y, z)];
      if (!b) continue;
      for (int d = 0; d < 6; d++) {
        const int nx = x + DIR[d][0], ny = y + DIR[d][1], nz = z + DIR[d][2];
        if (ny < 0) continue;
        const int o = ny >= MC_H ? 0 : w->b[MC_IDX(nx, ny, nz)];
        const int vis = mc_isw(b) ? o == 0 : (o == 0 || (mc_blk_see(o) && o != b) || mc_isw(o));
        if (!vis || n >= MAXF) continue;
        // buang muka yang membelakangi sel kamera
        if ((d == 0 && dx < 0) || (d == 1 && dx > 0) || (d == 2 && y < cy) || (d == 3 && y > cy) || (d == 4 && dz < 0) || (d == 5 && dz > 0)) continue;
        S[n] = (face_t){ (int16_t)dx, (int16_t)y, (int16_t)dz, (uint8_t)b, (uint8_t)d, (uint8_t)(ny >= MC_H || ny >= (int)w->top[MC_COL(nx, nz)]) };
        int k = abs(dx) + abs(y - cy) + abs(dz); if (k >= NB) k = NB - 1;
        key[n] = (uint8_t)k; cnt[k]++; n++;
      }
    }
  }
  for (int i = 0, s = 0; i < NB; i++) { pos[i] = s; s += cnt[i]; }
  for (int i = 0; i < n; i++) F[pos[key[i]]++] = S[i];          // dekat dulu: z-buffer cepat menolak
  nf = n;
}

typedef struct { float x, y, z, u, v; } vtx_c;

static void render_tri(const mc_game_t* g, const mc_gfx_t* gf, uint8_t* out, int cx, int cz) {
  const mc_player_t* p = &g->p;
  const float sy = sinf(p->yaw), cy = cosf(p->yaw), sp = sinf(p->pitch), cp = cosf(p->pitch);
  const float f[3] = { sy * cp, sp, cy * cp }, r[3] = { cy, 0, -sy }, u[3] = { -sy * sp, cp, -cy * sp };
  const float TX = 0.70f, TY = TX * MC_OUT_H / MC_OUT_W, maxt = mc_view_maxt, fog0 = mc_view_fog0(), invf = 1.0f / (maxt - fog0);
  const float ox = p->x - cx, oy = p->y + MC_EYE + p->camoff, oz = p->z - cz;
  static const float bayer[16] = { 0.5f/16, 8.5f/16, 2.5f/16, 10.5f/16, 12.5f/16, 4.5f/16, 14.5f/16, 6.5f/16,
                                   3.5f/16, 11.5f/16, 1.5f/16, 9.5f/16, 15.5f/16, 7.5f/16, 13.5f/16, 5.5f/16 };
  memset(ZB, 0, sizeof ZB);
  for (int i = 0; i < nf; i++) {
    const face_t* q = &F[i];
    const int d = q->dir, a = d >> 1, hi = d & 1;
    const float base[3] = { q->x, q->y, q->z }, o[3] = { ox, oy, oz };
    const float pl = base[a] + hi;
    if (hi ? o[a] <= pl : o[a] >= pl) continue;                   // muka belakang
    vtx_c in[4], c[8]; int behind = 0, l = 0, rt = 0, up = 0, dn = 0, far_ = 0;
    for (int k = 0; k < 4; k++) {
      const int s = k == 1 || k == 2, t = k >= 2;
      float P[3] = { base[0], base[1], base[2] };
      float uu, vv;
      P[a] += hi;
      if (a == 0)      { P[2] += s; P[1] += t; uu = s; vv = 1 - t; }
      else if (a == 2) { P[0] += s; P[1] += t; uu = s; vv = 1 - t; }
      else             { P[0] += s; P[2] += t; uu = s; vv = t; }
      const float X = P[0] - ox, Y = P[1] - oy, Z = P[2] - oz;
      vtx_c* v = &in[k];
      v->x = X * r[0] + Z * r[2]; v->y = X * u[0] + Y * u[1] + Z * u[2]; v->z = X * f[0] + Y * f[1] + Z * f[2];
      v->u = uu * 15.999f; v->v = vv * 15.999f;
      behind += v->z < 0.05f; far_ += v->z > maxt;
      l += v->x < -TX * v->z; rt += v->x > TX * v->z; dn += v->y < -TY * v->z; up += v->y > TY * v->z;
    }
    if (behind == 4 || far_ == 4 || l == 4 || rt == 4 || up == 4 || dn == 4) continue;
    int n = 0;
    for (int k = 0; k < 4; k++) {                                 // potong di bidang dekat
      const vtx_c* A = &in[k]; const vtx_c* B = &in[(k + 1) & 3];
      if (A->z >= 0.05f) c[n++] = *A;
      if ((A->z >= 0.05f) != (B->z >= 0.05f)) {
        const float t = (0.05f - A->z) / (B->z - A->z);
        c[n++] = (vtx_c){ A->x + (B->x - A->x) * t, A->y + (B->y - A->y) * t, 0.05f, A->u + (B->u - A->u) * t, A->v + (B->v - A->v) * t };
      }
    }
    if (n < 3) continue;
    float X[8], Y[8], W[8], U[8], V[8], ymin = 1e9f, ymax = -1e9f;
    for (int k = 0; k < n; k++) {
      W[k] = 1.0f / c[k].z; U[k] = c[k].u * W[k]; V[k] = c[k].v * W[k];
      X[k] = (c[k].x * W[k] / TX + 1) * (MC_OUT_W * 0.5f) - 0.5f;
      Y[k] = (1 - c[k].y * W[k] / TY) * (MC_OUT_H * 0.5f) - 0.5f;
      if (Y[k] < ymin) ymin = Y[k]; if (Y[k] > ymax) ymax = Y[k];
    }
    int m = 1; float area = 0;                                    // gradien bidang dari segitiga terluas
    for (int k = 1; k + 1 < n; k++) {
      const float ar = (X[k] - X[0]) * (Y[k+1] - Y[0]) - (X[k+1] - X[0]) * (Y[k] - Y[0]);
      if (fabsf(ar) > fabsf(area)) { area = ar; m = k; }
    }
    if (fabsf(area) < 1e-4f) continue;
    const float ia = 1.0f / area, x1 = X[m] - X[0], y1 = Y[m] - Y[0], x2 = X[m+1] - X[0], y2 = Y[m+1] - Y[0];
#define GRAD(N, A) const float N##x = ((A[m]-A[0]) * y2 - (A[m+1]-A[0]) * y1) * ia, N##y = ((A[m+1]-A[0]) * x1 - (A[m]-A[0]) * x2) * ia
    GRAD(w, W); GRAD(u, U); GRAD(v, V);
    int y0 = (int)ceilf(ymin < 0 ? 0 : ymin), yend = (int)floorf(ymax > MC_OUT_H - 1 ? MC_OUT_H - 1 : ymax);
    const uint8_t* tex = gf->tex[q->blk][d == 3 ? 0 : (d == 2 ? 2 : 1)];
    const int lvl = a == 0 ? 1 : (a == 2 ? 2 : (hi ? 0 : 2)), shade = q->sky ? lvl : 4 + (lvl > 0);
    for (int y = y0; y <= yend; y++) {
      float xa = 1e9f, xb = -1e9f;
      for (int k = 0; k < n; k++) {
        const int j = k + 1 == n ? 0 : k + 1;
        if ((Y[k] <= y && Y[j] >= y) || (Y[j] <= y && Y[k] >= y)) {
          if (Y[j] == Y[k]) continue;
          const float x = X[k] + (X[j] - X[k]) * (y - Y[k]) / (Y[j] - Y[k]);
          if (x < xa) xa = x; if (x > xb) xb = x;
        }
      }
      if (xa < 0) xa = 0; if (xb > MC_OUT_W - 1) xb = MC_OUT_W - 1;
      int x = (int)ceilf(xa - 0.001f); const int xe = (int)floorf(xb + 0.001f);
      if (x > xe) continue;
      const float dy = y - Y[0], dx = x - X[0];
      float w_ = W[0] + wx * dx + wy * dy, uw = U[0] + ux * dx + uy * dy, vw = V[0] + vx * dx + vy * dy;
      float z = 1.0f / w_, tu = uw * z, tv_ = vw * z;
      float* zb = ZB + y * MC_OUT_W; uint8_t* o_ = out + y * MC_OUT_W;
      while (x <= xe) {                                           // koreksi perspektif tiap 8 piksel
        const int len = xe - x + 1 < 8 ? xe - x + 1 : 8;
        const float w2 = w_ + wx * len, z2 = 1.0f / (w2 > 1e-6f ? w2 : 1e-6f);
        const float u2 = (uw + ux * len) * z2, v2 = (vw + vx * len) * z2;
        const float du = (u2 - tu) / len, dv = (v2 - tv_) / len;
        float cu = tu, cv = tv_, cw = w_;
        for (int k = 0; k < len; k++, x++, cu += du, cv += dv, cw += wx) {
          if (cw <= zb[x]) continue;
          const int t = tex[(((int)cv) & 15) * 16 + (((int)cu) & 15)];
          if (t == MC_TEX_CLEAR) continue;
          const float depth = 1.0f / cw;
          if (depth > maxt) continue;
          zb[x] = cw;
          if (t >= MC_TEX_FLAME) { o_[x] = t == MC_TEX_FLAME ? MC_UI_ORANGE : MC_UI_YELLOW; continue; }
          uint8_t px = (uint8_t)(t * MC_NS + shade);
          if (q->sky && depth > fog0) {
            const float fq = (depth - fog0) * invf, bay = bayer[(y & 3) * 4 + (x & 3)];
            if (fq < 0.5f) { if (fq * 2 > bay) px = (uint8_t)(t * MC_NS + 3); }
            else px = (fq - 0.5f) * 2 > bay ? (uint8_t)MC_SKY0 : (uint8_t)(t * MC_NS + 3);
          }
          o_[x] = px;
        }
        w_ = w2; uw += ux * len; vw += vx * len; tu = u2; tv_ = v2;
      }
    }
  }
  for (int y = 0; y < MC_OUT_H; y++) {                            // langit: isi piksel yang kosong
    const float c = -((y + 0.5f) / MC_OUT_H * 2 - 1) * TY;
    const float dy = f[1] + u[1] * c;
    int s = (int)(dy / sqrtf(1 + c * c) * 24.0f); if (s < 0) s = 0; if (s >= MC_NSKY) s = MC_NSKY - 1;
    for (int x = 0; x < MC_OUT_W; x++) if (ZB[y * MC_OUT_W + x] == 0) out[y * MC_OUT_W + x] = (uint8_t)(MC_SKY0 + s);
  }
}

int main(int argc, char** argv) {
  static mc_game_t g; static mc_gfx_t gf; static uint8_t a[MC_OUT_W * MC_OUT_H], b[MC_OUT_W * MC_OUT_H];
  const char* save = 0; int ppm = 0;
  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-ppm")) ppm = 1; else save = argv[i];
  mc_gfx_init(&gf);
  if (save) { if (mc_load(save, &g) != 0) { printf("gagal memuat %s\n", save); return 1; } }
  else { mc_game_new(&g, 7u, 1); g.p.tod = 0.25f; }
  memset(g.mob, 0, sizeof g.mob);
  mc_gfx_light(&gf, g.p.tod);
  const float yaw0 = g.p.yaw;
  static const float dist[2] = { 32.0f, 20.0f };
  for (int k = 0; k < 2; k++) {
    mc_set_view(dist[k]);
    const int cx = (int)floorf(g.p.x), cz = (int)floorf(g.p.z), cy = (int)floorf(g.p.y + MC_EYE);
    double t0 = now_ms(); build(&g.w, cx, cy, cz, mc_view_maxt); const double mesh = now_ms() - t0;
    double old = 0, tri = 0; const int N = 72;
    for (int i = 0; i < N; i++) {                                 // putar 360 derajat
      g.p.yaw = yaw0 + i * 6.2831853f / N; g.p.pitch = -0.15f;
      t0 = now_ms(); mc_render(&g, &gf, a, 1, 0, -1, 0); old += now_ms() - t0;
      t0 = now_ms(); render_tri(&g, &gf, b, cx, cz); tri += now_ms() - t0;
      if (ppm && k == 0 && i % 18 == 0) {
        char nm[32]; snprintf(nm, sizeof nm, "tri_%d.pgm", i);
        FILE* o = fopen(nm, "wb"); fprintf(o, "P5 %d %d 255\n", MC_OUT_W, MC_OUT_H * 2);
        fwrite(a, 1, sizeof a, o); fwrite(b, 1, sizeof b, o); fclose(o);
      }
    }
    printf("jarak %.0f: lama %.1f ms | segitiga %.1f ms | susun muka %.1f ms (%d muka)\n", mc_view_maxt, old / N, tri / N, mesh, nf);
  }
  return 0;
}
