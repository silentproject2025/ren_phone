#pragma once
// mc_core.h -- inti game voxel "Minecraft clone" (MC_CORE_V2): dunia, blok, fisika, pemilihan blok, renderer DDA, HUD.
// Tidak tahu apa pun soal SPI atau layar: dipakai Luckfox (luckfox/mc.c) dan tes PC (test/mc_pc.c).
// C99, tanpa alokasi dinamis. Keluaran = frame 320x200 indeks palet (format yang sama dengan DOOM: vframe.h).
//
// Dunia 64 x 32 x 64 (X, Y tinggi, Z), 1 byte per blok (128 KB). Dunia MENYAMBUNG di sumbu X dan Z (torus), jadi
// tidak ada tepi dan tidak ada dinding tak terlihat. Derau terrain dibuat periodik supaya sambungannya mulus.
//
// V2 (dibanding V1): gerak halus (percepatan, sub-langkah fisika, kamera naik-tangga mulus, geser-lihat diperhalus),
// naik 1 blok otomatis, TIDAK BISA TERPERANGKAP (taruh blok di bawah kaki = naik 1 blok; semua blok kecuali bedrock bisa
// dihancurkan), air (berenang, tembus pandang), siang-malam (matahari, bulan, bintang, senja), 3 blok baru, hotbar 9 slot.
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#ifndef MC_EXT_BSS
#define MC_EXT_BSS   /* di ESP32: -DMC_EXT_BSS=EXT_RAM_BSS_ATTR memindahkan buffer statis renderer ke PSRAM */
#endif

#define MC_W 64
#define MC_D 64
#define MC_H 32
#define MC_OUT_W 320
#define MC_OUT_H 200
#define MC_REACH 5.0f      // jangkauan tangan (blok)
#define MC_MAXT  32.0f     // jarak pandang (blok)
#define MC_FOG0  12.0f     // kabut mulai di jarak ini (blok)
#define MC_EYE   1.62f
#define MC_BODY_H 1.8f
#define MC_BODY_HW 0.3f
#define MC_SEA   8         // sel air tertinggi (permukaan air di y = MC_SEA + 1)
#define MC_HOT   9         // jumlah slot hotbar
#ifndef MC_DAYLEN
#define MC_DAYLEN 600.0f   // detik untuk satu hari penuh (siang + malam)
#endif

// id blok lama TIDAK berubah (simpanan lama tetap terbaca); blok baru ditambah di belakang
enum { B_AIR, B_GRASS, B_DIRT, B_STONE, B_SAND, B_LOG, B_LEAVES, B_PLANKS, B_BEDROCK, B_BRICK, B_COBBLE, B_WATER, B_SANDSTONE, B_COUNT };
static const uint8_t mc_hotbar[MC_HOT] = { B_DIRT, B_STONE, B_SAND, B_LOG, B_PLANKS, B_BRICK, B_COBBLE, B_LEAVES, B_SANDSTONE };

#define MC_IDX(x, y, z) (((((y) * MC_D) + ((z) & (MC_D - 1))) * MC_W) + ((x) & (MC_W - 1)))

typedef struct { uint8_t b[MC_W * MC_D * MC_H]; uint32_t seed; } mc_world_t;
typedef struct {
  float x, y, z, vx, vy, vz, yaw, pitch, cool; int ground, sel;   // 11 field pertama = format V1 (vx, vz kini dipakai: kecepatan datar)
  float tod;       // waktu dalam sehari 0..1 (0 = matahari terbit, 0.25 = siang, 0.5 = terbenam, 0.75 = tengah malam)
  float camoff;    // selisih tinggi kamera (<= 0) supaya naik tangga / naik blok terlihat mulus, meluruh ke 0
  float lyaw, lpitch;  // sisa geser-lihat yang belum diterapkan (diperhalus)
  int swim;        // 1 = badan di dalam air
} mc_player_t;
typedef struct { float x, y, z, vx, vy, vz, yaw, pitch, cool; int ground, sel; } mc_player_v1_t;   // untuk membaca simpanan MCW1
typedef struct {
  float fwd, side;      // -1..1 (maju, geser kanan)
  float turn;           // -1..1 putar (rad/dtk x 2,2)
  float pitch;          // -1..1 dongak/tunduk (dari tombol)
  float look_dx;        // putaran yaw langsung (radian) dari geser-lihat
  float look_dy;        // putaran pitch langsung (radian), positif = menunduk
  int jump, brk, place, sprint;
} mc_input_t;

static inline float mc_clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }

// ---------- derau ----------
static inline uint32_t mc_hash(uint32_t x, uint32_t z, uint32_t s) {
  uint32_t h = x * 374761393u + z * 668265263u + s * 2246822519u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}
// derau nilai periodik (periode MC_W blok), sel = ukuran sel dalam blok (pangkat 2, <= MC_W)
static float mc_vnoise(float x, float z, int cell, uint32_t seed) {
  const int per = MC_W / cell;
  const float fx = x / cell, fz = z / cell;
  const int ix = (int)fx, iz = (int)fz;
  float tx = fx - ix, tz = fz - iz;
  tx = tx * tx * (3.0f - 2.0f * tx); tz = tz * tz * (3.0f - 2.0f * tz);
  const int x0 = ix % per, x1 = (ix + 1) % per, z0 = iz % per, z1 = (iz + 1) % per;
  const float k = 1.0f / 4294967295.0f;
  const float a = mc_hash(x0, z0, seed) * k, b = mc_hash(x1, z0, seed) * k;
  const float c = mc_hash(x0, z1, seed) * k, d = mc_hash(x1, z1, seed) * k;
  return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * tz;
}

