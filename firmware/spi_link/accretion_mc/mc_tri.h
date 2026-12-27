// MC_TRI_V1 / MC_TRI_V2: perender poligon (z-buffer). Di-include oleh mc3_core.h; raycaster lama tetap ada.
// MC_TRI_V2: daftar muka disimpan per potongan 16x16, hanya disusun ulang kalau bloknya berubah
#include <time.h>
typedef struct { uint8_t x, y, z, blk, dir, sky, lit, w; } face_t;                 // x,z relatif sudut potongan
typedef struct { face_t* f; int n, cap; uint8_t y0, y1; } chunk_t;
static chunk_t CH[MC_NCH];
// MC_GPU_V1: ukuran target perender segitiga bisa 320x200 (bawaan) atau 480x320 (mode AGPU)
#define MC_HD_W 480
#define MC_HD_H 320
static int mc_rw = MC_OUT_W, mc_rh = MC_OUT_H;
static float ZB[MC_HD_W * MC_HD_H];
static float mc_tri_build_ms;                                                  // akumulasi, dibaca & dinolkan mc.c
static const int DIR[6][3] = { {-1,0,0}, {1,0,0}, {0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1} };

static void build(const mc_world_t* w, int id) {
  struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
  chunk_t* C = &CH[id]; const int bx = (id % (MC_W / 16)) * 16, bz = (id / (MC_W / 16)) * 16;
  int tq[64][3], nt = 0;
  for (int i = 0; i < w->ntorch && nt < 64; i++) { const int ax = (int)mc_wrapd((float)(w->tx[i] - bx - 8), MC_W), az = (int)mc_wrapd((float)(w->tz[i] - bz - 8), MC_D);
    if (abs(ax) < 15 && abs(az) < 15) { tq[nt][0] = ax + 8; tq[nt][1] = w->ty[i]; tq[nt][2] = az + 8; nt++; } }
  C->n = 0; C->y0 = MC_H; C->y1 = 0;
  for (int y = 0; y < w->hmax && y < MC_H; y++) for (int lz = 0; lz < 16; lz++) for (int lx = 0; lx < 16; lx++) {
    const int x = bx + lx, z = bz + lz, b = w->b[MC_IDX(x, y, z)];
    if (!b) continue;
    for (int d = 0; d < 6; d++) {
      const int nx = x + DIR[d][0], ny = y + DIR[d][1], nz = z + DIR[d][2];
      if (ny < 0) continue;
      const int o = ny >= MC_H ? 0 : w->b[MC_IDX(nx, ny, nz)];
      const int vis = mc_isw(b) ? o == 0 : (o == 0 || (mc_blk_see(o) && (o != b || mc_isw_wheat(b))) || mc_isw(o));
      if (!vis) continue;
      if (C->n == C->cap) { const int cap = C->cap ? C->cap * 2 : 512; face_t* nf = (face_t*)realloc(C->f, cap * sizeof *nf); if (!nf) return; C->f = nf; C->cap = cap; }
      int lit = 0; for (int i = 0; i < nt && !lit; i++) { const int ax = lx + DIR[d][0] - tq[i][0], ay = ny - tq[i][1], az = lz + DIR[d][2] - tq[i][2]; lit = ax*ax + ay*ay + az*az < 30; }
      C->f[C->n++] = (face_t){ (uint8_t)lx, (uint8_t)y, (uint8_t)lz, (uint8_t)b, (uint8_t)d, (uint8_t)(ny >= MC_H || ny >= (int)w->top[MC_COL(nx, nz)]), (uint8_t)lit, 1 };
      if (y < C->y0) C->y0 = (uint8_t)y; if (y + 1 > C->y1) C->y1 = (uint8_t)(y + 1);
    }
  }
  // MC_MERGE_V1: gabung muka bersebelahan yang sama persis (tekstur berulang lewat &15) -> jauh lebih sedikit poligon
  { static int last[6][16][16][MC_H]; memset(last, 0xFF, sizeof last); int m = 0;
    for (int i = 0; i < C->n; i++) {
      const face_t q = C->f[i]; const int ax = q.dir < 2;          // muka X memanjang di Z, lainnya di X
      const int u = ax ? q.z : q.x, o = ax ? q.x : q.z;
      const int j = u ? last[q.dir][o][u - 1][q.y] : -1;
      if (j >= 0 && C->f[j].blk == q.blk && C->f[j].sky == q.sky && C->f[j].lit == q.lit) { C->f[j].w++; last[q.dir][o][u][q.y] = j; continue; }
      C->f[m] = q; last[q.dir][o][u][q.y] = m++;
    }
    C->n = m; }
  mc_chs[id] = 1;
  clock_gettime(CLOCK_MONOTONIC, &t1); mc_tri_build_ms += (t1.tv_sec - t0.tv_sec) * 1e3f + (t1.tv_nsec - t0.tv_nsec) / 1e6f;
}