static int mc_height(uint32_t seed, int x, int z) {
  float n = 0.5f * mc_vnoise((float)x, (float)z, 32, seed) + 0.3f * mc_vnoise((float)x, (float)z, 16, seed + 1) +
            0.2f * mc_vnoise((float)x, (float)z, 8, seed + 2);
  n = (n - 0.5f) * 1.7f + 0.5f;
  if (n < 0) n = 0; if (n > 1) n = 1;
  return 5 + (int)(n * 17.0f);          // 5..22
}

static void mc_world_gen(mc_world_t* w, uint32_t seed) {
  memset(w->b, 0, sizeof w->b); w->seed = seed;
  int hmap[MC_W * MC_D];
  for (int z = 0; z < MC_D; z++) for (int x = 0; x < MC_W; x++) {
    const int h = mc_height(seed, x, z); hmap[z * MC_W + x] = h;
    const int sandy = h <= 10;
    for (int y = 0; y <= h; y++) {
      uint8_t b;
      if (y == 0) b = B_BEDROCK;
      else if (y < h - 3) b = B_STONE;
      else if (sandy) b = (y >= h - 1) ? B_SAND : B_SANDSTONE;      // 2 lapis pasir, di bawahnya batu pasir
      else b = (y == h) ? B_GRASS : B_DIRT;
      w->b[MC_IDX(x, y, z)] = b;
    }
    for (int y = h + 1; y <= MC_SEA; y++) w->b[MC_IDX(x, y, z)] = B_WATER;    // danau / laut di cekungan
  }
  for (int z = 0; z < MC_D; z++) for (int x = 0; x < MC_W; x++) {   // pohon
    const int h = hmap[z * MC_W + x];
    if (h <= 10 || h > 19 || mc_hash(x, z, seed ^ 0x7777u) % 47u != 0) continue;
    const int th = 4 + (int)(mc_hash(x, z, seed ^ 0x1234u) & 1u), top = h + th;
    for (int y = h + 1; y <= top; y++) w->b[MC_IDX(x, y, z)] = B_LOG;
    for (int dy = -2; dy <= 1; dy++) {
      const int r = dy <= -1 ? 2 : 1, y = top + dy;
      if (y >= MC_H) continue;
      for (int dz = -r; dz <= r; dz++) for (int dx = -r; dx <= r; dx++) {
        if (r == 2 && dx * dx == 4 && dz * dz == 4) continue;      // sudut dipotong
        uint8_t* c = &w->b[MC_IDX(x + dx, y, z + dz)];
        if (*c == B_AIR) *c = B_LEAVES;
      }
    }
  }
}

// y kaki di atas blok padat tertinggi (air tidak dihitung: air bukan pijakan)
static int mc_ground(const mc_world_t* w, int x, int z) {
  for (int y = MC_H - 1; y >= 0; y--) { const uint8_t b = w->b[MC_IDX(x, y, z)]; if (b && b != B_WATER) return y + 1; }
  return 1;
}
// spawn di darat terdekat dari tengah dunia (bukan di air, bukan di atas pohon)
static void mc_spawn(const mc_world_t* w, mc_player_t* p) {
  memset(p, 0, sizeof *p);
  int bx = 32, bz = 32;
  for (int r = 0; r < 32; r++) {
    int found = 0;
    for (int dz = -r; dz <= r && !found; dz++) for (int dx = -r; dx <= r; dx++) {
      if ((dx > -r && dx < r) && (dz > -r && dz < r)) continue;      // hanya cincin ke-r
      const int x = 32 + dx, z = 32 + dz;
      int yt = -1; for (int y = MC_H - 1; y >= 0; y--) if (w->b[MC_IDX(x, y, z)]) { yt = y; break; }
      if (yt < MC_SEA + 1) continue;
      const uint8_t b = w->b[MC_IDX(x, yt, z)];
      if (b == B_GRASS || b == B_SAND || b == B_DIRT || b == B_STONE) { bx = x; bz = z; found = 1; break; }
    }
    if (found) break;
  }
  p->x = bx + 0.5f; p->z = bz + 0.5f; p->y = (float)mc_ground(w, bx, bz); p->yaw = 0; p->pitch = -0.1f; p->tod = 0.2f;
}

// ---------- fisika ----------
static inline int mc_solid(const mc_world_t* w, int x, int y, int z) {
  if (y < 0) return 1;
  if (y >= MC_H) return 0;
  const uint8_t b = w->b[MC_IDX(x, y, z)];
  return b != 0 && b != B_WATER;
}
static inline int mc_is_water(const mc_world_t* w, int x, int y, int z) {
  return y >= 0 && y < MC_H && w->b[MC_IDX(x, y, z)] == B_WATER;
}
static int mc_box_hit(const mc_world_t* w, float x, float y, float z) {
  const int x0 = (int)floorf(x - MC_BODY_HW), x1 = (int)floorf(x + MC_BODY_HW);
  const int y0 = (int)floorf(y), y1 = (int)floorf(y + MC_BODY_H);
  const int z0 = (int)floorf(z - MC_BODY_HW), z1 = (int)floorf(z + MC_BODY_HW);
  for (int iy = y0; iy <= y1; iy++) for (int iz = z0; iz <= z1; iz++) for (int ix = x0; ix <= x1; ix++)
    if (mc_solid(w, ix, iy, iz)) return 1;
  return 0;
}

// DDA pendek untuk memilih blok: hit = sel yang kena, prev = sel kosong (atau air) sebelumnya (tempat menaruh blok).
// Air tidak bisa disorot (sinar menembusnya), jadi dasar kolam tetap bisa dihancurkan / ditimpa.
static int mc_pick(const mc_world_t* w, const mc_player_t* p, int* hit, int* prev) {
  const float sy = sinf(p->yaw), cy = cosf(p->yaw), sp = sinf(p->pitch), cp = cosf(p->pitch);
  const float d[3] = { sy * cp, sp, cy * cp }, o[3] = { p->x, p->y + MC_EYE, p->z };
  int c[3] = { (int)floorf(o[0]), (int)floorf(o[1]), (int)floorf(o[2]) }, pc[3] = { c[0], c[1], c[2] }, st[3];
  float tm[3], inv[3];
  for (int k = 0; k < 3; k++) {
    const float a = fabsf(d[k]);
    inv[k] = a > 1e-8f ? 1.0f / a : 1e30f; st[k] = d[k] < 0 ? -1 : 1;
    tm[k] = a > 1e-8f ? (d[k] < 0 ? (o[k] - c[k]) : (c[k] + 1 - o[k])) * inv[k] : 1e30f;
  }
  for (;;) {
    int ax = tm[0] < tm[1] ? (tm[0] < tm[2] ? 0 : 2) : (tm[1] < tm[2] ? 1 : 2);
    const float t = tm[ax];
    if (t > MC_REACH) return 0;
    pc[0] = c[0]; pc[1] = c[1]; pc[2] = c[2];
    c[ax] += st[ax]; tm[ax] += inv[ax];
    if (c[1] >= MC_H && st[1] > 0) return 0;
    if (c[1] < 0) return 0;
    if (c[1] < MC_H) {
      const uint8_t b = w->b[MC_IDX(c[0], c[1], c[2])];
      if (b && b != B_WATER) {
        hit[0] = c[0]; hit[1] = c[1]; hit[2] = c[2]; prev[0] = pc[0]; prev[1] = pc[1]; prev[2] = pc[2];
        return 1;
      }
    }
  }
}