typedef struct { float x, y, z, u, v; } vtx_c;

static void draw_tri(const mc_game_t* g, const mc_gfx_t* gf, uint8_t* out, int cx, int cz, int tx, int ty, int tz, float dayv, int wet) {
  const mc_player_t* p = &g->p;
  const float sy = sinf(p->yaw), cy = cosf(p->yaw), sp = sinf(p->pitch), cp = cosf(p->pitch);
  const float f[3] = { sy * cp, sp, cy * cp }, r[3] = { cy, 0, -sy }, u[3] = { -sy * sp, cp, -cy * sp };
  const float TX = 0.70f, TY = TX * mc_rh / mc_rw, maxt = mc_view_maxt, fog0 = mc_view_fog0(), invf = 1.0f / (maxt - fog0);
  const float ox = p->x - cx, oy = p->y + MC_EYE + p->camoff, oz = p->z - cz;
  static const float bayer[16] = { 0.5f/16, 8.5f/16, 2.5f/16, 10.5f/16, 12.5f/16, 4.5f/16, 14.5f/16, 6.5f/16,
                                   3.5f/16, 11.5f/16, 1.5f/16, 9.5f/16, 15.5f/16, 7.5f/16, 13.5f/16, 5.5f/16 };
  memset(ZB, 0, (size_t)mc_rw * mc_rh * sizeof ZB[0]);
  const float invmax = 1.0f / maxt, invfog = 1.0f / fog0;
  // potongan yang masuk pandangan, urut dari yang terdekat
  struct { int id, rx, rz; float d; } vis[MC_NCH]; int nv = 0, budget = 2;
  const float side = sqrtf(1 + TX * TX);
  for (int id = 0; id < MC_NCH; id++) {
    const int rx = (int)mc_wrapd((float)((id % (MC_W / 16)) * 16 + 8 - cx), MC_W) - 8, rz = (int)mc_wrapd((float)((id / (MC_W / 16)) * 16 + 8 - cz), MC_D) - 8;
    const float X = rx + 8 - ox, Z = rz + 8 - oz, d2 = X * X + Z * Z, reach = maxt * side + 12;
    if (d2 > reach * reach) continue;
    const float y0 = mc_chs[id] ? CH[id].y0 : 0, y1 = mc_chs[id] ? CH[id].y1 : MC_H, Y = (y0 + y1) * 0.5f - oy;
    const float rad = sqrtf(128.0f + (y1 - y0) * (y1 - y0) * 0.25f) + 0.5f;
    const float vz = X * f[0] + Y * f[1] + Z * f[2], vx = X * r[0] + Z * r[2];
    if (vz < -rad || vz > maxt + rad || fabsf(vx) > TX * vz + rad * side) continue;
    int k = nv++; while (k > 0 && vis[k - 1].d > d2) { vis[k] = vis[k - 1]; k--; }
    vis[k].id = id; vis[k].rx = rx; vis[k].rz = rz; vis[k].d = d2;
  }
  for (int v_ = 0; v_ < nv; v_++) {
    const int id = vis[v_].id;
    if (mc_chs[id] == 0) build(&g->w, id);
    else if (mc_chs[id] == 2 && budget > 0) { build(&g->w, id); budget--; }     // yang berubah: maksimal 2 per frame
    const int rx = vis[v_].rx, rz = vis[v_].rz, wx0 = (id % (MC_W / 16)) * 16, wz0 = (id / (MC_W / 16)) * 16;
  for (int i = 0; i < CH[id].n; i++) {
    const face_t* q = &CH[id].f[i];
    const int d = q->dir, a = d >> 1, hi = d & 1;
    const float base[3] = { rx + q->x, q->y, rz + q->z }, o[3] = { ox, oy, oz };
    const float pl = base[a] + hi;
    if (hi ? o[a] <= pl : o[a] >= pl) continue;                   // muka belakang
    const int lit = !wet && q->lit && (!q->sky || dayv < 0.6f);
    int selu = a == 0 ? ((tz - wz0 - q->z) & (MC_D - 1)) : ((tx - wx0 - q->x) & (MC_W - 1));   // blok ke berapa dalam muka gabungan
    const int sel = q->y == ty && selu < q->w && (a == 0 ? ((wx0 + q->x) & (MC_W - 1)) == (tx & (MC_W - 1)) : ((wz0 + q->z) & (MC_D - 1)) == (tz & (MC_D - 1)));
    vtx_c in[4], c[8]; int behind = 0, l = 0, rt = 0, up = 0, dn = 0, far_ = 0;
    for (int k = 0; k < 4; k++) {
      const int s = k == 1 || k == 2, t = k >= 2;
      float P[3] = { base[0], base[1], base[2] };
      float uu, vv;
      P[a] += hi;
      const int sw = s * q->w;
      if (a == 0)      { P[2] += sw; P[1] += t; uu = sw; vv = 1 - t; }
      else if (a == 2) { P[0] += sw; P[1] += t; uu = sw; vv = 1 - t; }
      else             { P[0] += sw; P[2] += t; uu = s * q->w; vv = t; }
      const float X = P[0] - ox, Y = P[1] - oy, Z = P[2] - oz;
      vtx_c* v = &in[k];
      v->x = X * r[0] + Z * r[2]; v->y = X * u[0] + Y * u[1] + Z * u[2]; v->z = X * f[0] + Y * f[1] + Z * f[2];
      v->u = s ? uu * 16.0f - 0.001f : 0.0f; v->v = vv * 15.999f;
      behind += v->z < 0.05f; far_ += v->z > maxt;
      l += v->x < -TX * v->z; rt += v->x > TX * v->z; dn += v->y < -TY * v->z; up += v->y > TY * v->z;
    }
    if (behind == 4 || far_ == 4 || l == 4 || rt == 4 || up == 4 || dn == 4) continue;
    float zfar = in[0].z; for (int k = 1; k < 4; k++) if (in[k].z > zfar) zfar = in[k].z;
    // MC_FAST_V1: muka tanpa sorotan, air, dan kabut -> loop piksel pendek (hasil gambar sama)
    const int fast = !sel && !wet && zfar < ((q->sky && !lit) ? fog0 : maxt);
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
      X[k] = (c[k].x * W[k] / TX + 1) * (mc_rw * 0.5f) - 0.5f;
      Y[k] = (1 - c[k].y * W[k] / TY) * (mc_rh * 0.5f) - 0.5f;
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
    int y0 = (int)ceilf(ymin < 0 ? 0 : ymin), yend = (int)floorf(ymax > mc_rh - 1 ? mc_rh - 1 : ymax);
    const uint8_t* tex = gf->tex[q->blk][d == 3 ? 0 : (d == 2 ? 2 : 1)];
    const int lvl = a == 0 ? 1 : (a == 2 ? 2 : (hi ? 0 : 2)), shade = wet ? lvl : (lit ? 6 + (lvl > 0) : (q->sky ? lvl : 4 + (lvl > 0)));
    float slope[8];                                               // MC_OPT_V1: dx/dy tiap sisi, sekali per muka
    for (int k = 0; k < n; k++) { const int j = k + 1 == n ? 0 : k + 1; slope[k] = Y[j] == Y[k] ? 0.0f : (X[j] - X[k]) / (Y[j] - Y[k]); }
    for (int y = y0; y <= yend; y++) {
      float xa = 1e9f, xb = -1e9f;
      for (int k = 0; k < n; k++) {
        const int j = k + 1 == n ? 0 : k + 1;
        if ((Y[k] <= y && Y[j] >= y) || (Y[j] <= y && Y[k] >= y)) {
          if (Y[j] == Y[k]) continue;
          const float x = X[k] + slope[k] * (y - Y[k]);
          if (x < xa) xa = x; if (x > xb) xb = x;
        }
      }
      if (xa < 0) xa = 0; if (xb > mc_rw - 1) xb = mc_rw - 1;
      int x = (int)ceilf(xa - 0.001f); const int xe = (int)floorf(xb + 0.001f);
      if (x > xe) continue;
      const float dy = y - Y[0], dx = x - X[0];
      float w_ = W[0] + wx * dx + wy * dy, uw = U[0] + ux * dx + uy * dy, vw = V[0] + vx * dx + vy * dy;
      float z = 1.0f / w_, tu = uw * z, tv_ = vw * z;
      float* zb = ZB + y * mc_rw; uint8_t* o_ = out + y * mc_rw;
      while (x <= xe) {                                           // koreksi perspektif tiap 8 piksel
        const int len = xe - x + 1 < 8 ? xe - x + 1 : 8;
        const float w2 = w_ + wx * len, z2 = 1.0f / (w2 > 1e-6f ? w2 : 1e-6f);
        const float u2 = (uw + ux * len) * z2, v2 = (vw + vx * len) * z2;
        const float du = (u2 - tu) / len, dv = (v2 - tv_) / len;
        float cu = tu, cv = tv_, cw = w_;
        if (fast) for (int k = 0; k < len; k++, x++, cu += du, cv += dv, cw += wx) {
          if (cw <= zb[x]) continue;
          const int t = tex[(((int)cv) & 15) * 16 + (((int)cu) & 15)];
          if (t == MC_TEX_CLEAR) continue;
          zb[x] = cw;
          o_[x] = t < MC_TEX_FLAME ? (uint8_t)(t * MC_NS + shade) : (uint8_t)(t == MC_TEX_FLAME ? MC_UI_ORANGE : MC_UI_YELLOW);
        }
        else for (int k = 0; k < len; k++, x++, cu += du, cv += dv, cw += wx) {
          if (cw <= zb[x]) continue;
          const int t = tex[(((int)cv) & 15) * 16 + (((int)cu) & 15)];
          if (t == MC_TEX_CLEAR) continue;
          if (cw < invmax) continue;                              // MC_OPT_V1: sama dengan 1/cw > maxt, tanpa pembagian
          zb[x] = cw;
          if (sel && ((int)cu >> 4) == selu) { const int a_ = (int)cu & 15, b_ = (int)cv & 15; if (a_ == 0 || a_ == 15 || b_ == 0 || b_ == 15) { o_[x] = MC_UI_BLACK; continue; } }
          if (t >= MC_TEX_FLAME) { o_[x] = t == MC_TEX_FLAME ? MC_UI_ORANGE : MC_UI_YELLOW; continue; }
          uint8_t px = (uint8_t)((wet ? 19 : t) * MC_NS + shade);
          if (wet) { const float depth = 1.0f / cw; if (depth * 0.12f > bayer[(y & 3) * 4 + (x & 3)]) px = (uint8_t)(19 * MC_NS + 5); o_[x] = px; continue; }
          if (q->sky && !lit && cw < invfog) {
            const float fq = (1.0f / cw - fog0) * invf, bay = bayer[(y & 3) * 4 + (x & 3)];
            if (fq < 0.5f) { if (fq * 2 > bay) px = (uint8_t)(t * MC_NS + 3); }
            else px = (fq - 0.5f) * 2 > bay ? (uint8_t)MC_SKY0 : (uint8_t)(t * MC_NS + 3);
          }
          o_[x] = px;
        }
        w_ = w2; uw += ux * len; vw += vx * len; tu = u2; tv_ = v2;
      }
    }
  }
  }
  float sun[3]; mc_sun_dir(p->tod, sun);
  const float drift = p->tod * MC_DAYLEN * 0.8f, wy = p->y + MC_EYE + p->camoff;
  for (int y = 0; y < mc_rh; y++) {                            // langit: hanya piksel kosong
    const float c = -((y + 0.5f) / mc_rh * 2 - 1) * TY;
    for (int x = 0; x < mc_rw; x++) {
      if (ZB[y * mc_rw + x] != 0) continue;
      if (wet) { out[y * mc_rw + x] = (uint8_t)(19 * MC_NS + 5); continue; }
      if ((x & 1) && ZB[y * mc_rw + x - 1] == 0) { out[y * mc_rw + x] = out[y * mc_rw + x - 1]; continue; }   // MC_SKY_HALF_V1
      const float h = ((x + 0.5f) / mc_rw * 2 - 1) * TX;
      const float dx = f[0] + r[0] * h + u[0] * c, dy = f[1] + u[1] * c, dz = f[2] + r[2] * h + u[2] * c;
      const float len = sqrtf(dx * dx + dy * dy + dz * dz), il = 1.0f / len;
      int s = (int)(dy * il * 24.0f); if (s < 0) s = 0; if (s >= MC_NSKY) s = MC_NSKY - 1;
      uint8_t px = (uint8_t)(MC_SKY0 + s);
      const float dot = (dx * sun[0] + dy * sun[1] + dz * sun[2]) * il;
      if (dot > 0.9984f && sun[1] > -0.12f) px = MC_UI_YELLOW;
      else if (-dot > 0.9984f && -sun[1] > -0.12f) px = MC_UI_WHITE;
      else if (gf->stars && dy > 0.02f * len) {
        const uint32_t qx = (uint32_t)(int)(dx * il * 150.0f + 300.0f), qy = (uint32_t)(int)(dy * il * 150.0f + 300.0f), qz = (uint32_t)(int)(dz * il * 150.0f + 300.0f);
        if (mc_hash(qx, qz * 2654435761u + qy, 31) % 900u < (uint32_t)gf->stars * 2u) px = MC_UI_WHITE;
      }
      if (dy > 0.04f * len) {
        const float k = (MC_H + 12 - wy) / dy;
        if (k > 0) {
          static uint32_t ck = 0xFFFFFFFFu; static int cv_;       // MC_CLOUD_CACHE_V1
          const uint32_t ax_ = (uint32_t)((int)floorf((p->x + dx * k + drift) / 6) & 255), az_ = (uint32_t)((int)floorf((p->z + dz * k) / 6) & 255), key = ax_ | (az_ << 8);
          if (key != ck) { ck = key; cv_ = mc_hash(ax_, az_, 77) % 100u < 22u; }
          if (cv_) px = MC_CLOUD;
        }
      }
      out[y * mc_rw + x] = px;
    }
  }
}