static void mc_update(mc_world_t* w, mc_player_t* p, const mc_input_t* in, float dt) {
  if (dt > 0.1f) dt = 0.1f;
  if (dt < 0) dt = 0;
  p->tod += dt / MC_DAYLEN; if (p->tod >= 1.0f) p->tod -= 1.0f;

  // MC_LOOK_DIRECT_V1: geser-lihat langsung diterapkan penuh di frame ini (tanpa perataan, seperti V1): tidak ada lag tambahan.
  // MC_LOOK_SMOOTH_V1: ratakan geser-lihat antar frame (tau 35 ms); total putaran tetap, tanpa tambahan lag berarti
  {
    p->lyaw += in->look_dx; p->lpitch += in->look_dy;
    const float k = 1.0f - expf(-dt / 0.035f);
    float sy = p->lyaw * k, sp = p->lpitch * k;
    if (fabsf(p->lyaw) < 0.0003f) sy = p->lyaw;       // sisa kecil langsung habis (supaya deteksi diam di mc.c bisa jalan)
    if (fabsf(p->lpitch) < 0.0003f) sp = p->lpitch;
    p->yaw += sy; p->lyaw -= sy;
    p->pitch += sp; p->lpitch -= sp;
    if (p->pitch >= 1.45f || p->pitch <= -1.45f) p->lpitch = 0;   // sudah mentok: buang sisa
  }
  p->yaw += in->turn * dt * 2.2f;
  p->pitch += in->pitch * dt * 1.6f;
  if (p->pitch > 1.45f) p->pitch = 1.45f; if (p->pitch < -1.45f) p->pitch = -1.45f;

  // jaga-jaga: kalau entah bagaimana badan berada di dalam blok, angkat sampai bebas (tidak pernah terkunci)
  if (mc_box_hit(w, p->x, p->y, p->z)) {
    for (int i = 0; i < MC_H && mc_box_hit(w, p->x, p->y, p->z); i++) { p->y += 1.0f; p->camoff -= 1.0f; }
    p->vy = 0;
  }

  const int wet = mc_is_water(w, (int)floorf(p->x), (int)floorf(p->y + 0.9f), (int)floorf(p->z));
  p->swim = wet;
  const float sy = sinf(p->yaw), cy = cosf(p->yaw);
  const float spd = (in->sprint ? 6.2f : 4.3f) * (wet ? 0.6f : 1.0f);
  float f = in->fwd, s = in->side; const float m = sqrtf(f * f + s * s);
  if (m > 1.0f) { f /= m; s /= m; }
  const float wx = (sy * f + cy * s) * spd, wz = (cy * f - sy * s) * spd;

  int n = (int)ceilf(dt / 0.02f); if (n < 1) n = 1;                // sub-langkah <= 20 ms: tidak menembus lantai tipis
  const float h = dt / n;
  for (int i = 0; i < n; i++) {
    const float ra = p->ground ? 16.0f : (wet ? 5.0f : 8.0f);       // percepatan datar: mulus, bukan langsung
    const float k = ra * h > 1.0f ? 1.0f : ra * h;
    p->vx += (wx - p->vx) * k; p->vz += (wz - p->vz) * k;

    if (wet) {                                                       // berenang: tenggelam pelan, lompat = naik
      const float tv = in->jump ? 3.6f : -2.2f, kv = 6.0f * h > 1.0f ? 1.0f : 6.0f * h;
      p->vy += (tv - p->vy) * kv;
    } else {
      p->vy -= 28.0f * h; if (p->vy < -40.0f) p->vy = -40.0f;
      if (in->jump && p->ground) p->vy = 8.4f;
    }

    // gerak datar + naik 1 blok otomatis (kamera ikut naik mulus lewat camoff)
    const float nx = p->x + p->vx * h;
    if (!mc_box_hit(w, nx, p->y, p->z)) p->x = nx;
    else if ((p->ground || wet) && fabsf(p->vx) > 0.5f && !mc_box_hit(w, nx, p->y + 1.0f, p->z)) { p->x = nx; p->y += 1.0f; p->camoff -= 1.0f; }
    else p->vx = 0;
    const float nz = p->z + p->vz * h;
    if (!mc_box_hit(w, p->x, p->y, nz)) p->z = nz;
    else if ((p->ground || wet) && fabsf(p->vz) > 0.5f && !mc_box_hit(w, p->x, p->y + 1.0f, nz)) { p->z = nz; p->y += 1.0f; p->camoff -= 1.0f; }
    else p->vz = 0;

    const float ny = p->y + p->vy * h;
    if (!mc_box_hit(w, p->x, ny, p->z)) { p->y = ny; p->ground = 0; }
    else {
      p->ground = p->vy < 0; p->vy = 0;
      const float fl = floorf(p->y);
      if (p->ground && p->y - fl < 0.1f && !mc_box_hit(w, p->x, fl, p->z)) p->y = fl;   // rapatkan ke permukaan
    }
    p->camoff -= p->camoff * (14.0f * h > 1.0f ? 1.0f : 14.0f * h);
  }
  if (p->x < 0) p->x += MC_W; if (p->x >= MC_W) p->x -= MC_W;
  if (p->z < 0) p->z += MC_D; if (p->z >= MC_D) p->z -= MC_D;
  if (p->y < -4.0f) { p->y = (float)mc_ground(w, (int)p->x, (int)p->z); p->vy = 0; }  // jatuh keluar dunia (tidak seharusnya)

  if (p->cool > 0) p->cool -= dt;
  if ((in->brk || in->place) && p->cool <= 0) {
    int hh[3], pr[3];
    if (mc_pick(w, p, hh, pr)) {
      if (in->brk) {
        uint8_t* b = &w->b[MC_IDX(hh[0], hh[1], hh[2])];
        if (*b != B_BEDROCK) { *b = B_AIR; p->cool = 0.22f; }
      } else if (pr[1] >= 0 && pr[1] < MC_H) {
        uint8_t* b = &w->b[MC_IDX(pr[0], pr[1], pr[2])];
        if (*b == B_AIR || *b == B_WATER) {
          const uint8_t old = *b;
          *b = mc_hotbar[p->sel % MC_HOT];
          if (mc_box_hit(w, p->x, p->y, p->z)) {
            // blok jatuh tepat di bawah / di dalam kaki: pemain naik ke atasnya (menara). Ini jalan keluar dari lubang.
            const float ny = (float)pr[1] + 1.0f;
            if (pr[1] == (int)floorf(p->y) && ny - p->y <= 1.001f && !mc_box_hit(w, p->x, ny, p->z)) {
              p->camoff -= ny - p->y; p->y = ny; p->vy = 0; p->ground = 1; p->cool = 0.22f;
            } else *b = old;                                          // di badan / kepala sendiri: batal
          } else p->cool = 0.22f;
        }
      }
    }
  }
}

// ---------- grafis: palet + tekstur 16x16 ----------
// Palet 256 entri: 26 warna dasar x 9 tingkat (kabut 0..2 x muka 0..2) = 234, langit 11 (234..244), awan 245, UI 10 (246..255).
// Warna dasar 24 dan 25 = air (gelap / terang). Palet berubah mengikuti waktu (siang-malam) lewat mc_gfx_light().
#define MC_NBASE 26
#define MC_NSHADE 9
#define MC_SKY0 234
#define MC_NSKY 11
#define MC_CLOUD 245
#define MC_UI_WHITE 246
#define MC_UI_BLACK 247
#define MC_UI_GRAY 248
#define MC_UI_YELLOW 250
#define MC_UI_SLOT 254

typedef struct {
  uint8_t tex[B_COUNT][3][256]; uint16_t pal565[256]; uint8_t pal_rgb[256][3];
  int pal_key;       // kunci terkuantisasi palet saat ini (supaya palet baru dikirim ulang hanya kalau benar-benar berubah)
  int stars;         // 0..3 kepadatan bintang
} mc_gfx_t;

static uint8_t mc_texel(int b, int f, int x, int y) {      // f: 0 atas, 1 sisi, 2 bawah
  const int n = (int)(mc_hash(x + b * 31, y + f * 57 + b * 13, 0xC0FFEEu) >> 24);
  switch (b) {
    case B_GRASS: {
      if (f == 0) return n < 30 ? 15 : (n < 165 ? 0 : 1);
      const int dirt = n < 128 ? 2 : 3;
      if (f == 2) return dirt;
      const int e = 2 + (int)((mc_hash(x, 99, 5) >> 10) % 4u);
      return y < e ? (n < 140 ? 0 : 1) : dirt;
    }
    case B_DIRT: return n < 14 ? 5 : (n < 135 ? 2 : 3);
    case B_STONE: {       // bercak 3x2, bukan bintik acak
      const uint32_t c = mc_hash((x + (y / 2) * 2) / 3, y / 2, 41) % 10u;
      return n < 20 ? 6 : (c < 6 ? 4 : (c < 9 ? 5 : 6)); }
    case B_SAND: return n < 128 ? 7 : 8;
    case B_LOG: {
      if (f != 1) {
        const int ax = x * 2 - 15, ay = y * 2 - 15, d = ((ax < 0 ? -ax : ax) > (ay < 0 ? -ay : ay) ? (ax < 0 ? -ax : ax) : (ay < 0 ? -ay : ay)) / 2;
        if (d >= 7) return (mc_hash(x, y, 3) & 1) ? 9 : 10;
        return ((d / 2) & 1) ? 11 : 12;
      }
      return (mc_hash(x, 5, 9) >> 9) & 1 ? 9 : 10;
    }
    case B_LEAVES: { const uint32_t c = mc_hash(x / 2, y / 2, 57) % 6u; return n < 40 ? 14 : (c < 2 ? 13 : (c < 4 ? 15 : 14)); }
    case B_PLANKS:
      if (y % 4 == 3) return 17;
      if ((x + (y / 4) * 5) % 8 == 0) return 17;
      return n < 30 ? 17 : 16;
    case B_BEDROCK: return n < 128 ? 18 : 19;
    case B_BRICK: {
      if (y % 4 == 3) return 22;
      if (((x + (((y / 4) & 1) ? 4 : 0)) & 7) == 0) return 22;
      return n < 128 ? 20 : 21;
    }
    case B_COBBLE: {      // batu bulat: bongkahan tak beraturan dengan celah gelap
      const int cx = x + (y / 4) * 3;
      if (cx % 4 == 3 || y % 4 == 3) return 18;
      const uint32_t c = mc_hash(cx / 4, y / 4, 63) % 4u;
      return c == 0 ? 4 : (c == 1 ? 5 : (c == 2 ? 6 : 5));
    }
    case B_SANDSTONE:
      if (f != 1) return n < 70 ? 8 : 7;
      if (y % 8 == 7) return 12;                               // pita gelap tiap lapisan
      return n < 50 ? 8 : 7;
    case B_WATER: return n < 128 ? 24 : 25;
  }
  return 23;
}

// arah matahari (tod 0 = terbit): y = tinggi. Bulan di arah berlawanan.
static void mc_sun_dir(float tod, float s[3]) {
  const float a = tod * 6.2831853f, c = cosf(a), sn = sinf(a), z = 0.3f, il = 1.0f / sqrtf(c * c + sn * sn + z * z);
  s[0] = c * il; s[1] = sn * il; s[2] = z * il;
}
static void mc_light_params(float tod, float* d, float* ss) {      // d = terang siang 0..1, ss = kuat senja/fajar 0..1
  const float sh = sinf(tod * 6.2831853f);
  const float t = mc_clampf((sh + 0.22f) / 0.52f, 0.0f, 1.0f);
  *d = t * t * (3.0f - 2.0f * t);
  *ss = mc_clampf(1.0f - fabsf(sh) / 0.34f, 0.0f, 1.0f);
}

static void mc_pal_build(mc_gfx_t* g, float d, float ss) {
  static const uint8_t base[MC_NBASE][3] = {
    {96,168,48},{84,150,40},{134,96,67},{120,85,58},{128,128,128},{112,112,112},{140,140,140},{219,207,142},{205,192,128},
    {102,81,50},{86,68,40},{176,144,88},{160,130,78},{52,120,36},{42,100,28},{68,140,44},{170,130,80},{155,118,70},
    {60,60,60},{40,40,40},{150,70,55},{130,58,45},{190,180,170},{200,0,200},{38,96,190},{74,140,224} };
  static const float fb[3] = { 1.0f, 0.85f, 0.70f }, ff[3] = { 0.0f, 0.30f, 0.60f };
  static const float hazeD[3] = { 176, 204, 240 }, zenD[3] = { 70, 120, 220 };
  static const float hazeN[3] = { 14, 20, 46 }, zenN[3] = { 3, 5, 18 }, hazeS[3] = { 238, 150, 96 };
  float haze[3], zen[3], tint[3];
  const float lm = 0.34f + 0.66f * d;
  for (int k = 0; k < 3; k++) {
    haze[k] = hazeN[k] + (hazeD[k] - hazeN[k]) * d; zen[k] = zenN[k] + (zenD[k] - zenN[k]) * d;
    haze[k] += (hazeS[k] - haze[k]) * ss * 0.7f;
  }
  tint[0] = 1.0f - 0.42f * (1 - d);
  tint[1] = (1.0f - 0.20f * (1 - d)) * (1.0f - 0.12f * ss);
  tint[2] = 1.0f - 0.30f * ss;
  memset(g->pal_rgb, 0, sizeof g->pal_rgb);
  for (int i = 0; i < MC_NBASE; i++) for (int s = 0; s < MC_NSHADE; s++) {
    const int fog = s / 3, face = s % 3;
    for (int k = 0; k < 3; k++) {
      const float v = base[i][k] * fb[face] * lm * tint[k] * (1 - ff[fog]) + haze[k] * ff[fog] + 0.5f;
      g->pal_rgb[i * MC_NSHADE + s][k] = (uint8_t)mc_clampf(v, 0.0f, 255.0f);
    }
  }
  for (int i = 0; i < MC_NSKY; i++) for (int k = 0; k < 3; k++)
    g->pal_rgb[MC_SKY0 + i][k] = (uint8_t)(haze[k] + (zen[k] - haze[k]) * (i / (float)(MC_NSKY - 1)) + 0.5f);
  { static const float cd[3] = { 238, 243, 252 }, cn[3] = { 36, 42, 70 }, cs[3] = { 252, 190, 150 };
    for (int k = 0; k < 3; k++) { float v = cn[k] + (cd[k] - cn[k]) * d; v += (cs[k] - v) * ss * 0.5f; g->pal_rgb[MC_CLOUD][k] = (uint8_t)mc_clampf(v, 0, 255); } }
  static const uint8_t ui[10][3] = { {255,255,255},{0,0,0},{130,130,130},{70,70,70},{250,210,60},{220,50,50},{60,200,70},{70,120,220},{50,50,50},{20,20,20} };
  for (int i = 0; i < 10; i++) for (int k = 0; k < 3; k++) g->pal_rgb[MC_UI_WHITE + i][k] = ui[i][k];
  for (int i = 0; i < 256; i++)       // RGB565 asli (r<<11|g<<5|b); sl_put16 menulisnya little-endian, sama dengan DOOM
    g->pal565[i] = (uint16_t)(((g->pal_rgb[i][0] >> 3) << 11) | ((g->pal_rgb[i][1] >> 2) << 5) | (g->pal_rgb[i][2] >> 3));
  g->stars = d < 0.5f ? (int)((0.5f - d) * 6.0f) + (d < 0.3f) : 0;     // makin gelap makin banyak (0..3)
  if (g->stars > 3) g->stars = 3;
}