// gambar satu frame dunia + mob
static int mc_render_tri(const mc_game_t* g, const mc_gfx_t* gf, uint8_t* out, int tx, int ty, int tz) {
  const mc_player_t* p = &g->p; const mc_world_t* w = &g->w;
  const int cx = (int)floorf(p->x), cz = (int)floorf(p->z), cy = (int)floorf(p->y + MC_EYE + p->camoff);
  static const mc_world_t* kw;
  if (kw != w) { memset(mc_chs, 0, sizeof mc_chs); kw = w; }
  float dayv, dusk; mc_light_params(p->tod, &dayv, &dusk);
  draw_tri(g, gf, out, cx, cz, tx, ty, tz, dayv, mc_is_water(w, cx, cy, cz));
  int ada_mob = 0;                                                 // MC_OPT_V1
  for (int i = 0; i < MC_MAXMOB && !ada_mob; i++) if (g->mob[i].type) {
    const float dx = mc_wrapd(g->mob[i].x - p->x, MC_W), dz = mc_wrapd(g->mob[i].z - p->z, MC_D);
    ada_mob = dx * dx + dz * dz <= mc_view_maxt * mc_view_maxt;
  }
  if (!ada_mob) return 1;
  static float A[MC_HD_W][3], Bv[MC_HD_H][3], depth[MC_HD_W * MC_HD_H];
  const float sy = sinf(p->yaw), cyw = cosf(p->yaw), sp = sinf(p->pitch), cp = cosf(p->pitch);
  const float f[3] = { sy * cp, sp, cyw * cp }, r[3] = { cyw, 0, -sy }, u[3] = { -sy * sp, cp, -cyw * sp };
  const float TX = 0.70f, TY = TX * mc_rh / mc_rw;
  for (int x = 0; x < mc_rw; x++) { const float c = ((x + 0.5f) / mc_rw * 2 - 1) * TX; for (int k = 0; k < 3; k++) A[x][k] = f[k] + r[k] * c; }
  for (int y = 0; y < mc_rh; y++) { const float c = -((y + 0.5f) / mc_rh * 2 - 1) * TY; for (int k = 0; k < 3; k++) Bv[y][k] = u[k] * c; }
  mc_render_mobs(g, (const float(*)[3])A, (const float(*)[3])Bv, f, r, u, (float[3]){ p->x, p->y + MC_EYE + p->camoff, p->z }, TX, TY, mc_rw, mc_rh, depth, out);
  return 1;
}
#undef GRAD