// Perbarui palet sesuai waktu. Hanya dibangun ulang kalau kuantisasinya berubah (kira-kira tiap 2-3 detik saat senja/fajar,
// tidak sama sekali di tengah hari / tengah malam), supaya link SPI tidak terus-menerus mengirim frame penuh.
static void mc_gfx_light(mc_gfx_t* g, float tod) {
  float d, ss; mc_light_params(tod, &d, &ss);
  const int dq = (int)(d * 24.0f + 0.5f), sq = (int)(ss * 8.0f + 0.5f), key = dq * 16 + sq;
  if (key == g->pal_key) return;
  g->pal_key = key; mc_pal_build(g, dq / 24.0f, sq / 8.0f);
}

static void mc_gfx_init(mc_gfx_t* g) {
  memset(g->tex, 23, sizeof g->tex);
  for (int b = 1; b < B_COUNT; b++) for (int f = 0; f < 3; f++) for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++)
    g->tex[b][f][y * 16 + x] = mc_texel(b, f, x, y);
  g->pal_key = -1; mc_gfx_light(g, 0.2f);
}

// ---------- renderer ----------
// scale 1 = 320x200 penuh, 2 = 160x100 diperbesar 2x, 4 = 80x50 diperbesar 4x (MC_SCALE_N_V1, untuk ESP32-S3 tanpa Luckfox). (tx,ty,tz) = blok yang disorot (garis tepi hitam), ty < 0 = tidak ada.
static void mc_render(const mc_world_t* w, const mc_gfx_t* g, const mc_player_t* p, uint8_t* out, int scale, int tx, int ty, int tz) {
  static float A[MC_OUT_W][3] MC_EXT_BSS, Bv[MC_OUT_H][3] MC_EXT_BSS;
  static const float bayer[16] = { 0.5f/16, 8.5f/16, 2.5f/16, 10.5f/16, 12.5f/16, 4.5f/16, 14.5f/16, 6.5f/16,
                                   3.5f/16, 11.5f/16, 1.5f/16, 9.5f/16, 15.5f/16, 7.5f/16, 13.5f/16, 5.5f/16 };
  const int rw = MC_OUT_W / scale, rh = MC_OUT_H / scale;
  const float sy = sinf(p->yaw), cy = cosf(p->yaw), sp = sinf(p->pitch), cp = cosf(p->pitch);
  const float f[3] = { sy * cp, sp, cy * cp }, r[3] = { cy, 0, -sy }, u[3] = { -sy * sp, cp, -cy * sp };
  const float TX = 0.70f, TY = TX * MC_OUT_H / MC_OUT_W;
  for (int x = 0; x < rw; x++) { const float c = ((x + 0.5f) / rw * 2 - 1) * TX; for (int k = 0; k < 3; k++) A[x][k] = f[k] + r[k] * c; }
  for (int y = 0; y < rh; y++) { const float c = -((y + 0.5f) / rh * 2 - 1) * TY; for (int k = 0; k < 3; k++) Bv[y][k] = u[k] * c; }
  const float ox = p->x, oy = p->y + MC_EYE + p->camoff, oz = p->z, fogk = 3.0f / (MC_MAXT - MC_FOG0);
  const int cx0 = (int)floorf(ox), cy0 = (int)floorf(oy), cz0 = (int)floorf(oz);
  const int uw = mc_is_water(w, cx0, cy0, cz0);                     // mata di dalam air
  float sun[3]; mc_sun_dir(p->tod, sun);
  const int ph = (int)(p->tod * MC_DAYLEN * 1.6f);                  // fase animasi air
  const float drift = p->tod * MC_DAYLEN * 0.8f;                    // awan bergeser pelan
  const uint8_t* wb = w->b;
  uint8_t row[MC_OUT_W];

  for (int y = 0; y < rh; y++) {
    for (int x = 0; x < rw; x++) {
      const float dx = A[x][0] + Bv[y][0], dy = A[x][1] + Bv[y][1], dz = A[x][2] + Bv[y][2];
      int ix = cx0, iy = cy0, iz = cz0;
      const float adx = fabsf(dx), ady = fabsf(dy), adz = fabsf(dz);
      const float ixv = adx > 1e-8f ? 1.0f / adx : 1e30f, iyv = ady > 1e-8f ? 1.0f / ady : 1e30f, izv = adz > 1e-8f ? 1.0f / adz : 1e30f;
      const int sx = dx < 0 ? -1 : 1, sy_ = dy < 0 ? -1 : 1, sz = dz < 0 ? -1 : 1;
      float tmx = adx > 1e-8f ? (dx < 0 ? ox - ix : ix + 1 - ox) * ixv : 1e30f;
      float tmy = ady > 1e-8f ? (dy < 0 ? oy - iy : iy + 1 - oy) * iyv : 1e30f;
      float tmz = adz > 1e-8f ? (dz < 0 ? oz - iz : iz + 1 - oz) * izv : 1e30f;
      float t = 0, wt = -1.0f; int axis = 0, wax = 0; uint8_t blk = 0;
      for (;;) {
        if (tmx < tmy) { if (tmx < tmz) { axis = 0; t = tmx; ix += sx; tmx += ixv; } else { axis = 2; t = tmz; iz += sz; tmz += izv; } }
        else           { if (tmy < tmz) { axis = 1; t = tmy; iy += sy_; tmy += iyv; } else { axis = 2; t = tmz; iz += sz; tmz += izv; } }
        if (t > MC_MAXT || (unsigned)iy >= (unsigned)MC_H) break;
        blk = wb[MC_IDX(ix, iy, iz)];
        if (blk == B_WATER) { if (!uw && wt < 0) { wt = t; wax = axis; } blk = 0; continue; }   // air: catat permukaan pertama, terus menembus
        if (blk) break;
      }
      uint8_t px;
      if (!blk) {
        if (uw) px = (uint8_t)(24 * MC_NSHADE + 1 * 3 + 2);
        else {
          const float len = sqrtf(dx * dx + dy * dy + dz * dz), il = 1.0f / len;
          int s = (int)(dy * il * 30.0f); if (s < 0) s = 0; if (s >= MC_NSKY) s = MC_NSKY - 1;
          px = (uint8_t)(MC_SKY0 + s);
          const float dot = (dx * sun[0] + dy * sun[1] + dz * sun[2]) * il;
          if (dot > 0.9984f && sun[1] > -0.12f) px = MC_UI_YELLOW;                         // matahari
          else if (-dot > 0.9984f && -sun[1] > -0.12f) px = MC_UI_WHITE;                   // bulan
          else if (g->stars && dy > 0.02f * len) {                                         // bintang (diam di langit)
            const uint32_t qx = (uint32_t)(int)(dx * il * 150.0f + 300.0f), qy = (uint32_t)(int)(dy * il * 150.0f + 300.0f), qz = (uint32_t)(int)(dz * il * 150.0f + 300.0f);
            if (mc_hash(qx, qz * 2654435761u + qy, 31) % 900u < (uint32_t)g->stars * 2u) px = MC_UI_WHITE;
          }
          if (dy > 0.04f * len) {                                                          // awan kotak di ketinggian tetap
            const float k = (MC_H + 12 - oy) / dy;
            if (k > 0 && mc_hash((uint32_t)((int)floorf((ox + dx * k + drift) / 6) & 255), (uint32_t)((int)floorf((oz + dz * k) / 6) & 255), 77) % 100u < 22u) px = MC_CLOUD;
          }
        }
      } else {
        const float hx = ox + dx * t, hy = oy + dy * t, hz = oz + dz * t;
        float uu, vv; int face, lvl;
        if (axis == 0)      { uu = hz - iz; vv = 1 - (hy - iy); face = 1; lvl = 1; }
        else if (axis == 2) { uu = hx - ix; vv = 1 - (hy - iy); face = 1; lvl = 2; }
        else                { uu = hx - ix; vv = hz - iz; face = dy < 0 ? 0 : 2; lvl = dy < 0 ? 0 : 2; }
        const int ui_ = (int)(uu * 16) & 15, vi = (int)(vv * 16) & 15;
        int fl = 0;
        if (uw) { fl = (int)(t * 0.22f + bayer[(y & 3) * 4 + (x & 3)]); if (fl > 1) fl = 1; }   // di dalam air: pekat, kabut hanya sampai tingkat 1
        else if (t > MC_FOG0) fl = (int)((t - MC_FOG0) * fogk + bayer[(y & 3) * 4 + (x & 3)]);   // kabut baru mulai jauh: dekat = bersih, tanpa titik
        if (fl > 2) fl = 2;
        int bs = g->tex[blk][face][vi * 16 + ui_];
        if (uw) bs = 24;
        if (ix == tx && iy == ty && iz == tz && (ui_ == 0 || ui_ == 15 || vi == 0 || vi == 15)) px = MC_UI_BLACK;
        else px = (uint8_t)(bs * MC_NSHADE + fl * 3 + lvl);
      }
      if (wt >= 0.0f) {                                         // permukaan air di depan benda: campur (dither) air dengan isi di bawahnya
        const float hx = ox + dx * wt, hy = oy + dy * wt, hz = oz + dz * wt;
        float uu, vv; int lvl;
        if (wax == 1) { uu = hx - floorf(hx); vv = hz - floorf(hz); lvl = dy < 0 ? 0 : 2; }
        else if (wax == 0) { uu = hz - floorf(hz); vv = 1 - (hy - floorf(hy)); lvl = 1; }
        else { uu = hx - floorf(hx); vv = 1 - (hy - floorf(hy)); lvl = 2; }
        const int wi = (int)(uu * 16) & 15, wv = (int)(vv * 16) & 15;
        const int wave = (((wi * 2 + wv + ph) & 15) < 2) != ((mc_hash((uint32_t)wi, (uint32_t)wv, 9u) & 15u) == 0u);
        int wf = 0; if (wt > MC_FOG0) wf = (int)((wt - MC_FOG0) * fogk + bayer[(y & 3) * 4 + (x & 3)]);
        if (wf > 2) wf = 2;
        const uint8_t wpx = (uint8_t)((wave ? 25 : 24) * MC_NSHADE + wf * 3 + lvl);
        const float depth = (blk ? t : MC_MAXT) - wt, thr = 0.5f + 0.5f * mc_clampf(depth * (1.0f / 3.0f), 0.0f, 1.0f);
        if (bayer[(y & 3) * 4 + (x & 3)] < thr) px = wpx;
      }
      for (int k = 0; k < scale; k++) row[x * scale + k] = px;
    }
    for (int k = 0; k < scale; k++) memcpy(out + (y * scale + k) * MC_OUT_W, row, MC_OUT_W);   // MC_SCALE_N_V1: skala 1, 2, 4 (pembagi 320 dan 200)
  }

  // HUD: crosshair + hotbar (9 slot)
  for (int i = -4; i <= 4; i++) if (i < -1 || i > 1) { out[(MC_OUT_H / 2) * MC_OUT_W + MC_OUT_W / 2 + i] = MC_UI_WHITE; out[(MC_OUT_H / 2 + i) * MC_OUT_W + MC_OUT_W / 2] = MC_UI_WHITE; }
  const int x0 = (MC_OUT_W - MC_HOT * 20) / 2, y0 = MC_OUT_H - 21;
  for (int i = 0; i < MC_HOT; i++) {
    const int sx0 = x0 + i * 20, sel = (i == p->sel % MC_HOT);
    for (int yy = 0; yy < 18; yy++) for (int xx = 0; xx < 18; xx++) {
      const int edge = xx == 0 || yy == 0 || xx == 17 || yy == 17;
      uint8_t c = edge ? (sel ? MC_UI_WHITE : MC_UI_GRAY) : MC_UI_SLOT;
      if (!edge) c = (uint8_t)(g->tex[mc_hotbar[i]][1][(yy - 1) * 16 + (xx - 1)] * MC_NSHADE);
      out[(y0 + yy) * MC_OUT_W + sx0 + xx] = c;
    }
  }
}

// ---------- simpan / muat ----------
// MCW2 = pemain format baru. MCW1 (simpanan lama) tetap bisa dimuat; field baru diisi nilai awal.
#define MC_MAGIC1 0x3157434Du   /* "MCW1" */
#define MC_MAGIC2 0x3257434Du   /* "MCW2" */
static int mc_save(const char* path, const mc_world_t* w, const mc_player_t* p) {
  char tmp[300]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE* f = fopen(tmp, "wb"); if (!f) return -1;
  const uint32_t hdr[5] = { MC_MAGIC2, MC_W, MC_D, MC_H, w->seed };
  int ok = fwrite(hdr, sizeof hdr, 1, f) == 1 && fwrite(p, sizeof *p, 1, f) == 1 && fwrite(w->b, sizeof w->b, 1, f) == 1;
  ok = (fclose(f) == 0) && ok;
  if (!ok) { remove(tmp); return -1; }
  return rename(tmp, path) == 0 ? 0 : -1;
}
static int mc_load(const char* path, mc_world_t* w, mc_player_t* p) {
  FILE* f = fopen(path, "rb"); if (!f) return -1;
  uint32_t hdr[5]; mc_player_t pp; memset(&pp, 0, sizeof pp);
  int ok = fread(hdr, sizeof hdr, 1, f) == 1 && (hdr[0] == MC_MAGIC1 || hdr[0] == MC_MAGIC2) && hdr[1] == MC_W && hdr[2] == MC_D && hdr[3] == MC_H;
  if (ok && hdr[0] == MC_MAGIC2) ok = fread(&pp, sizeof pp, 1, f) == 1;
  else if (ok) { mc_player_v1_t o; ok = fread(&o, sizeof o, 1, f) == 1; if (ok) { memcpy(&pp, &o, sizeof o); pp.tod = 0.2f; } }
  ok = ok && fread(w->b, sizeof w->b, 1, f) == 1;
  fclose(f);
  if (!ok) return -1;
  if (!(pp.tod >= 0.0f && pp.tod < 1.0f)) pp.tod = 0.2f;          // tahan terhadap file rusak
  w->seed = hdr[4]; *p = pp; return 0;
}
