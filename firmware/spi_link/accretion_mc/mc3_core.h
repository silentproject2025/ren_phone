#pragma once
// mc3_core.h -- inti game voxel "Minecraft clone" untuk LUCKFOX saja (MC_CORE_V3): dunia, blok, fisika, mob, inventaris + crafting, renderer DDA, HUD, menu.
// Tidak tahu apa pun soal SPI atau layar: dipakai Luckfox (luckfox/mc.c) dan tes PC (test/mc3_pc.c).
// BUKAN pengganti mc_core.h (v2): mc_core.h tetap dipakai bersama mode lokal ESP32-S3 (firmware/phone/mc_local_renphone.ino, salinannya di
// firmware/phone/mc_core.h harus identik). Dunia v3 (768 KB + larik render ~330 KB) tidak muat / tidak perlu di ESP32, jadi file ini tidak disalin ke phone/.
// C99, tanpa alokasi dinamis. Keluaran = frame 320x200 indeks palet (format yang sama dengan DOOM: vframe.h).
//
// Dunia 128 x 48 x 128 (X, Y tinggi, Z), 1 byte per blok (768 KB). Dunia MENYAMBUNG di sumbu X dan Z (torus), jadi
// tidak ada tepi. Derau terrain periodik supaya sambungannya mulus.
//
// V3 (dibanding V2): dunia 4x lebih luas + biome (rumput / gurun / salju), gua + bijih (batu bara, besi, emas, berlian),
// kaca, obor (menerangi sekitar), kaktus, AIR MENGALIR, mob (zombie malam / gua, babi siang) + nyawa + mati/respawn,
// inventaris + crafting (mode Survival) atau semua blok (mode Kreatif), 3 slot dunia, bayangan sudut (AO), langit gelap
// di gua, renderer lebih cepat (batas tinggi dunia, resolusi adaptif diatur mc.c).
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#define MC_W 128
#define MC_D 128
#define MC_H 48
#define MC_VOL (MC_W * MC_D * MC_H)
#define MC_OUT_W 320
#define MC_OUT_H 200
#define MC_REACH 5.0f      // jangkauan tangan (blok)
#define MC_MAXT  32.0f     // jarak pandang (blok)
#define MC_FOG0  24.0f     // kabut mulai di jarak ini (blok)
// MC_VIEW_ADAPT_V1: jarak pandang yang berlaku saat ini (mc.c menurunkannya dulu sebelum resolusi, lalu menaikkannya lagi). Kabut ikut: mulai di 37,5% jarak.
static float mc_view_maxt = MC_MAXT;
static inline void mc_set_view(float maxt) { if (!(maxt >= 12.0f)) maxt = 12.0f; if (maxt > MC_MAXT) maxt = MC_MAXT; mc_view_maxt = maxt; }
static inline float mc_view_fog0(void) { return mc_view_maxt * (MC_FOG0 / MC_MAXT); }
#define MC_EYE   1.62f
#define MC_BODY_H 1.8f
#define MC_BODY_HW 0.3f
#define MC_SEA   14        // sel air tertinggi (permukaan air di y = MC_SEA + 1)
#define MC_HOT   9         // jumlah slot hotbar
#define MC_MAXTORCH 160
#define MC_MAXMOB 12
#define MC_MAXCHEST 32     // MC_FARM_V1: peti per dunia
#define MC_MAXCROP 256     // tanaman gandum per dunia
#define MC_INVCOL 12       // kolom grid inventaris / peti
#define MC_WQ 16384        // antrean pembaruan air (pangkat 2)
#ifndef MC_DAYLEN
#define MC_DAYLEN 600.0f   // detik untuk satu hari penuh (siang + malam)
#endif

// id blok lama TIDAK berubah; blok baru ditambah di belakang. Air mengalir = B_FLOW6..B_FLOW1 (makin besar makin tipis).
enum { B_AIR, B_GRASS, B_DIRT, B_STONE, B_SAND, B_LOG, B_LEAVES, B_PLANKS, B_BEDROCK, B_BRICK, B_COBBLE, B_WATER, B_SANDSTONE,
       B_SNOW, B_GLASS, B_TORCH, B_CACTUS, B_COAL, B_IRON, B_GOLD, B_DIAMOND,
       B_FLOW6, B_FLOW5, B_FLOW4, B_FLOW3, B_FLOW2, B_FLOW1, B_FURNACE, B_BED, B_CHEST, B_FARM, B_WHEAT0, B_WHEAT1, B_WHEAT2, B_WHEAT3, B_COUNT };
// MC_TOOLS_V1: ITEM = benda yang bukan blok (tidak bisa dipasang). Id-nya menyambung setelah blok, jadi inv[] dan hot[]
// memakai satu ruang id (blok + item). Tingkat alat: 0 kayu, 1 batu, 2 besi, 3 berlian.
enum { I_INGOT = B_COUNT, I_PORK, I_COOKED, I_PICK0, I_PICK1, I_PICK2, I_PICK3, I_AXE0, I_AXE1, I_AXE2, I_AXE3,
       I_SWORD0, I_SWORD1, I_SWORD2, I_SWORD3,
       I_SEED, I_WHEAT, I_BREAD, I_HOE, I_BUCKET, I_WBUCKET, I_BEEF, I_STEAK, I_CHICKEN, I_CCHICKEN, MC_NID };
// blok yang bisa dimiliki / ditaruh pemain (urutan = urutan di layar inventaris)
#define MC_NITEM 47
static const uint8_t mc_items[MC_NITEM] = { B_DIRT, B_COBBLE, B_STONE, B_SAND, B_LOG, B_PLANKS, B_BRICK, B_LEAVES, B_SANDSTONE,
                                            B_SNOW, B_GLASS, B_TORCH, B_CACTUS, B_COAL, B_IRON, B_GOLD, B_DIAMOND, B_GRASS, B_WATER,
                                            B_FURNACE, B_BED, I_INGOT, I_PORK, I_COOKED, I_PICK0, I_PICK1, I_PICK2, I_PICK3,
                                            I_AXE0, I_AXE1, I_AXE2, I_AXE3, I_SWORD0, I_SWORD1, I_SWORD2, I_SWORD3,
                                            B_CHEST, I_SEED, I_WHEAT, I_BREAD, I_HOE, I_BUCKET, I_WBUCKET, I_BEEF, I_STEAK, I_CHICKEN, I_CCHICKEN };
static const uint8_t mc_hot_default[MC_HOT] = { B_DIRT, B_COBBLE, B_PLANKS, B_TORCH, B_GLASS, B_LOG, B_SAND, B_BRICK, B_STONE };
static const char* const mc_name[MC_NID] = { "UDARA", "RUMPUT", "TANAH", "BATU", "PASIR", "KAYU", "DAUN", "PAPAN", "BEDROCK", "BATA", "BATU BULAT",
  "AIR", "BATU PASIR", "SALJU", "KACA", "OBOR", "KAKTUS", "BATU BARA", "BIJIH BESI", "BIJIH EMAS", "BERLIAN", "AIR", "AIR", "AIR", "AIR", "AIR", "AIR",
  "TUNGKU", "KASUR", "PETI", "LADANG", "GANDUM", "GANDUM", "GANDUM", "GANDUM", "BATANG BESI", "DAGING MENTAH", "DAGING MATANG",
  "BELIUNG KAYU", "BELIUNG BATU", "BELIUNG BESI", "BELIUNG BERLIAN", "KAPAK KAYU", "KAPAK BATU", "KAPAK BESI", "KAPAK BERLIAN",
  "PEDANG KAYU", "PEDANG BATU", "PEDANG BESI", "PEDANG BERLIAN",
  "BENIH", "GANDUM", "ROTI", "CANGKUL", "EMBER", "EMBER AIR", "SAPI MENTAH", "STEAK", "AYAM MENTAH", "AYAM MATANG" };

static inline int mc_isw(int b) { return b == B_WATER || (b >= B_FLOW6 && b <= B_FLOW1); }
static inline int mc_wlev(int b) { return b == B_WATER ? 7 : ((b >= B_FLOW6 && b <= B_FLOW1) ? 27 - b : 0); }
static inline uint8_t mc_wid(int lev) { return lev >= 7 ? (uint8_t)B_WATER : (uint8_t)(B_FLOW6 + (6 - lev)); }
static inline int mc_isw_wheat(int b) { return b >= B_WHEAT0 && b <= B_WHEAT3; }
static inline int mc_blk_see(int b) { return b == B_GLASS || b == B_TORCH || mc_isw_wheat(b); }   // texel bisa bolong
static inline int mc_blk_solid(int b) { return b != B_AIR && !mc_isw(b) && b != B_TORCH && !mc_isw_wheat(b); }          // menghalangi badan
static inline int mc_blk_opaque(int b) { return mc_blk_solid(b) && b != B_GLASS && b != B_LEAVES; } // menghalangi cahaya langit

#define MC_IDX(x, y, z) (((((y) * MC_D) + ((z) & (MC_D - 1))) * MC_W) + ((x) & (MC_W - 1)))
#define MC_COL(x, z) ((((z) & (MC_D - 1)) * MC_W) + ((x) & (MC_W - 1)))

typedef struct {
  uint8_t b[MC_VOL];
  uint8_t top[MC_W * MC_D];     // 1 + y blok penghalang cahaya tertinggi per kolom (0 = tidak ada): di atasnya langit terbuka
  uint32_t seed;
  int hmax;                     // batas atas: di atas ini pasti tidak ada blok (renderer berhenti lebih cepat)
  int ntorch; uint8_t tx[MC_MAXTORCH], ty[MC_MAXTORCH], tz[MC_MAXTORCH];
  uint32_t wq[MC_WQ]; uint32_t wqh, wqt;   // antrean sel air yang perlu dihitung ulang
  int ncrop; uint32_t crop[MC_MAXCROP];     // indeks sel gandum
} mc_world_t;

typedef struct {
  float x, y, z, vx, vy, vz, yaw, pitch, cool; int ground, sel;
  float tod;       // waktu dalam sehari 0..1 (0 = matahari terbit, 0.25 = siang, 0.5 = terbenam, 0.75 = tengah malam)
  float camoff;    // selisih tinggi kamera (<= 0) supaya naik tangga / naik blok terlihat mulus, meluruh ke 0
  float lyaw, lpitch;  // sisa geser-lihat yang belum diterapkan (diperhalus)
  int swim;        // 1 = badan di dalam air
  float hp, hurt, regen, air, peak, dmg_t;   // nyawa (20 = 10 hati), kilat merah, pemulihan, napas (detik), tinggi puncak lompatan, jeda lemas tenggelam
  int dead; float dead_t;
} mc_player_t;
typedef struct {
  float fwd, side;      // -1..1 (maju, geser kanan)
  float turn;           // -1..1 putar (rad/dtk x 2,2)
  float pitch;          // -1..1 dongak/tunduk (dari tombol)
  float look_dx;        // putaran yaw langsung (radian) dari geser-lihat
  float look_dy;        // putaran pitch langsung (radian), positif = menunduk
  int jump, brk, place, sprint;
} mc_input_t;

enum { MOB_NONE, MOB_ZOMBIE, MOB_PIG, MOB_CREEPER, MOB_COW, MOB_CHICKEN, MOB_SKELETON };
typedef struct { uint8_t type; float x, y, z, vx, vy, vz, yaw, hp, hurt, atk, ph, wt, wyaw; int ground; float fuse, love, breed_cd; } mc_mob_t;   // MC_BREED_V1: love/breed_cd tidak disimpan
typedef struct { uint8_t used, x, y, z; uint16_t n[MC_NID]; } mc_chest_t;

#define MC_NWORLD 10
enum { MC_REQ_NONE, MC_REQ_SAVE, MC_REQ_SLOT, MC_REQ_NEW };
typedef struct {
  mc_world_t w; mc_player_t p; mc_mob_t mob[MC_MAXMOB];
  uint16_t inv[MC_NID]; uint8_t hot[MC_HOT];
  int mode;                  // 0 = Survival, 1 = Kreatif
  int menu, mtab, mcur;      // menu terbuka?, tab (0 inventaris, 1 crafting, 2 pengaturan), kursor
  float msg_t; char msg[40];
  float spawn_t, wacc, newconf;
  int armor, bow, rain; float weather_t, anim_t;   // MC_GEAR_V1 (armor 0..2 dan busur disimpan di ekor berkas; cuaca tidak)
  uint32_t rng;
  int req, req_arg;          // permintaan ke mc.c (simpan / ganti slot dunia / dunia baru)
  float spx, spy, spz;       // titik lahir
  int slot;                  // slot dunia aktif 1..MC_NWORLD
  int pick;                  // nomor dunia yang dipilih di menu (0 = dunia aktif)
  float food, hunger_t, starve_t, eat_t;       // MC_HUNGER_V1: kenyang 0..20 (di luar mc_player_t supaya berkas lama tetap terbaca; disimpan di ekor berkas)
  mc_chest_t chest[MC_MAXCHEST]; int chest_i, chest_put; float grow_t;
  int mine_x, mine_y, mine_z; float mine_t, mine_need;   // MC_TOOLS_V1: kemajuan menggali blok yang dibidik (tidak disimpan)
} mc_game_t;

static inline float mc_clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline uint32_t mc_rnd(mc_game_t* g) { uint32_t x = g->rng; x ^= x << 13; x ^= x >> 17; x ^= x << 5; g->rng = x ? x : 0x9E3779B9u; return g->rng; }
static inline float mc_rndf(mc_game_t* g) { return (mc_rnd(g) >> 8) * (1.0f / 16777216.0f); }

// ---------- derau ----------
static inline uint32_t mc_hash(uint32_t x, uint32_t z, uint32_t s) {
  uint32_t h = x * 374761393u + z * 668265263u + s * 2246822519u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}
// derau nilai periodik (periode MC_W blok), cell = ukuran sel dalam blok (pangkat 2, <= MC_W)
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
// derau 3D: periodik di X dan Z, tidak di Y (untuk gua)
static float mc_vnoise3(float x, float y, float z, int cell, uint32_t seed) {
  const int per = MC_W / cell;
  const float fx = x / cell, fy = y / cell, fz = z / cell;
  const int ix = (int)fx, iy = (int)fy, iz = (int)fz;
  float tx = fx - ix, ty = fy - iy, tz = fz - iz;
  tx = tx * tx * (3.0f - 2.0f * tx); ty = ty * ty * (3.0f - 2.0f * ty); tz = tz * tz * (3.0f - 2.0f * tz);
  const int x0 = ix % per, x1 = (ix + 1) % per, z0 = iz % per, z1 = (iz + 1) % per;
  const uint32_t s0 = seed + (uint32_t)iy * 2654435761u, s1 = seed + (uint32_t)(iy + 1) * 2654435761u;
  const float k = 1.0f / 4294967295.0f;
  const float a0 = mc_hash(x0, z0, s0) * k, b0 = mc_hash(x1, z0, s0) * k, c0 = mc_hash(x0, z1, s0) * k, d0 = mc_hash(x1, z1, s0) * k;
  const float a1 = mc_hash(x0, z0, s1) * k, b1 = mc_hash(x1, z0, s1) * k, c1 = mc_hash(x0, z1, s1) * k, d1 = mc_hash(x1, z1, s1) * k;
  const float l0 = (a0 + (b0 - a0) * tx) + ((c0 + (d0 - c0) * tx) - (a0 + (b0 - a0) * tx)) * tz;
  const float l1 = (a1 + (b1 - a1) * tx) + ((c1 + (d1 - c1) * tx) - (a1 + (b1 - a1) * tx)) * tz;
  return l0 + (l1 - l0) * ty;
}

static int mc_height(uint32_t seed, int x, int z) {
  float n = 0.38f * mc_vnoise((float)x, (float)z, 64, seed) + 0.30f * mc_vnoise((float)x, (float)z, 32, seed + 1) +
            0.20f * mc_vnoise((float)x, (float)z, 16, seed + 2) + 0.12f * mc_vnoise((float)x, (float)z, 8, seed + 3);
  n = (n - 0.5f) * 1.9f + 0.5f;
  n = mc_clampf(n, 0.0f, 1.0f);
  return 7 + (int)(n * 26.0f);          // 7..33
}

static inline int mc_getb(const mc_world_t* w, int x, int y, int z) {
  if (y < 0) return B_BEDROCK;
  if (y >= MC_H) return B_AIR;
  return w->b[MC_IDX(x, y, z)];
}

static void mc_top_col(mc_world_t* w, int x, int z) {
  int y = MC_H - 1, any = 0;
  for (; y >= 0; y--) {
    const uint8_t b = w->b[MC_IDX(x, y, z)];
    if (b && !any) { any = 1; if (y + 1 > w->hmax) w->hmax = y + 1; }
    if (mc_blk_opaque(b)) break;
  }
  w->top[MC_COL(x, z)] = (uint8_t)(y + 1);
}
static void mc_rebuild_aux(mc_world_t* w) {      // peta tinggi + daftar obor (setelah dunia dibuat / dimuat)
  w->hmax = 0; w->ntorch = 0; w->wqh = w->wqt = 0; w->ncrop = 0;
  for (uint32_t i = 0; i < MC_VOL; i++) if (mc_isw_wheat(w->b[i]) && w->ncrop < MC_MAXCROP) w->crop[w->ncrop++] = i;
  for (int z = 0; z < MC_D; z++) for (int x = 0; x < MC_W; x++) mc_top_col(w, x, z);
  for (int y = 0; y < MC_H; y++) for (int z = 0; z < MC_D; z++) for (int x = 0; x < MC_W; x++)
    if (w->b[MC_IDX(x, y, z)] == B_TORCH && w->ntorch < MC_MAXTORCH) { w->tx[w->ntorch] = (uint8_t)x; w->ty[w->ntorch] = (uint8_t)y; w->tz[w->ntorch] = (uint8_t)z; w->ntorch++; }
}

static void mc_wpush(mc_world_t* w, int x, int y, int z) {
  if (y < 0 || y >= MC_H) return;
  if (w->wqt - w->wqh >= MC_WQ) return;
  w->wq[w->wqt++ & (MC_WQ - 1)] = (uint32_t)MC_IDX(x, y, z);
}
// ubah satu blok + jaga data turunan (peta tinggi, daftar obor, antrean air)
#define MC_NCH ((MC_W / 16) * (MC_D / 16))
static uint8_t mc_chs[MC_NCH]; static int mc_tri_on = 1;   // 0 belum disusun, 1 siap, 2 berubah   // MC_TRI_V1
static void mc_set(mc_world_t* w, int x, int y, int z, int nb) {
  if (y < 0 || y >= MC_H) return;
  x &= MC_W - 1; z &= MC_D - 1;
  const int ob = w->b[MC_IDX(x, y, z)];
  if (ob == nb) return;
  w->b[MC_IDX(x, y, z)] = (uint8_t)nb;
  { const int rad = (ob == B_TORCH || nb == B_TORCH) ? 6 : 1;                    // MC_TRI_V2: tandai potongan terdampak
    for (int dz = -rad; dz <= rad; dz += rad) for (int dx = -rad; dx <= rad; dx += rad) {
      const int id = ((z + dz) & (MC_D - 1)) / 16 * (MC_W / 16) + ((x + dx) & (MC_W - 1)) / 16; if (mc_chs[id] == 1) mc_chs[id] = 2; } }
  if (ob == B_TORCH) {
    for (int i = 0; i < w->ntorch; i++) if (w->tx[i] == x && w->ty[i] == y && w->tz[i] == z) {
      w->ntorch--; w->tx[i] = w->tx[w->ntorch]; w->ty[i] = w->ty[w->ntorch]; w->tz[i] = w->tz[w->ntorch]; break; }
  }
  if (nb == B_TORCH && w->ntorch < MC_MAXTORCH) { w->tx[w->ntorch] = (uint8_t)x; w->ty[w->ntorch] = (uint8_t)y; w->tz[w->ntorch] = (uint8_t)z; w->ntorch++; }
  if (mc_isw_wheat(ob) != mc_isw_wheat(nb)) {
    const uint32_t id = (uint32_t)MC_IDX(x, y, z);
    if (mc_isw_wheat(nb)) { if (w->ncrop < MC_MAXCROP) w->crop[w->ncrop++] = id; }
    else for (int i = 0; i < w->ncrop; i++) if (w->crop[i] == id) { w->crop[i] = w->crop[--w->ncrop]; break; }
  }
  if (mc_blk_opaque(ob) != mc_blk_opaque(nb) || (nb && y + 1 > w->hmax)) mc_top_col(w, x, z);
  mc_wpush(w, x, y, z);
  mc_wpush(w, x + 1, y, z); mc_wpush(w, x - 1, y, z); mc_wpush(w, x, y, z + 1); mc_wpush(w, x, y, z - 1);
  mc_wpush(w, x, y + 1, z); mc_wpush(w, x, y - 1, z);
  if (ob == B_FARM && y + 1 < MC_H && mc_isw_wheat(w->b[MC_IDX(x, y + 1, z)])) mc_set(w, x, y + 1, z, B_AIR);   // ladang hilang: gandum ikut
}

// Air mengalir: tiap sel udara / air-mengalir dihitung ulang dari tetangganya. Sumber (B_WATER) tetap. Air di atas = jatuh (tingkat 6);
// tetangga datar bertingkat L menyebar L-1, tapi hanya kalau di bawah tetangga itu padat (kalau tidak, ia jatuh dulu).
// Sumber hilang -> aliran menyusut bertahap. Hanya sel yang berubah yang memicu tetangganya, jadi pasti berhenti.
static int mc_water_step(mc_world_t* w, int maxn) {
  int done = 0;
  static const int dx[4] = { 1, -1, 0, 0 }, dz[4] = { 0, 0, 1, -1 };
  while (done < maxn && w->wqh != w->wqt) {
    const uint32_t idx = w->wq[w->wqh++ & (MC_WQ - 1)]; done++;
    const int x = (int)(idx % MC_W), z = (int)((idx / MC_W) % MC_D), y = (int)(idx / (MC_W * MC_D));
    const int b = w->b[idx];
    if (b == B_WATER) continue;                        // sumber tetap; tetangganya sudah didorong oleh mc_set saat ia berubah
    if (b != B_AIR && !mc_isw(b)) continue;
    int target = 0;
    if (mc_isw(mc_getb(w, x, y + 1, z))) target = 6;
    for (int k = 0; k < 4; k++) {
      const int L = mc_wlev(mc_getb(w, x + dx[k], y, z + dz[k]));
      if (L > 1 && L - 1 > target) {
        const int below = mc_getb(w, x + dx[k], y - 1, z + dz[k]);
        if (mc_blk_solid(below)) target = L - 1;
      }
    }
    const int cur = mc_wlev(b);
    if (target != cur) mc_set(w, x, y, z, target ? mc_wid(target) : B_AIR);
  }
  return done;
}

// ---------- pembuat dunia ----------
static int mc_cave(uint32_t seed, int x, int y, int z) {
  const float n1 = mc_vnoise3((float)x, (float)y, (float)z, 8, seed + 11);
  if (fabsf(n1 - 0.5f) < 0.085f) {
    const float n2 = mc_vnoise3((float)x, (float)y, (float)z, 8, seed + 23);
    if (fabsf(n2 - 0.5f) < 0.105f) return 1;
  }
  if (y < 20 && mc_vnoise3((float)x, (float)y, (float)z, 16, seed + 37) > 0.80f) return 1;    // ruang besar di dasar
  return 0;
}

static void mc_world_gen(mc_world_t* w, uint32_t seed) {
  static uint8_t hmap[MC_W * MC_D];
  static uint8_t bio[MC_W * MC_D];                 // 0 rumput, 1 gurun, 2 salju
  memset(mc_chs, 0, sizeof mc_chs);
  memset(w->b, 0, sizeof w->b); w->seed = seed;
  for (int z = 0; z < MC_D; z++) for (int x = 0; x < MC_W; x++) {
    const int h = mc_height(seed, x, z); hmap[z * MC_W + x] = (uint8_t)h;
    const float temp = 0.7f * mc_vnoise((float)x, (float)z, 64, seed + 50) + 0.3f * mc_vnoise((float)x, (float)z, 32, seed + 51);
    int bm = 0;
    if (h > MC_SEA + 1) { if (h >= 29 || temp < 0.34f) bm = 2; else if (temp > 0.64f) bm = 1; }
    bio[z * MC_W + x] = (uint8_t)bm;
    const int sandy = h <= MC_SEA + 1 || bm == 1;
    const int entr = (h > MC_SEA + 2) && (mc_hash((uint32_t)(x >> 3), (uint32_t)(z >> 3), seed ^ 0x77u) % 7u == 0);   // zona gua tembus ke permukaan
    const int cmax = entr ? h : h - 3;
    for (int y = 0; y <= h; y++) {
      uint8_t b;
      if (y == 0) b = B_BEDROCK;
      else if (y < h - 3) {
        b = B_STONE;
        if (y >= 3 && y <= cmax && mc_cave(seed, x, y, z)) b = B_AIR;
        else {
          const uint32_t c = mc_hash((uint32_t)(x >> 1), (uint32_t)((y >> 1) * 131 + (z >> 1) * 7), seed ^ 0xA11Eu) % 1000u;
          const uint32_t f = mc_hash((uint32_t)x, (uint32_t)(y * 977 + z), seed ^ 0xB0B0u) % 3u;
          if (f) {
            if (y < 10 && c < 4) b = B_DIAMOND;
            else if (y < 15 && c >= 4 && c < 14) b = B_GOLD;
            else if (y < 26 && c >= 14 && c < 44) b = B_IRON;
            else if (c >= 44 && c < 100) b = B_COAL;
          }
        }
      }
      else if (sandy) b = (y >= h - 1) ? B_SAND : B_SANDSTONE;
      else if (bm == 2) b = (y == h) ? B_SNOW : B_DIRT;
      else b = (y == h) ? B_GRASS : B_DIRT;
      if (y >= 3 && y <= cmax && y >= h - 3 && b != B_BEDROCK && mc_cave(seed, x, y, z) && entr) b = B_AIR;      // celah ke permukaan
      w->b[MC_IDX(x, y, z)] = b;
    }
    for (int y = h + 1; y <= MC_SEA; y++) w->b[MC_IDX(x, y, z)] = B_WATER;    // danau / laut di cekungan
  }
  for (int z = 0; z < MC_D; z++) for (int x = 0; x < MC_W; x++) {   // pohon (rumput), kaktus (gurun)
    const int h = hmap[z * MC_W + x], bm = bio[z * MC_W + x];
    if (h <= MC_SEA + 1 || h > 26) continue;
    if (w->b[MC_IDX(x, h, z)] == B_AIR) continue;
    if (bm == 0 && mc_hash(x, z, seed ^ 0x7777u) % 44u == 0) {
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
    } else if (bm == 1 && mc_hash(x, z, seed ^ 0xCAC7u) % 70u == 0) {
      const int ch = 1 + (int)(mc_hash(x, z, seed ^ 0x4321u) % 3u);
      for (int y = h + 1; y <= h + ch && y < MC_H; y++) w->b[MC_IDX(x, y, z)] = B_CACTUS;
    }
  }
  mc_rebuild_aux(w);
}

// y kaki di atas blok padat tertinggi (air tidak dihitung: air bukan pijakan)
static int mc_ground_y(const mc_world_t* w, int x, int z) {
  for (int y = MC_H - 1; y >= 0; y--) { if (mc_blk_solid(w->b[MC_IDX(x, y, z)])) return y + 1; }
  return 1;
}

// ---------- cahaya matahari (dipakai logika spawn dan palet) ----------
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
static inline int mc_skylit(const mc_world_t* w, int x, int y, int z) { return y >= (int)w->top[MC_COL(x, z)]; }
static inline float mc_wrapd(float d, float n) { const float h = n * 0.5f; if (d > h) d -= n; else if (d < -h) d += n; return d; }

// ---------- fisika ----------
static inline int mc_solid(const mc_world_t* w, int x, int y, int z) {
  if (y < 0) return 1;
  if (y >= MC_H) return 0;
  return mc_blk_solid(w->b[MC_IDX(x, y, z)]);
}
static inline int mc_is_water(const mc_world_t* w, int x, int y, int z) {
  return y >= 0 && y < MC_H && mc_isw(w->b[MC_IDX(x, y, z)]);
}
static int mc_box_hit_sz(const mc_world_t* w, float x, float y, float z, float hw, float hh) {
  const int x0 = (int)floorf(x - hw), x1 = (int)floorf(x + hw);
  const int y0 = (int)floorf(y), y1 = (int)floorf(y + hh);
  const int z0 = (int)floorf(z - hw), z1 = (int)floorf(z + hw);
  for (int iy = y0; iy <= y1; iy++) for (int iz = z0; iz <= z1; iz++) for (int ix = x0; ix <= x1; ix++)
    if (mc_solid(w, ix, iy, iz)) return 1;
  return 0;
}
static inline int mc_box_hit(const mc_world_t* w, float x, float y, float z) { return mc_box_hit_sz(w, x, y, z, MC_BODY_HW, MC_BODY_H); }

// DDA pendek untuk memilih blok: hit = sel yang kena, prev = sel kosong (atau air) sebelumnya (tempat menaruh blok), *tout = jarak.
// Air tidak bisa disorot (sinar menembusnya), jadi dasar kolam tetap bisa dihancurkan / ditimpa.
static int mc_pick(const mc_world_t* w, const mc_player_t* p, int* hit, int* prev, float* tout) {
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
      if (b && !mc_isw(b)) {
        hit[0] = c[0]; hit[1] = c[1]; hit[2] = c[2]; prev[0] = pc[0]; prev[1] = pc[1]; prev[2] = pc[2];
        if (tout) *tout = t;
        return 1;
      }
    }
  }
}

static void mc_msg(mc_game_t* g, const char* s) { strncpy(g->msg, s, sizeof g->msg - 1); g->msg[sizeof g->msg - 1] = 0; g->msg_t = 2.4f; }

static void mc_hurt_player(mc_game_t* g, float amt) {
  mc_player_t* p = &g->p;
  if (g->mode == 1 || p->dead || amt <= 0) return;
  p->hp -= amt; p->hurt = 0.45f;
  if (p->hp <= 0) { p->hp = 0; p->dead = 1; p->dead_t = 3.0f; p->vx = p->vz = 0; mc_msg(g, "KAMU MATI"); }
}
static void mc_hit_player(mc_game_t* g, float amt) { mc_hurt_player(g, amt * (g->armor >= 2 ? 0.4f : (g->armor == 1 ? 0.7f : 1.0f))); }

// ---------- mob ----------
static void mc_mob_dims(int type, float* hw, float* hh) {
  if (type == MOB_PIG) { *hw = 0.42f; *hh = 0.9f; } else if (type == MOB_COW) { *hw = 0.45f; *hh = 1.35f; }
  else if (type == MOB_CHICKEN) { *hw = 0.22f; *hh = 0.75f; } else { *hw = 0.3f; *hh = type == MOB_CREEPER ? 1.6f : 1.8f; }
}
static inline int mc_hostile(int t) { return t == MOB_ZOMBIE || t == MOB_CREEPER || t == MOB_SKELETON; }
static float mc_mob_hp(int t) { return t == MOB_PIG ? 8.0f : (t == MOB_COW ? 10.0f : (t == MOB_CHICKEN ? 4.0f : 12.0f)); }

static void mc_mob_kill(mc_mob_t* m) { m->type = MOB_NONE; }
static int mc_mob_count(const mc_game_t* g, int type) { int n = 0; for (int i = 0; i < MC_MAXMOB; i++) if (g->mob[i].type == type) n++; return n; }

// ledakan creeper: lubang radius 2,6. Bedrock, peti, dan air tidak ikut hancur.
static void mc_explode(mc_game_t* g, float x, float y, float z) {
  const int cx = (int)floorf(x), cy = (int)floorf(y + 0.5f), cz = (int)floorf(z);
  for (int dy = -3; dy <= 3; dy++) for (int dz = -3; dz <= 3; dz++) for (int dx = -3; dx <= 3; dx++) {
    if (dx * dx + dy * dy + dz * dz > 7 || cy + dy < 1 || cy + dy >= MC_H) continue;
    const int b = mc_getb(&g->w, cx + dx, cy + dy, cz + dz);
    if (b != B_AIR && b != B_BEDROCK && b != B_CHEST && !mc_isw(b)) mc_set(&g->w, cx + dx, cy + dy, cz + dz, B_AIR);
  }
  const float px = mc_wrapd(g->p.x - x, MC_W), py = g->p.y - y, pz = mc_wrapd(g->p.z - z, MC_D), d = sqrtf(px * px + py * py + pz * pz);
  if (d < 5.0f) {
    mc_hit_player(g, floorf((5.0f - d) * 3.2f) + 1.0f);
    const float il = d > 0.1f ? 1.0f / d : 0; g->p.vx += px * il * 7.0f; g->p.vz += pz * il * 7.0f; g->p.vy = 6.0f; g->p.ground = 0; g->p.peak = g->p.y;
  }
  mc_msg(g, "DUAR!");
}
// creeper hanya menyulut kalau tidak terhalang blok padat (tidak meledak dari balik tembok)
static int mc_can_see(const mc_world_t* w, float x0, float y0, float z0, float dx, float dy, float dz) {
  const int n = (int)(sqrtf(dx * dx + dy * dy + dz * dz) * 8.0f) + 1;
  for (int i = 1; i < n; i++) { const float t = (float)i / n; if (mc_solid(w, (int)floorf(x0 + dx * t), (int)floorf(y0 + dy * t), (int)floorf(z0 + dz * t))) return 0; }
  return 1;
}
static void mc_spawn_mob(mc_game_t* g, int type, float x, float y, float z);
static void mc_mob_update(mc_game_t* g, mc_mob_t* m, float dt) {
  mc_world_t* w = &g->w; mc_player_t* p = &g->p;
  float hw, hh; mc_mob_dims(m->type, &hw, &hh);
  if (m->hurt > 0) m->hurt -= dt;
  if (m->atk > 0) m->atk -= dt;
  if (m->love > 0) m->love -= dt;
  if (m->breed_cd > 0) m->breed_cd -= dt;
  const float dxp = mc_wrapd(p->x - m->x, MC_W), dzp = mc_wrapd(p->z - m->z, MC_D), dist = sqrtf(dxp * dxp + dzp * dzp);
  const int wet = mc_is_water(w, (int)floorf(m->x), (int)floorf(m->y + 0.5f), (int)floorf(m->z));
  float tvx = 0, tvz = 0;
  if (mc_hostile(m->type)) {
    if (g->mode == 1) { mc_mob_kill(m); return; }
    if (dist < 26.0f && !p->dead) {
      const float il = dist > 0.01f ? 1.0f / dist : 0;
      m->yaw = atan2f(dxp, dzp);
      if (m->type == MOB_CREEPER) {
        if (!mc_can_see(w, m->x, m->y + 1.3f, m->z, dxp, p->y + 1.2f - (m->y + 1.3f), dzp)) m->fuse = 0;
        else if (dist < 2.2f && fabsf(p->y - m->y) < 2.0f) m->fuse += dt; else if (dist > 3.5f) m->fuse = 0; else if (m->fuse > 0) m->fuse += dt;
        if (m->fuse >= 1.5f) { mc_explode(g, m->x, m->y, m->z); mc_mob_kill(m); return; }
        if (m->fuse <= 0 && dist > 0.9f) { tvx = dxp * il * 2.2f; tvz = dzp * il * 2.2f; }
      } else if (m->type == MOB_SKELETON) {   // menjaga jarak, memanah tiap 2,5 detik kalau melihat pemain
        const int see = dist < 14.0f && mc_can_see(w, m->x, m->y + 1.5f, m->z, dxp, p->y + 1.2f - (m->y + 1.5f), dzp);
        if (!see || dist > 9.0f) { tvx = dxp * il * 2.0f; tvz = dzp * il * 2.0f; } else if (dist < 5.0f) { tvx = -dxp * il * 2.0f; tvz = -dzp * il * 2.0f; }
        if (see && m->atk <= 0) { m->atk = 2.5f; mc_msg(g, "KENA PANAH"); mc_hit_player(g, 2.0f); }
      } else {
      if (dist > 0.9f) { tvx = dxp * il * 2.6f; tvz = dzp * il * 2.6f; }
      if (dist < 1.05f && fabsf(p->y - m->y) < 1.7f && m->atk <= 0) {
        mc_hit_player(g, 3.0f); m->atk = 1.0f;
        p->vx += dxp * il * 5.0f; p->vz += dzp * il * 5.0f; if (p->vy < 4.0f) p->vy = 4.0f; p->ground = 0;
      }
      }
    } else {
      m->fuse = 0;
      m->wt -= dt;
      if (m->wt <= 0) { m->wt = 1.5f + mc_rndf(g) * 3.0f; m->wyaw = mc_rndf(g) < 0.4f ? 9999.0f : mc_rndf(g) * 6.2831853f; }
      if (m->wyaw < 9000.0f) { m->yaw = m->wyaw; tvx = sinf(m->yaw) * 1.0f; tvz = cosf(m->yaw) * 1.0f; }
    }
    if (m->type == MOB_ZOMBIE || m->type == MOB_SKELETON) { float d, ss; mc_light_params(g->p.tod, &d, &ss);                      // terbakar sinar matahari
      if (d > 0.55f && mc_skylit(w, (int)floorf(m->x), (int)floorf(m->y + 1.0f), (int)floorf(m->z))) { m->hp -= 2.0f * dt; m->hurt = 0.2f; } }
  } else {                                                                  // babi: jalan-jalan acak, lari kalau dipukul
    m->wt -= dt;
    if (m->wt <= 0) { m->wt = 1.5f + mc_rndf(g) * 3.5f; m->wyaw = mc_rndf(g) < 0.4f ? 9999.0f : mc_rndf(g) * 6.2831853f; }
    if (m->wyaw < 9000.0f) { m->yaw = m->wyaw; const float sp = m->hurt > 0 ? 3.2f : 1.2f; tvx = sinf(m->yaw) * sp; tvz = cosf(m->yaw) * sp; }
    if (m->love > 0 && m->hurt <= 0) for (int i = 0; i < MC_MAXMOB; i++) {   // MC_BREED_V1: cari pasangan sejenis
      mc_mob_t* o = &g->mob[i]; if (o == m || o->type != m->type || o->love <= 0) continue;
      const float ox = mc_wrapd(o->x - m->x, MC_W), oz = mc_wrapd(o->z - m->z, MC_D), od = sqrtf(ox * ox + oz * oz);
      if (od > 8.0f || fabsf(o->y - m->y) > 2.0f) continue;
      if (od > 1.3f) { m->yaw = atan2f(ox, oz); tvx = ox / od * 1.5f; tvz = oz / od * 1.5f; }
      else {
        int room = 0; for (int k = 0; k < MC_MAXMOB; k++) if (!g->mob[k].type) room = 1;
        m->love = o->love = 0;
        if (room) { m->breed_cd = o->breed_cd = 60.0f; mc_spawn_mob(g, m->type, m->x, m->y, m->z); mc_msg(g, "ANAK TERNAK LAHIR"); }
        else mc_msg(g, "TERNAK SUDAH PENUH");
      }
      break;
    }
  }
  if (m->hp <= 0) { mc_mob_kill(m); return; }

  int n = (int)ceilf(dt / 0.02f); if (n < 1) n = 1;
  const float h = dt / n;
  for (int i = 0; i < n; i++) {
    const float ra = m->ground ? 10.0f : 4.0f, k = ra * h > 1.0f ? 1.0f : ra * h;
    m->vx += (tvx - m->vx) * k; m->vz += (tvz - m->vz) * k;
    if (wet) m->vy += (1.5f - m->vy) * (6.0f * h > 1.0f ? 1.0f : 6.0f * h);
    else { m->vy -= 28.0f * h; if (m->vy < -40.0f) m->vy = -40.0f; }
    const float nx = m->x + m->vx * h;
    if (!mc_box_hit_sz(w, nx, m->y, m->z, hw, hh)) m->x = nx;
    else if ((m->ground || wet) && fabsf(m->vx) > 0.4f && !mc_box_hit_sz(w, nx, m->y + 1.0f, m->z, hw, hh)) { m->x = nx; m->y += 1.0f; }
    else m->vx = 0;
    const float nz = m->z + m->vz * h;
    if (!mc_box_hit_sz(w, m->x, m->y, nz, hw, hh)) m->z = nz;
    else if ((m->ground || wet) && fabsf(m->vz) > 0.4f && !mc_box_hit_sz(w, m->x, m->y + 1.0f, nz, hw, hh)) { m->z = nz; m->y += 1.0f; }
    else m->vz = 0;
    const float ny = m->y + m->vy * h;
    if (!mc_box_hit_sz(w, m->x, ny, m->z, hw, hh)) { m->y = ny; m->ground = 0; }
    else {
      m->ground = m->vy < 0; m->vy = 0;
      const float fl = floorf(m->y);
      if (m->ground && m->y - fl < 0.1f && !mc_box_hit_sz(w, m->x, fl, m->z, hw, hh)) m->y = fl;
    }
  }
  if (m->x < 0) m->x += MC_W; if (m->x >= MC_W) m->x -= MC_W;
  if (m->z < 0) m->z += MC_D; if (m->z >= MC_D) m->z -= MC_D;
  if (m->y < -4.0f || m->y > MC_H + 8) { mc_mob_kill(m); return; }
  m->ph += sqrtf(m->vx * m->vx + m->vz * m->vz) * dt * 2.4f;
  const float lim = mc_hostile(m->type) ? 46.0f : 64.0f;
  if (dist > lim) mc_mob_kill(m);
}

// sinar vs kotak mob (di dunia): kembalikan indeks mob terdekat dalam maxt, atau -1
static int mc_mob_ray(const mc_game_t* g, const float o[3], const float d[3], float maxt, float* tout) {
  int best = -1; float bt = maxt;
  for (int i = 0; i < MC_MAXMOB; i++) {
    const mc_mob_t* m = &g->mob[i]; if (!m->type) continue;
    float hw, hh; mc_mob_dims(m->type, &hw, &hh);
    const float mn[3] = { m->x - hw, m->y, m->z - hw }, mx[3] = { m->x + hw, m->y + hh, m->z + hw };
    float ox[3] = { o[0], o[1], o[2] };
    ox[0] = m->x + mc_wrapd(o[0] - m->x, MC_W); ox[2] = m->z + mc_wrapd(o[2] - m->z, MC_D);
    float t0 = 0, t1 = bt; int ok = 1;
    for (int k = 0; k < 3 && ok; k++) {
      if (fabsf(d[k]) < 1e-8f) { if (ox[k] < mn[k] || ox[k] > mx[k]) ok = 0; }
      else {
        float a = (mn[k] - ox[k]) / d[k], b = (mx[k] - ox[k]) / d[k];
        if (a > b) { const float t = a; a = b; b = t; }
        if (a > t0) t0 = a; if (b < t1) t1 = b;
        if (t0 > t1) ok = 0;
      }
    }
    if (ok && t0 < bt) { bt = t0; best = i; }
  }
  if (best >= 0 && tout) *tout = bt;
  return best;
}

static void mc_spawn_mob(mc_game_t* g, int type, float x, float y, float z) {
  for (int i = 0; i < MC_MAXMOB; i++) if (!g->mob[i].type) {
    memset(&g->mob[i], 0, sizeof g->mob[i]);
    g->mob[i].type = (uint8_t)type; g->mob[i].x = x; g->mob[i].y = y; g->mob[i].z = z;
    g->mob[i].yaw = mc_rndf(g) * 6.2831853f; g->mob[i].hp = mc_mob_hp(type); g->mob[i].wyaw = 9999.0f; g->mob[i].wt = 1.0f;
    return;
  }
}
// cari tempat berdiri di kolom (x,z) dekat tinggi y0: sel udara 2 tinggi dengan lantai padat; -1 kalau tidak ada
static int mc_stand_y(const mc_world_t* w, int x, int z, int y0) {
  for (int y = y0 + 8; y >= y0 - 12 && y >= 1; y--) {
    if (y + 2 >= MC_H) continue;
    if (mc_solid(w, x, y - 1, z) && !mc_solid(w, x, y, z) && !mc_solid(w, x, y + 1, z) && !mc_is_water(w, x, y, z) && !mc_is_water(w, x, y - 1, z)) return y;
  }
  return -1;
}
static int mc_near_torch(const mc_world_t* w, int x, int y, int z, int r) {
  for (int i = 0; i < w->ntorch; i++) {
    int dx = x - w->tx[i], dz = z - w->tz[i], dy = y - w->ty[i];
    if (dx > MC_W / 2) dx -= MC_W; if (dx < -MC_W / 2) dx += MC_W; if (dz > MC_D / 2) dz -= MC_D; if (dz < -MC_D / 2) dz += MC_D;
    if (dx * dx + dy * dy + dz * dz <= r * r) return 1;
  }
  return 0;
}
static void mc_spawn_tick(mc_game_t* g) {
  const mc_player_t* p = &g->p; mc_world_t* w = &g->w;
  float d, ss; mc_light_params(p->tod, &d, &ss);
  const int zc = mc_mob_count(g, MOB_ZOMBIE), cc = mc_mob_count(g, MOB_CREEPER);
  const int pc = mc_mob_count(g, MOB_PIG) + mc_mob_count(g, MOB_COW) + mc_mob_count(g, MOB_CHICKEN);
  for (int tries = 0; tries < 6; tries++) {
    const float ang = mc_rndf(g) * 6.2831853f, r = 13.0f + mc_rndf(g) * 14.0f;
    const int x = ((int)floorf(p->x + sinf(ang) * r)) & (MC_W - 1), z = ((int)floorf(p->z + cosf(ang) * r)) & (MC_D - 1);
    const int y = mc_stand_y(w, x, z, (int)p->y);
    if (y < 0) continue;
    const int sky = mc_skylit(w, x, y, z);
    if (g->mode == 0 && cc < (d < 0.3f ? 2 : 1) && (!sky || d < 0.3f) && !mc_near_torch(w, x, y, z, 7) && mc_rndf(g) < 0.25f) {
      mc_spawn_mob(g, MOB_CREEPER, x + 0.5f, (float)y, z + 0.5f); return;
    }
    if (g->mode == 0 && zc < (d < 0.3f ? 5 : 2) && (!sky || d < 0.3f) && !mc_near_torch(w, x, y, z, 7) && mc_rndf(g) < 0.8f) {
      mc_spawn_mob(g, MOB_ZOMBIE, x + 0.5f, (float)y, z + 0.5f); return;
    }
    if (g->mode == 0 && mc_mob_count(g, MOB_SKELETON) < 2 && (!sky || d < 0.3f) && !mc_near_torch(w, x, y, z, 7) && mc_rndf(g) < 0.3f) {
      mc_spawn_mob(g, MOB_SKELETON, x + 0.5f, (float)y, z + 0.5f); return;
    }
    if (pc < 5 && sky && d > 0.55f && mc_getb(w, x, y - 1, z) == B_GRASS) { const int k = (int)(mc_rnd(g) % 3u); mc_spawn_mob(g, k == 0 ? MOB_PIG : (k == 1 ? MOB_COW : MOB_CHICKEN), x + 0.5f, (float)y, z + 0.5f); return; }
  }
}

// ---------- permainan ----------
static void mc_spawn_player(mc_game_t* g) {
  const mc_world_t* w = &g->w; mc_player_t* p = &g->p;
  int bx = MC_W / 2, bz = MC_D / 2, by = MC_SEA + 2;
  for (int r = 0; r < 64; r++) {
    int found = 0;
    for (int dz = -r; dz <= r && !found; dz++) for (int dx = -r; dx <= r; dx++) {
      if ((dx > -r && dx < r) && (dz > -r && dz < r)) continue;      // hanya cincin ke-r
      const int x = MC_W / 2 + dx, z = MC_D / 2 + dz;
      int yt = -1; for (int y = MC_H - 1; y >= 0; y--) if (mc_blk_solid(w->b[MC_IDX(x, y, z)])) { yt = y; break; }
      if (yt < MC_SEA + 1) continue;
      const uint8_t b = w->b[MC_IDX(x, yt, z)];
      if (b == B_GRASS || b == B_SAND || b == B_DIRT || b == B_STONE || b == B_SNOW) { bx = x; bz = z; by = yt + 1; found = 1; break; }
    }
    if (found) break;
  }
  const float tod = p->tod;
  memset(p, 0, sizeof *p);
  p->x = bx + 0.5f; p->z = bz + 0.5f; p->y = (float)by; p->yaw = 0; p->pitch = -0.1f; p->tod = tod > 0 ? tod : 0.2f;
  p->hp = 20.0f; p->air = 10.0f; p->peak = p->y;
  g->spx = p->x; g->spy = p->y; g->spz = p->z;
}
static void mc_game_reset_state(mc_game_t* g) {
  memset(g->mob, 0, sizeof g->mob);
  g->menu = 0; g->mtab = 0; g->mcur = 0; g->msg[0] = 0; g->msg_t = 0; g->spawn_t = 3.0f; g->rain = 0; g->weather_t = 240.0f; g->anim_t = 0; g->wacc = 0; g->newconf = 0; g->req = MC_REQ_NONE;
  g->chest_i = -1; g->chest_put = 0; g->grow_t = 0; g->eat_t = 0; g->mine_t = 0; g->mine_need = 0; g->mine_x = g->mine_y = g->mine_z = -1;
}
static void mc_game_new(mc_game_t* g, uint32_t seed, int mode) {
  g->rng = seed * 2654435761u + 12345u; if (!g->rng) g->rng = 1;
  mc_world_gen(&g->w, seed);
  memset(g->inv, 0, sizeof g->inv); memcpy(g->hot, mc_hot_default, sizeof g->hot);
  g->food = 20.0f; g->hunger_t = 0; g->starve_t = 0; g->armor = 0; g->bow = 0;
  memset(g->chest, 0, sizeof g->chest);
  g->mode = mode; if (g->slot < 1 || g->slot > MC_NWORLD) g->slot = 1;
  g->pick = 0;
  memset(&g->p, 0, sizeof g->p);
  mc_spawn_player(g);
  mc_game_reset_state(g);
}

// MC_HOUSE_V1: rumah awal 7x7 di titik lahir, pintu menghadap +Z (arah pandang awal), kebun kecil di depannya.
// Dipanggil mc.c setelah membuat dunia BARU saja (mc_game_new tidak memanggilnya).
static int mc_chest_add(mc_game_t* g, int x, int y, int z);
static void mc_starter_house(mc_game_t* g) {
  mc_world_t* w = &g->w;
  const int cx = (int)floorf(g->p.x), cz = (int)floorf(g->p.z);
  int fy = (int)floorf(g->p.y) - 1;                        // tinggi lantai = permukaan tanah
  if (fy > MC_H - 8) fy = MC_H - 8;
  for (int dz = -4; dz <= 8; dz++) for (int dx = -4; dx <= 4; dx++) {      // ratakan halaman + fondasi
    for (int y = fy + 1; y < MC_H && y <= fy + 10; y++) mc_set(w, cx + dx, y, cz + dz, B_AIR);
    mc_set(w, cx + dx, fy, cz + dz, B_GRASS);
    for (int y = fy - 1; y > 0; y--) { const int b = mc_getb(w, cx + dx, y, cz + dz); if (b != B_AIR && !mc_isw(b)) break; mc_set(w, cx + dx, y, cz + dz, B_DIRT); }
  }
  for (int dz = -3; dz <= 3; dz++) for (int dx = -3; dx <= 3; dx++) {
    const int edge = dx == -3 || dx == 3 || dz == -3 || dz == 3, corner = (dx == -3 || dx == 3) && (dz == -3 || dz == 3);
    mc_set(w, cx + dx, fy, cz + dz, B_PLANKS);
    mc_set(w, cx + dx, fy + 4, cz + dz, B_PLANKS);                        // atap
    if (edge) for (int h = 1; h <= 3; h++) {
      int b = corner ? B_LOG : B_PLANKS;
      if (h == 2 && !corner && (dx == 0 || dz == 0)) b = B_GLASS;          // jendela
      if (dz == 3 && dx == 0 && h <= 2) b = B_AIR;                         // pintu
      mc_set(w, cx + dx, fy + h, cz + dz, b);
    }
  }
  mc_set(w, cx - 2, fy + 1, cz - 2, B_BED);
  mc_set(w, cx + 2, fy + 1, cz - 2, B_CHEST);
  mc_set(w, cx + 2, fy + 1, cz, B_FURNACE);
  mc_set(w, cx - 2, fy + 1, cz + 2, B_TORCH); mc_set(w, cx + 2, fy + 1, cz + 2, B_TORCH); mc_set(w, cx, fy + 1, cz - 2, B_TORCH);
  for (int dz = 5; dz <= 7; dz++) {                                        // kebun: parit air di tengah
    mc_set(w, cx, fy, cz + dz, B_WATER);
    for (int dx = -1; dx <= 1; dx += 2) { mc_set(w, cx + dx * 2, fy, cz + dz, B_FARM); mc_set(w, cx + dx * 2, fy + 1, cz + dz, B_WHEAT1); }
  }
  const int c = mc_chest_add(g, cx + 2, fy + 1, cz - 2);
  if (c >= 0) {
    uint16_t* n = g->chest[c].n;
    n[I_BREAD] = 8; n[I_SEED] = 8; n[B_TORCH] = 16; n[B_PLANKS] = 32; n[B_COAL] = 8;
    n[I_PICK1] = 1; n[I_AXE1] = 1; n[I_SWORD1] = 1; n[I_HOE] = 1; n[I_BUCKET] = 1;
  }
  g->p.x = cx + 0.5f; g->p.z = cz + 0.5f; g->p.y = (float)(fy + 1); g->p.peak = g->p.y; g->p.yaw = 0; g->p.pitch = -0.1f;
  g->spx = g->p.x; g->spy = g->p.y; g->spz = g->p.z;
}
static int mc_drop(int b) {
  switch (b) {
    case B_GRASS: return B_DIRT; case B_STONE: return B_COBBLE; case B_GLASS: return 0; case B_BEDROCK: return 0;
    case B_FARM: return B_DIRT; case B_WHEAT0: case B_WHEAT1: case B_WHEAT2: return I_SEED; case B_WHEAT3: return I_WHEAT;
    default: return mc_isw(b) ? 0 : b;
  }
}

// ---------- MC_TOOLS_V1 / MC_HUNGER_V1: alat, kecepatan gali, drop, tungku, makan, tidur ----------
static inline int mc_tool_kind(int id) { return (id >= I_PICK0 && id <= I_SWORD3) ? (id - I_PICK0) / 4 + 1 : 0; }   // 1 beliung, 2 kapak, 3 pedang
static inline int mc_tool_tier(int id) { return (id - I_PICK0) & 3; }                                              // 0 kayu, 1 batu, 2 besi, 3 berlian
static inline int mc_is_food(int id) { return id == I_PORK || id == I_COOKED || id == I_BREAD || (id >= I_BEEF && id <= I_CCHICKEN); }
static float mc_food_val(int id) {
  switch (id) { case I_COOKED: case I_STEAK: return 8.0f; case I_CCHICKEN: return 6.0f; case I_BREAD: return 5.0f; case I_CHICKEN: return 2.0f; default: return 3.0f; }
}
static void mc_give(mc_game_t* g, int id, int n) { const int v = g->inv[id] + n; g->inv[id] = (uint16_t)(v > 999 ? 999 : v); }
static int mc_chest_find(const mc_game_t* g, int x, int y, int z) {
  for (int i = 0; i < MC_MAXCHEST; i++) if (g->chest[i].used && g->chest[i].x == (x & (MC_W - 1)) && g->chest[i].y == y && g->chest[i].z == (z & (MC_D - 1))) return i;
  return -1;
}
static int mc_chest_add(mc_game_t* g, int x, int y, int z) {
  int i = mc_chest_find(g, x, y, z); if (i >= 0) return i;
  for (i = 0; i < MC_MAXCHEST; i++) if (!g->chest[i].used) {
    memset(&g->chest[i], 0, sizeof g->chest[i]);
    g->chest[i].used = 1; g->chest[i].x = (uint8_t)(x & (MC_W - 1)); g->chest[i].y = (uint8_t)y; g->chest[i].z = (uint8_t)(z & (MC_D - 1));
    return i;
  }
  return -1;
}
static int mc_chest_full(const mc_game_t* g) { for (int i = 0; i < MC_MAXCHEST; i++) if (!g->chest[i].used) return 0; return 1; }
// sumber air pertama pada arah bidik (mc_pick menembus air, jadi ember perlu sinar sendiri)
static int mc_pick_water(const mc_world_t* w, const float o[3], const float d[3], int out[3]) {
  for (float t = 0; t <= MC_REACH; t += 0.05f) {
    const int x = (int)floorf(o[0] + d[0] * t), y = (int)floorf(o[1] + d[1] * t), z = (int)floorf(o[2] + d[2] * t);
    const int b = mc_getb(w, x, y, z);
    if (b == B_WATER) { out[0] = x; out[1] = y; out[2] = z; return 1; }
    if (mc_blk_solid(b)) break;
  }
  return 0;
}
static void mc_grow(mc_game_t* g, float dt) {
  mc_world_t* w = &g->w;
  for (int i = w->ncrop - 1; i >= 0; i--) {
    const uint32_t id = w->crop[i];
    const int x = (int)(id % MC_W), z = (int)((id / MC_W) % MC_D), y = (int)(id / (MC_W * MC_D)), b = w->b[id];
    if (b >= B_WHEAT3 || b < B_WHEAT0) continue;
    if (!mc_skylit(w, x, y, z) && !mc_near_torch(w, x, y, z, 6)) continue;
    int wet = 0;
    for (int dz = -4; dz <= 4 && !wet; dz++) for (int dx = -4; dx <= 4; dx++) if (mc_isw(mc_getb(w, x + dx, y - 1, z + dz))) { wet = 1; break; }
    if (mc_rndf(g) < dt / (wet ? 20.0f : 45.0f)) mc_set(w, x, y, z, b + 1);
  }
}
// golongan blok: 1 = batu / bijih (beliung), 2 = kayu (kapak), 0 = alat tidak membantu
static int mc_blk_class(int b) {
  switch (b) {
    case B_STONE: case B_COBBLE: case B_SANDSTONE: case B_BRICK: case B_FURNACE: case B_COAL: case B_IRON: case B_GOLD: case B_DIAMOND: return 1;
    case B_LOG: case B_PLANKS: case B_BED: case B_CHEST: case B_CACTUS: return 2;
    default: return 0;
  }
}
// tingkat beliung minimum supaya blok menjatuhkan sesuatu; -1 = tidak perlu alat
static int mc_need_tier(int b) {
  switch (b) {
    case B_STONE: case B_COBBLE: case B_SANDSTONE: case B_BRICK: case B_FURNACE: case B_COAL: return 0;
    case B_IRON: return 1;
    case B_GOLD: case B_DIAMOND: return 2;
    default: return -1;
  }
}
static float mc_hardness(int b) {      // detik dengan tangan kosong
  switch (b) {
    case B_LEAVES: return 0.15f; case B_TORCH: case B_GLASS: return 0.2f; case B_SNOW: return 0.25f;
    case B_DIRT: case B_SAND: return 0.35f; case B_GRASS: case B_CACTUS: return 0.4f;
    case B_BED: return 0.9f; case B_CHEST: return 1.2f; case B_FARM: return 0.35f; case B_WHEAT0: case B_WHEAT1: case B_WHEAT2: case B_WHEAT3: return 0.05f; case B_PLANKS: return 1.1f; case B_LOG: return 1.6f; case B_SANDSTONE: return 1.6f;
    case B_STONE: case B_COBBLE: return 2.2f; case B_BRICK: case B_FURNACE: case B_COAL: return 2.6f;
    case B_IRON: return 3.4f; case B_GOLD: return 3.6f; case B_DIAMOND: return 4.0f;
    default: return 0.3f;
  }
}
static float mc_break_time(int b, int held) {
  static const float spd[4] = { 2.0f, 3.5f, 5.0f, 7.0f };
  float sp = 1.0f; const int k = mc_tool_kind(held), c = mc_blk_class(b);
  if (k && k == c) sp = spd[mc_tool_tier(held)];
  const float t = mc_hardness(b) / sp;
  return t < 0.12f ? 0.12f : t;
}
// apa yang dijatuhkan blok b kalau dipegang alat `held` (0 = tidak ada)
static int mc_drop_for(int b, int held) {
  const int need = mc_need_tier(b);
  if (need >= 0 && !(mc_tool_kind(held) == 1 && mc_tool_tier(held) >= need)) return 0;
  return mc_drop(b);
}
static float mc_attack_dmg(int held) {
  static const float sw[4] = { 5.0f, 6.0f, 7.0f, 8.0f }, ax[4] = { 4.5f, 5.0f, 5.5f, 6.0f }, pk[4] = { 4.0f, 4.5f, 5.0f, 5.5f };
  const int k = mc_tool_kind(held);
  return k == 3 ? sw[mc_tool_tier(held)] : (k == 2 ? ax[mc_tool_tier(held)] : (k == 1 ? pk[mc_tool_tier(held)] : 3.5f));
}
static void mc_mob_died(mc_game_t* g, mc_mob_t* mo) {
  const int meat = mo->type == MOB_PIG ? I_PORK : (mo->type == MOB_COW ? I_BEEF : (mo->type == MOB_CHICKEN ? I_CHICKEN : 0));
  if (meat && g->mode == 0) {
    const int n = mo->type == MOB_CHICKEN ? 1 : 1 + (int)(mc_rnd(g) & 1u); char t[40];
    mc_give(g, meat, n);
    snprintf(t, sizeof t, "%s X%d", mc_name[meat], n); mc_msg(g, t);
  }
  mc_mob_kill(mo);
}
static int mc_near_furnace(const mc_game_t* g) {       // tungku dalam 3 blok (datar) / 2 blok (tinggi) dari badan pemain
  const int px = (int)floorf(g->p.x), py = (int)floorf(g->p.y + 0.9f), pz = (int)floorf(g->p.z);
  for (int dy = -2; dy <= 2; dy++) for (int dz = -3; dz <= 3; dz++) for (int dx = -3; dx <= 3; dx++)
    if (mc_getb(&g->w, px + dx, py + dy, pz + dz) == B_FURNACE) return 1;
  return 0;
}
static void mc_eat(mc_game_t* g, int item) {
  if (g->eat_t > 0) return;
  if (g->mode == 1) { mc_msg(g, "KREATIF: TIDAK PERLU MAKAN"); g->eat_t = 1.5f; return; }
  if (g->food >= 20.0f) { mc_msg(g, "SUDAH KENYANG"); g->eat_t = 1.0f; return; }
  if (g->inv[item] == 0) { mc_msg(g, "HABIS"); g->eat_t = 0.6f; return; }
  g->inv[item]--; g->food += mc_food_val(item); if (g->food > 20.0f) g->food = 20.0f;
  g->eat_t = 0.7f; mc_msg(g, item == I_PORK || item == I_BEEF || item == I_CHICKEN ? "HMM... MENTAH" : "ENAK!");
}
static void mc_sleep(mc_game_t* g, const int* bed) {
  float d, ss; mc_light_params(g->p.tod, &d, &ss);
  if (d > 0.3f) { mc_msg(g, "HANYA BISA TIDUR MALAM HARI"); return; }
  g->p.tod = 0.02f;
  g->spx = bed[0] + 0.5f; g->spy = (float)(bed[1] + 1); g->spz = bed[2] + 0.5f;
  for (int i = 0; i < MC_MAXMOB; i++) if (mc_hostile(g->mob[i].type)) mc_mob_kill(&g->mob[i]);
  mc_msg(g, "SELAMAT PAGI! TITIK LAHIR DISIMPAN");
}
static void mc_respawn(mc_game_t* g) {
  mc_player_t* p = &g->p;
  p->x = g->spx; p->y = g->spy; p->z = g->spz; p->vx = p->vy = p->vz = 0; p->hp = 20.0f; p->dead = 0; p->hurt = 0; p->air = 10.0f; p->peak = p->y; p->camoff = 0;
  g->food = 20.0f; g->hunger_t = 0; g->starve_t = 0;
  for (int k = 0; k < 6 && mc_box_hit(&g->w, p->x, p->y, p->z); k++) p->y += 1.0f;     // titik lahir (kasur) tertimbun: naik ke atasnya
  p->peak = p->y;
  memset(g->mob, 0, sizeof g->mob); g->spawn_t = 8.0f;
  mc_msg(g, "LAHIR KEMBALI");
}

static void mc_update(mc_game_t* g, const mc_input_t* in, float dt) {
  mc_world_t* w = &g->w; mc_player_t* p = &g->p;
  if (dt > 0.1f) dt = 0.1f;
  if (dt < 0) dt = 0;
  if (g->msg_t > 0) g->msg_t -= dt;
  if (g->newconf > 0) g->newconf -= dt;
  if (p->hurt > 0) p->hurt -= dt;
  if (p->dead) { p->dead_t -= dt; if (p->dead_t <= 0) mc_respawn(g); return; }
  if (g->menu) return;                                              // menu terbuka: dunia berhenti
  p->tod += dt / MC_DAYLEN; if (p->tod >= 1.0f) p->tod -= 1.0f;

  // geser-lihat diperhalus: sisa putaran diterapkan sebagian tiap frame (lag ~35 ms), bukan sekali loncat
  { const float k = 1.0f - expf(-dt * 28.0f);
    p->lyaw += in->look_dx; p->lpitch += in->look_dy;
    const float ay = p->lyaw * k, ap = p->lpitch * k;
    p->lyaw -= ay; p->lpitch -= ap; p->yaw += ay; p->pitch += ap; }
  p->yaw += in->turn * dt * 2.2f;
  p->pitch += in->pitch * dt * 1.6f;
  p->pitch = mc_clampf(p->pitch, -1.45f, 1.45f);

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
      p->vy += (tv - p->vy) * kv; p->peak = p->y;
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
    if (!mc_box_hit(w, p->x, ny, p->z)) { p->y = ny; p->ground = 0; if (p->y > p->peak) p->peak = p->y; }
    else {
      const int landing = p->vy < 0;
      p->ground = landing; p->vy = 0;
      const float fl = floorf(p->y);
      if (p->ground && p->y - fl < 0.1f && !mc_box_hit(w, p->x, fl, p->z)) p->y = fl;   // rapatkan ke permukaan
      if (landing) { const float dmg = p->peak - p->y - 3.0f; if (dmg >= 1.0f) mc_hurt_player(g, floorf(dmg)); p->peak = p->y; }
    }
    p->camoff -= p->camoff * (14.0f * h > 1.0f ? 1.0f : 14.0f * h);
  }
  if (p->x < 0) p->x += MC_W; if (p->x >= MC_W) p->x -= MC_W;
  if (p->z < 0) p->z += MC_D; if (p->z >= MC_D) p->z -= MC_D;
  if (p->y < -4.0f) { p->y = (float)mc_ground_y(w, (int)p->x, (int)p->z); p->vy = 0; p->peak = p->y; }  // jatuh keluar dunia (tidak seharusnya)

  // napas + pemulihan nyawa
  if (mc_is_water(w, (int)floorf(p->x), (int)floorf(p->y + MC_EYE), (int)floorf(p->z))) {
    p->air -= dt;
    if (p->air <= 0) { p->air = 0; p->dmg_t -= dt; if (p->dmg_t <= 0) { p->dmg_t = 1.0f; mc_hurt_player(g, 2.0f); } }
  } else { p->air += dt * 5.0f; if (p->air > 10.0f) p->air = 10.0f; p->dmg_t = 0; }
  if (g->mode == 1) { p->hp = 20.0f; g->food = 20.0f; g->hunger_t = 0; g->starve_t = 0; }
  else if (!p->dead) {                                              // MC_HUNGER_V1
    g->hunger_t += dt * ((in->sprint && (in->fwd != 0 || in->side != 0)) ? 1.8f : 1.0f);
    if (g->hunger_t >= 30.0f) { g->hunger_t -= 30.0f; if (g->food > 0.0f) g->food -= 1.0f; }
    if (g->food >= 7.0f && p->hp < 20.0f) {
      p->regen += dt;
      if (p->regen >= (g->food >= 18.0f ? 1.8f : 3.5f)) { p->regen = 0; p->hp += 1.0f; if (p->hp > 20.0f) p->hp = 20.0f; g->hunger_t += 4.0f; }
    } else p->regen = 0;
    if (g->food <= 0.0f) { g->starve_t += dt; if (g->starve_t >= 4.0f) { g->starve_t = 0; if (p->hp > 1.0f) mc_hurt_player(g, 1.0f); } }
    else g->starve_t = 0;
  }

  // tangan: serang mob / gali blok / taruh blok / makan / tidur (MC_TOOLS_V1, MC_HUNGER_V1)
  if (p->cool > 0) p->cool -= dt;
  if (g->eat_t > 0) g->eat_t -= dt;
  if (p->dead) return;
  const int held = g->hot[p->sel % MC_HOT];
  if (!in->brk) { g->mine_t = 0; g->mine_need = 0; g->mine_x = -1; }
  if (in->brk || in->place) {
    const float sp = sinf(p->pitch), cp = cosf(p->pitch);
    const float dd[3] = { sy * cp, sp, cy * cp }, oo[3] = { p->x, p->y + MC_EYE, p->z };
    int hh[3] = { 0, 0, 0 }, pr[3] = { 0, 0, 0 }; float tb = 1e9f;
    const int has = mc_pick(w, p, hh, pr, &tb);
    if (in->brk) {
      float tm = 0; const int mi = mc_mob_ray(g, oo, dd, 3.8f, &tm);
      if (mi >= 0 && (!has || tm < tb)) {
        g->mine_t = 0; g->mine_need = 0; g->mine_x = -1;
        if (p->cool <= 0) {
          mc_mob_t* mo = &g->mob[mi];
          mo->hp -= mc_attack_dmg(held); mo->hurt = 0.4f; mo->vx += dd[0] * 6.0f; mo->vz += dd[2] * 6.0f; mo->vy = 4.5f; mo->ground = 0; mo->wt = 3.0f; mo->wyaw = atan2f(dd[0], dd[2]);
          if (mo->hp <= 0) mc_mob_died(g, mo);
          p->cool = 0.42f;
        }
      } else if (has && p->cool <= 0) {
        const int bb = w->b[MC_IDX(hh[0], hh[1], hh[2])];
        if (bb != B_BEDROCK) {
          if (g->mine_x != hh[0] || g->mine_y != hh[1] || g->mine_z != hh[2]) { g->mine_x = hh[0]; g->mine_y = hh[1]; g->mine_z = hh[2]; g->mine_t = 0; }
          g->mine_need = g->mode == 1 ? 0.0f : mc_break_time(bb, held);
          g->mine_t += dt;
          if (g->mine_t >= g->mine_need) {
            if (bb == B_CHEST) {                                     // isi peti kembali ke tas
              const int ci = mc_chest_find(g, hh[0], hh[1], hh[2]);
              if (ci >= 0) { for (int k = 1; k < MC_NID; k++) if (g->chest[ci].n[k]) mc_give(g, k, g->chest[ci].n[k]); g->chest[ci].used = 0; }
            }
            if (g->mode == 0) {
              const int above = mc_getb(w, hh[0], hh[1] + 1, hh[2]);
              if (bb == B_FARM && mc_isw_wheat(above)) mc_give(g, I_SEED, 1);
              if (bb == B_WHEAT3) mc_give(g, I_SEED, 1 + (int)(mc_rnd(g) & 1u));
              if (bb == B_GRASS && mc_rnd(g) % 8u == 0) mc_give(g, I_SEED, 1);
            }
            mc_set(w, hh[0], hh[1], hh[2], B_AIR); p->cool = g->mode == 1 ? 0.22f : 0.1f;
            g->mine_t = 0; g->mine_need = 0; g->mine_x = -1;
            if (g->mode == 0) {
              const int dr = mc_drop_for(bb, held), nt = mc_need_tier(bb);
              if (dr) { if (g->inv[dr] < 999) g->inv[dr]++; }
              else if (mc_drop(bb) && nt >= 0) mc_msg(g, nt == 0 ? "PERLU BELIUNG" : (nt == 1 ? "PERLU BELIUNG BATU" : "PERLU BELIUNG BESI"));
            }
          }
        }
      }
    } else if (p->cool <= 0) {
      const int tgt = has ? w->b[MC_IDX(hh[0], hh[1], hh[2])] : B_AIR;
      float ft = 0; const int fi = mc_mob_ray(g, oo, dd, 3.8f, &ft);        // MC_BREED_V1
      mc_mob_t* fm = fi >= 0 && (!has || ft < tb) ? &g->mob[fi] : 0;
      const int sword = held >= I_SWORD0 && held <= I_SWORD3;
      float at = 0; const int ai = g->bow && sword ? mc_mob_ray(g, oo, dd, 24.0f, &at) : -1;
      if (ai >= 0 && mc_hostile(g->mob[ai].type) && (!has || at < tb)) {           // busur
        mc_mob_t* mo = &g->mob[ai]; mo->hp -= 5.0f; mo->hurt = 0.4f; mc_msg(g, "PANAH KENA");
        if (mo->hp <= 0) mc_mob_died(g, mo);
        p->cool = 1.0f;
      }
      else if (!has && !fm && held == I_INGOT && g->armor < 1 && g->inv[I_INGOT] >= 8) { g->inv[I_INGOT] -= 8; g->armor = 1; mc_msg(g, "ARMOR BESI DIPAKAI"); p->cool = 0.6f; }
      else if (!has && !fm && held == B_DIAMOND && g->armor < 2 && g->inv[B_DIAMOND] >= 8) { g->inv[B_DIAMOND] -= 8; g->armor = 2; mc_msg(g, "ARMOR BERLIAN DIPAKAI"); p->cool = 0.6f; }
      else if (!has && !fm && held == B_PLANKS && !g->bow && g->inv[B_PLANKS] >= 8) { g->inv[B_PLANKS] -= 8; g->bow = 1; mc_msg(g, "BUSUR DIBUAT"); p->cool = 0.6f; }
      else if (fm && ((held == I_WHEAT && (fm->type == MOB_COW || fm->type == MOB_PIG)) || (held == I_SEED && fm->type == MOB_CHICKEN))) {
        if (g->mode == 0 && g->inv[held] == 0) mc_msg(g, "HABIS");
        else if (fm->breed_cd <= 0 && fm->love <= 0) { fm->love = 20.0f; if (g->mode == 0) g->inv[held]--; mc_msg(g, "DIBERI MAKAN"); }
        p->cool = 0.5f;
      }
      else if (tgt == B_BED) { mc_sleep(g, hh); p->cool = 0.6f; }
      else if (tgt == B_CHEST && (g->chest_i = mc_chest_add(g, hh[0], hh[1], hh[2])) >= 0) {
        g->menu = 1; g->mtab = 3; g->mcur = 0; g->chest_put = 0; g->newconf = 0; p->cool = 0.6f;
      }
      else if (held >= B_COUNT) {
        const int have = g->mode == 1 || g->inv[held] > 0;
        if (mc_is_food(held)) mc_eat(g, held);
        else if (!have) { mc_msg(g, "HABIS"); p->cool = 0.35f; }
        else if (held == I_HOE) {
          if (has && (tgt == B_GRASS || tgt == B_DIRT) && mc_getb(w, hh[0], hh[1] + 1, hh[2]) == B_AIR) {
            mc_set(w, hh[0], hh[1], hh[2], B_FARM); p->cool = 0.3f;
            if (g->mode == 0 && tgt == B_GRASS && (mc_rnd(g) & 1u)) { mc_give(g, I_SEED, 1); mc_msg(g, "DAPAT BENIH"); }
          }
        } else if (held == I_SEED) {
          if (has && tgt == B_FARM && mc_getb(w, hh[0], hh[1] + 1, hh[2]) == B_AIR) {
            if (w->ncrop >= MC_MAXCROP) mc_msg(g, "LADANG PENUH");
            else { mc_set(w, hh[0], hh[1] + 1, hh[2], B_WHEAT0); if (g->mode == 0) g->inv[I_SEED]--; }
            p->cool = 0.25f;
          }
        } else if (held == I_BUCKET) {
          int wp[3];
          if (mc_pick_water(w, oo, dd, wp)) {
            mc_set(w, wp[0], wp[1], wp[2], B_AIR);
            if (g->mode == 0) { g->inv[I_BUCKET]--; mc_give(g, I_WBUCKET, 1); }
            g->hot[p->sel % MC_HOT] = I_WBUCKET; p->cool = 0.4f;
          }
        } else if (held == I_WBUCKET) {
          if (has && pr[1] >= 0 && pr[1] < MC_H) {
            const int cur = w->b[MC_IDX(pr[0], pr[1], pr[2])];
            if (cur == B_AIR || mc_isw(cur)) {
              mc_set(w, pr[0], pr[1], pr[2], B_WATER);
              if (g->mode == 0) { g->inv[I_WBUCKET]--; mc_give(g, I_BUCKET, 1); }
              g->hot[p->sel % MC_HOT] = I_BUCKET; p->cool = 0.4f;
            }
          }
        }
      }
      else if (has && pr[1] >= 0 && pr[1] < MC_H) {
        const int item = held, cur = w->b[MC_IDX(pr[0], pr[1], pr[2])];
        if (g->mode == 0 && g->inv[item] == 0) { mc_msg(g, "HABIS"); p->cool = 0.35f; }
        else if (item == B_CHEST && mc_chest_find(g, pr[0], pr[1], pr[2]) < 0 && mc_chest_full(g)) { mc_msg(g, "PETI SUDAH MAKSIMAL"); p->cool = 0.35f; }
        else if (cur == B_AIR || mc_isw(cur)) {
          mc_set(w, pr[0], pr[1], pr[2], item);
          if (mc_blk_solid(item) && mc_box_hit(w, p->x, p->y, p->z)) {
            // blok jatuh tepat di bawah / di dalam kaki: pemain naik ke atasnya (menara). Ini jalan keluar dari lubang.
            const float ny = (float)pr[1] + 1.0f;
            if (pr[1] == (int)floorf(p->y) && ny - p->y <= 1.001f && !mc_box_hit(w, p->x, ny, p->z)) {
              p->camoff -= ny - p->y; p->y = ny; p->vy = 0; p->ground = 1; p->peak = p->y; p->cool = 0.22f;
              if (g->mode == 0) g->inv[item]--;
            } else mc_set(w, pr[0], pr[1], pr[2], cur);                  // di badan / kepala sendiri: batal
          } else { p->cool = 0.22f; if (g->mode == 0) g->inv[item]--; if (item == B_CHEST) mc_chest_add(g, pr[0], pr[1], pr[2]); }
        }
      }
    }
  }

  // dunia: air mengalir, mob, spawn
  g->wacc += dt; int guard = 0;
  while (g->wacc >= 0.12f && guard++ < 3) { mc_water_step(w, 192); g->wacc -= 0.12f; }
  if (g->wacc > 0.5f) g->wacc = 0;
  g->anim_t += dt; if (g->anim_t > 1000.0f) g->anim_t -= 1000.0f;
  g->weather_t -= dt; if (g->weather_t <= 0) { g->rain = !g->rain; g->weather_t = g->rain ? 60.0f + mc_rndf(g) * 60.0f : 240.0f + mc_rndf(g) * 360.0f; mc_msg(g, g->rain ? "HUJAN TURUN" : "HUJAN REDA"); }
  g->grow_t += dt; if (g->grow_t >= 1.0f) { mc_grow(g, g->rain ? g->grow_t * 2.0f : g->grow_t); g->grow_t = 0; }
  for (int i = 0; i < MC_MAXMOB; i++) if (g->mob[i].type) mc_mob_update(g, &g->mob[i], dt);
  g->spawn_t -= dt; if (g->spawn_t <= 0) { g->spawn_t = 2.5f; mc_spawn_tick(g); }
}

// ---------- menu: inventaris / crafting / pengaturan ----------
#define MC_NREC 28
typedef struct { uint8_t out, on, a, an, b, bn, st; } mc_recipe_t;      // st = 1: butuh tungku dalam 3 blok
static const mc_recipe_t mc_rec[MC_NREC] = {
  { B_PLANKS, 4, B_LOG, 1, 0, 0, 0 },
  { B_TORCH, 4, B_COAL, 1, B_PLANKS, 1, 0 },
  { B_GLASS, 2, B_SAND, 2, B_COAL, 1, 0 },
  { B_BRICK, 2, B_COBBLE, 2, B_DIRT, 2, 0 },
  { B_STONE, 2, B_COBBLE, 2, B_COAL, 1, 0 },
  { B_SANDSTONE, 2, B_SAND, 4, 0, 0, 0 },
  { B_FURNACE, 1, B_COBBLE, 8, 0, 0, 0 },
  { B_BED, 1, B_LEAVES, 6, B_PLANKS, 3, 0 },
  { I_INGOT, 1, B_IRON, 1, B_COAL, 1, 1 },
  { I_COOKED, 2, I_PORK, 2, B_COAL, 1, 1 },
  { I_PICK0, 1, B_PLANKS, 5, 0, 0, 0 }, { I_PICK1, 1, B_COBBLE, 3, B_PLANKS, 2, 0 }, { I_PICK2, 1, I_INGOT, 3, B_PLANKS, 2, 0 }, { I_PICK3, 1, B_DIAMOND, 3, B_PLANKS, 2, 0 },
  { I_AXE0, 1, B_PLANKS, 5, 0, 0, 0 }, { I_AXE1, 1, B_COBBLE, 3, B_PLANKS, 2, 0 }, { I_AXE2, 1, I_INGOT, 3, B_PLANKS, 2, 0 }, { I_AXE3, 1, B_DIAMOND, 3, B_PLANKS, 2, 0 },
  { B_CHEST, 1, B_PLANKS, 8, 0, 0, 0 }, { I_HOE, 1, B_PLANKS, 2, B_COBBLE, 2, 0 }, { I_BUCKET, 1, I_INGOT, 3, 0, 0, 0 },
  { I_BREAD, 1, I_WHEAT, 3, 0, 0, 0 }, { I_STEAK, 2, I_BEEF, 2, B_COAL, 1, 1 }, { I_CCHICKEN, 2, I_CHICKEN, 2, B_COAL, 1, 1 },
  { I_SWORD0, 1, B_PLANKS, 3, 0, 0, 0 }, { I_SWORD1, 1, B_COBBLE, 2, B_PLANKS, 1, 0 }, { I_SWORD2, 1, I_INGOT, 2, B_PLANKS, 1, 0 }, { I_SWORD3, 1, B_DIAMOND, 2, B_PLANKS, 1, 0 },
};
#define MC_NSET 6          // baris pengaturan: mode, pilih dunia, buka dunia, dunia baru, simpan
enum { MC_EV_UP, MC_EV_DOWN, MC_EV_LEFT, MC_EV_RIGHT, MC_EV_OK, MC_EV_TAB, MC_EV_CLOSE, MC_EV_TOGGLE, MC_EV_TABPREV };   // MC_CRAFT_UX_V1: +TABPREV

static int mc_have_mats(const mc_game_t* g, int i) {
  const mc_recipe_t* r = &mc_rec[i];
  return g->inv[r->a] >= r->an && (!r->bn || g->inv[r->b] >= r->bn);
}
static int mc_can_craft(const mc_game_t* g, int i) { return mc_have_mats(g, i) && (!mc_rec[i].st || mc_near_furnace(g)); }
static void mc_msg_item(mc_game_t* g, int b, int n) {
  char t[40]; snprintf(t, sizeof t, "%s X%d", mc_name[b], n); mc_msg(g, t);
}
// MC_CRAFT_UX_V1: tab Crafting dibuka -> kursor ke resep pertama yang bisa dibuat sekarang (Survival); kalau tak ada tetap di 0
static void mc_menu_first_craft(mc_game_t* g) {
  if (g->mtab == 1 && g->mode == 0) for (int i = 0; i < MC_NREC; i++) if (mc_can_craft(g, i)) { g->mcur = i; return; }
}
static void mc_menu_event(mc_game_t* g, int ev) {
  if (ev == MC_EV_TOGGLE) { if (g->mtab == 3) g->mtab = 0; g->menu = !g->menu; g->mcur = 0; g->newconf = 0; if (g->menu) mc_menu_first_craft(g); return; }
  if (!g->menu) return;
  const int grid = g->mtab == 0 || g->mtab == 3, rows = grid ? MC_NITEM : (g->mtab == 1 ? MC_NREC : MC_NSET);
  switch (ev) {
    case MC_EV_CLOSE: g->menu = 0; if (g->mtab == 3) g->mtab = 0; return;
    case MC_EV_TAB: case MC_EV_TABPREV:   // MC_CRAFT_UX_V1
      if (g->mtab == 3) { g->chest_put ^= 1; return; }
      g->mtab = (g->mtab + (ev == MC_EV_TAB ? 1 : 2)) % 3; g->mcur = 0; g->newconf = 0; mc_menu_first_craft(g); return;
    case MC_EV_LEFT:  if (grid) g->mcur = (g->mcur + rows - 1) % rows; return;
    case MC_EV_RIGHT: if (grid) g->mcur = (g->mcur + 1) % rows; return;
    case MC_EV_UP:    if (grid) { if (g->mcur >= MC_INVCOL) g->mcur -= MC_INVCOL; else g->mcur = rows - 1; } else if (g->mcur > 0) g->mcur--; return;
    case MC_EV_DOWN:  if (grid) { g->mcur = g->mcur + MC_INVCOL < rows ? g->mcur + MC_INVCOL : 0; } else if (g->mcur < rows - 1) g->mcur++; return;
    case MC_EV_OK:
      if (g->mtab == 3) {                                  // pindahkan satu tumpukan penuh (maks 999 di tujuan)
        if (g->chest_i < 0 || g->chest_i >= MC_MAXCHEST) return;
        const int it = mc_items[g->mcur];
        uint16_t* from = g->chest_put ? &g->inv[it] : &g->chest[g->chest_i].n[it];
        uint16_t* to = g->chest_put ? &g->chest[g->chest_i].n[it] : &g->inv[it];
        const int mv = *from < 999 - *to ? *from : 999 - *to;
        if (mv > 0) { *from = (uint16_t)(*from - mv); *to = (uint16_t)(*to + mv); mc_msg_item(g, it, mv); }
      } else if (g->mtab == 0) {
        g->hot[g->p.sel % MC_HOT] = mc_items[g->mcur];
        mc_msg(g, mc_name[mc_items[g->mcur]]);
      } else if (g->mtab == 1) {
        if (g->mode == 1) { mc_msg(g, "KREATIF: SEMUA SUDAH ADA"); return; }
        if (!mc_have_mats(g, g->mcur)) { mc_msg(g, "BAHAN KURANG"); return; }
        if (!mc_can_craft(g, g->mcur)) { mc_msg(g, "BUTUH TUNGKU DI DEKAT"); return; }
        const mc_recipe_t* r = &mc_rec[g->mcur];
        g->inv[r->a] -= r->an; if (r->bn) g->inv[r->b] -= r->bn;
        int v = g->inv[r->out] + r->on; g->inv[r->out] = (uint16_t)(v > 999 ? 999 : v);
        mc_msg_item(g, r->out, r->on);
      } else {
        const int c = g->mcur;
        if (c == 0) {
          g->mode ^= 1;
          if (g->mode == 1) for (int i = 0; i < MC_MAXMOB; i++) if (mc_hostile(g->mob[i].type)) mc_mob_kill(&g->mob[i]);
          g->p.hp = 20.0f; mc_msg(g, g->mode ? "MODE KREATIF" : "MODE SURVIVAL");
        } else if (c == 1) {
          g->pick = (g->pick ? g->pick : g->slot) % MC_NWORLD + 1;
        } else if (c == 2) {
          const int w = g->pick ? g->pick : g->slot;
          if (w == g->slot) mc_msg(g, "SUDAH DI DUNIA INI"); else { g->req = MC_REQ_SLOT; g->req_arg = w; }
        } else if (c == 3) {
          if (g->newconf > 0) { g->req = MC_REQ_NEW; g->newconf = 0; } else { g->newconf = 4.0f; mc_msg(g, "TEKAN LAGI = DUNIA BARU"); }
        } else if (c == 4) g->req = MC_REQ_SAVE;
        else if (c == 5) { mc_tri_on ^= 1; mc_msg(g, mc_tri_on ? "PERENDER SEGITIGA" : "PERENDER LAMA"); }
      }
      return;
  }
}

// MC_TOUCHMENU_V1: ketukan langsung di menu. (fx, fy) = koordinat frame 320x200. Tata letak HARUS sama dengan mc_draw_menu:
// panel 8..312 x 8..166, tab di y 10..25 (batas x 91 / 160 / 240; kanan = label mode, diabaikan), inventaris 9 kolom (sel 30x23, jarak 32x24),
// resep 6 baris (jarak 21, mulai y 26), pengaturan MC_NSET baris (jarak 18, mulai y 27). Ketuk di luar panel = tutup. Mengembalikan 1 kalau menu terbuka.
static int mc_menu_tap(mc_game_t* g, int fx, int fy) {
  if (!g->menu) return 0;
  if (fx < 8 || fx >= 312 || fy < 8 || fy >= 166) { mc_menu_event(g, MC_EV_CLOSE); return 1; }
  if (fy < 26) {
    if (g->mtab == 3) { if (fx < 240) g->chest_put = fx >= 91; return 1; }
    const int t = fx < 91 ? 0 : (fx < 160 ? 1 : (fx < 240 ? 2 : -1));
    if (t >= 0) while (g->mtab != t) mc_menu_event(g, MC_EV_TAB);
    return 1;
  }
  int i = -1;
  if (g->mtab == 0 || g->mtab == 3) {
    const int col = (fx - 12) / 25, row = (fy - 27) / 24;
    if (fx >= 12 && fy >= 27 && (fx - 12) % 25 < 23 && (fy - 27) % 24 < 23 && col < MC_INVCOL && row * MC_INVCOL + col < MC_NITEM) i = row * MC_INVCOL + col;
  } else if (g->mtab == 1) {
    const int top = g->mcur >= 6 ? g->mcur - 5 : 0, n = (fy - 26) / 21;
    if (n < 6 && top + n < MC_NREC) i = top + n;
  } else {
    const int n = (fy - 27) / 18;
    if ((fy - 27) % 18 < 14 && n < MC_NSET) i = n;
  }
  if (i >= 0) { g->mcur = i; mc_menu_event(g, MC_EV_OK); }
  return 1;
}

// ---------- grafis: palet + tekstur 16x16 ----------
// Palet 256 entri. Tiap bahan (27) punya 8 tingkat cahaya:
//   0..2 siang dekat (atas, sisi-X, sisi-Z) | 3 jauh (kabut) | 4..5 gua gelap (atas, sisi) | 6..7 terang obor (atas, sisi)
// lalu langit 9 (216..224), awan 225, UI 226..237, mob 238..252 (5 bahan x 3 sisi). Palet berubah mengikuti waktu lewat mc_gfx_light().
#define MC_NMAT 27
#define MC_NS 8
#define MC_SKY0 216
#define MC_NSKY 9
#define MC_CLOUD 225
#define MC_UI_WHITE 226
#define MC_UI_BLACK 227
#define MC_UI_GRAY 228
#define MC_UI_SLOT 229
#define MC_UI_YELLOW 230
#define MC_UI_RED 231
#define MC_UI_DKRED 232
#define MC_UI_ORANGE 233
#define MC_UI_BLUE 234
#define MC_UI_LGRAY 235
#define MC_UI_PANEL 236
#define MC_UI_SEL 237
#define MC_MOB0 238
#define MC_UI_GREEN 253
#define MC_TEX_FLAME 0xF0
#define MC_TEX_FLAME2 0xF1
#define MC_TEX_CLEAR 0xFF

typedef struct {
  uint8_t tex[MC_NID][3][256]; uint16_t pal565[256]; uint8_t pal_rgb[256][3];
  int pal_key;       // kunci terkuantisasi palet saat ini (supaya palet baru dikirim ulang hanya kalau benar-benar berubah)
  int stars;         // 0..3 kepadatan bintang
} mc_gfx_t;

static uint8_t mc_texel(int b, int f, int x, int y) {      // f: 0 atas, 1 sisi, 2 bawah. Hasil: bahan 0..26, MC_TEX_*
  const int n = (int)(mc_hash(x + b * 31, y + f * 57 + b * 13, 0xC0FFEEu) >> 24);
  switch (b) {
    case B_GRASS: {
      if (f == 0) return n < 140 ? 0 : 1;
      const int dirt = n < 128 ? 2 : 3;
      if (f == 2) return dirt;
      const int e = 2 + (int)((mc_hash(x, 99, 5) >> 10) % 4u);
      return y < e ? (n < 140 ? 0 : 1) : dirt;
    }
    case B_DIRT: return n < 14 ? 5 : (n < 135 ? 2 : 3);
    case B_STONE: {       // bercak 3x2, bukan bintik acak
      const uint32_t c = mc_hash((x + (y / 2) * 2) / 3, y / 2, 41) % 10u;
      return n < 20 ? 5 : (c < 6 ? 4 : (c < 9 ? 5 : 4)); }
    case B_SAND: return n < 128 ? 6 : 7;
    case B_LOG: {
      if (f != 1) {
        const int ax = x * 2 - 15, ay = y * 2 - 15, d = ((ax < 0 ? -ax : ax) > (ay < 0 ? -ay : ay) ? (ax < 0 ? -ax : ax) : (ay < 0 ? -ay : ay)) / 2;
        if (d >= 7) return (mc_hash(x, y, 3) & 1) ? 8 : 9;
        return ((d / 2) & 1) ? 10 : 11;
      }
      return (mc_hash(x, 5, 9) >> 9) & 1 ? 8 : 9;
    }
    case B_LEAVES: { const uint32_t c = mc_hash(x / 2, y / 2, 57) % 6u; return n > 236 ? 0 : (n < 40 ? 13 : (c < 3 ? 12 : 13)); }
    case B_PLANKS:
      if (y % 4 == 3) return 11;
      if ((x + (y / 4) * 5) % 8 == 0) return 11;
      return n < 30 ? 11 : 10;
    case B_BEDROCK: return n < 128 ? 14 : 15;
    case B_BRICK: {
      if (y % 4 == 3) return 18;
      if (((x + (((y / 4) & 1) ? 4 : 0)) & 7) == 0) return 18;
      return n < 128 ? 16 : 17;
    }
    case B_COBBLE: {      // batu bulat: bongkahan tak beraturan dengan celah gelap
      const int cx = x + (y / 4) * 3;
      if (cx % 4 == 3 || y % 4 == 3) return 14;
      const uint32_t c = mc_hash(cx / 4, y / 4, 63) % 4u;
      return c == 0 ? 4 : (c == 1 ? 5 : (c == 2 ? 4 : 5));
    }
    case B_SANDSTONE:
      if (f != 1) return n < 70 ? 7 : 6;
      if (y % 8 == 7) return 11;                               // pita gelap tiap lapisan
      return n < 50 ? 7 : 6;
    case B_SNOW: return n < 60 ? 22 : 21;
    case B_GLASS: {
      if (x == 0 || y == 0 || x == 15 || y == 15) return 23;
      if ((x + y) % 9 == 0 && x > 2 && x < 8 && y > 2 && y < 8) return 23;      // kilap
      return MC_TEX_CLEAR;
    }
    case B_TORCH: {
      if (x >= 7 && x <= 8) {
        if (y >= 7) return (mc_hash(x, y, 4) & 1) ? 8 : 9;                      // batang
        if (y == 4 || y == 5 || y == 6) return y == 4 ? MC_TEX_FLAME2 : MC_TEX_FLAME;
        if (y == 3) return MC_TEX_FLAME2;
      }
      return MC_TEX_CLEAR;
    }
    case B_CACTUS: {
      if (f != 1) return (x < 2 || x > 13 || y < 2 || y > 13) ? 12 : 13;
      if (((x + 2) & 3) == 0 && ((y + 1) & 3) == 0) return 6;                   // duri
      return (x & 3) < 2 ? 12 : 13;
    }
    case B_COAL: case B_IRON: case B_GOLD: case B_DIAMOND: {
      const uint32_t c = mc_hash((x + 1) / 3 + b, (y + 1) / 3, 71) % 9u;
      const int spot = c < 3 && ((x + y) & 1 ? n < 200 : 1);
      const uint8_t base = n < 20 ? 5 : ((mc_hash((x + (y / 2) * 2) / 3, y / 2, 41) % 10u) < 6 ? 4 : 5);
      if (!spot) return base;
      return b == B_COAL ? 15 : (b == B_IRON ? 24 : (b == B_GOLD ? 25 : 26));
    }
    case B_FURNACE: {
      if (f == 2) return n < 128 ? 4 : 5;
      if (f == 0) { if (x >= 3 && x <= 12 && y >= 3 && y <= 12) return (x == 3 || x == 12 || y == 3 || y == 12) ? 14 : 15; return n < 128 ? 4 : 5; }
      if (x >= 3 && x <= 12 && y >= 6 && y <= 13) {             // mulut tungku
        if (x == 3 || x == 12 || y == 6) return 14;
        if (y >= 11) return (x >= 5 && x <= 10) ? (y == 11 ? MC_TEX_FLAME2 : MC_TEX_FLAME) : 15;
        return 15;
      }
      const int cx = x + (y / 4) * 3;
      if (cx % 4 == 3 || y % 4 == 3) return 5;
      return (mc_hash(cx / 4, y / 4, 63) & 1u) ? 4 : 5; }
    case B_BED: {
      if (f == 2) return n < 128 ? 10 : 11;
      if (f == 0) {
        if (x < 2 || x > 13 || y < 1 || y > 14) return 17;
        if (y < 6) return (y == 1 || x == 2 || x == 13) ? 22 : 21;                // bantal
        return n < 40 ? 17 : 16; }                                               // selimut
      if (y < 6) return n < 128 ? 16 : 17;
      return (y % 4 == 3) ? 11 : 10; }
    case B_WATER: return n < 128 ? 19 : 20;
    case B_CHEST:
      if (x == 0 || x == 15 || y == 0 || y == 15) return 9;
      if (f == 1 && y == 6) return 9;
      if (f == 1 && x >= 7 && x <= 8 && y >= 5 && y <= 8) return 25;           // kunci emas
      return n < 40 ? 11 : 10;
    case B_FARM: if (f != 0) return n < 128 ? 2 : 3; return (x % 4 < 2) ? 9 : 3;   // alur bajakan
    case B_WHEAT0: case B_WHEAT1: case B_WHEAT2: case B_WHEAT3: {
      if (f != 1) return MC_TEX_CLEAR;
      const int top = 12 - (b - B_WHEAT0) * 4;                                  // makin tinggi tiap tahap
      if (y < top || (x % 3) != 1) return MC_TEX_CLEAR;
      if (b == B_WHEAT3) return y < 7 ? 25 : 6;
      return n < 128 ? 0 : 1; }
  }
  return mc_isw(b) ? (n < 128 ? 19 : 20) : 14;
}

static const char* const mc_spr_pick[16] = {
  "................", "................", "................", "....hhhhh.......", "..hhHHHHHhh.....", "...HH...HHHhs...", "..........HHh...", ".........ssHh...",
  "........Ss.HHh..", ".......ss...Hh..", "......Ss....Hh..", ".....ss.....Hh..", "....Ss.....HHh..", "...ss......Hh...", "..Ss........h...", "................" };
static const char* const mc_spr_axe[16] = {
  "................", "................", "........HHhh....", ".......HHHhhh...", "......HHHHhhh...", "......HHHHh.h...", ".......HH.Ss....", ".........ss.....",
  "........Ss......", ".......ss.......", "......Ss........", ".....ss.........", "....Ss..........", "...ss...........", "..Ss............", "................" };
static const char* const mc_spr_sword[16] = {
  "................", "..............Hh", ".............Hh.", "............Hh..", "...........Hh...", "..........Hh....", ".........Hh.....", "........Hh......",
  "...S...Hh.......", "....S.Hh........", ".....S..........", "....S.S.........", "...S...S........", ".sS.............", ".Ss.............", "................" };
static const char* const mc_spr_ingot[16] = {
  "................", "................", "................", "................", "................", "................", "....HHHHHHHHH...", "...HHHHHHHHHHh..",
  "..HHHHHHHHHHhh..", "..hhhhhhhhhhh...", "................", "................", "................", "................", "................", "................" };
static const char* const mc_spr_pork[16] = {
  "................", "................", "...ppppp........", "..pPPPPPp.......", ".pPPPPPPPp......", ".pPPPPPPPp......", ".pPPPPPPPp......", ".pPPPPPPPp......",
  "..pPPPPWw.......", "...pppppWw......", ".........Ww.....", "..........Ww....", "...........Ww...", "............WWw.", "...........WWWw.", "................" };
static const char* const mc_spr_cooked[16] = {
  "................", "................", "...ccccc........", "..cCCCCCc.......", ".cCCCCCCCc......", ".cCCCCCCCc......", ".cCCCCCCCc......", ".cCCCCCCCc......",
  "..cCCCCWw.......", "...cccccWw......", ".........Ww.....", "..........Ww....", "...........Ww...", "............WWw.", "...........WWWw.", "................" };
static const char* const mc_spr_seed[16] = {
  "................", "................", "....HH..........", "...HHHh....HH...", "...HHhh...HHHh..", "....hh....HHhh..", "........HH.hh...", ".......HHHh.....",
  "..HH...HHhh.....", ".HHHh...hh......", ".HHhh.....HH....", "..hh.....HHHh...", ".....HH..HHhh...", "....HHHh..hh....", "....HHhh........", "................" };
static const char* const mc_spr_wheat[16] = {
  "................", "...H...H...H....", "..HhH.HhH.HhH...", "..HhH.HhH.HhH...", "...H...H...H....", "...h...h...h....", "....h..h..h.....", "....h..h..h.....",
  ".....h.h.h......", "......hhh.......", ".....SSSSS......", "......hhh.......", ".....h.h.h......", "....h..h..h.....", "................", "................" };
static const char* const mc_spr_bread[16] = {
  "................", "................", "................", "................", ".....CCCCCC.....", "...CCHCCHCCCC...", "..CCHCCHCCHCCC..", "..CCCCCCCCCCCC..",
  "..cCCCCCCCCCCc..", "..cccccccccccc..", "...cccccccccc...", "................", "................", "................", "................", "................" };
static const char* const mc_spr_hoe[16] = {
  "................", "................", ".....hhhhh......", "....hHHHHHh.....", "....h....HHs....", "..........Ss....", ".........ss.....", "........Ss......",
  ".......ss.......", "......Ss........", ".....ss.........", "....Ss..........", "...ss...........", "..Ss............", "................", "................" };
static const char* const mc_spr_bucket[16] = {
  "................", "................", "....hhhhhhhh....", "...h........h...", "..hHHHHHHHHHHh..", "..HqqqqqqqqqqH..", "..hHHHHHHHHHHh..", "...HHHHHHHHHH...",
  "...HHHHHHHHHh...", "...hHHHHHHHHh...", "....HHHHHHHh....", "....hHHHHHhh....", ".....hhhhhh.....", "................", "................", "................" };
// huruf sprite -> bahan palet: S/s gagang, H/h kepala (menurut tingkat), P/p daging mentah, C/c daging matang, W/w tulang
static uint8_t mc_item_texel(int id, int x, int y) {
  static const uint8_t headH[4] = { 10, 4, 18, 26 }, headh[4] = { 11, 5, 5, 20 };
  const char* const* spr; int tier = 0;
  if (id >= I_SEED) {
    const char c = id >= I_BEEF ? ((id == I_STEAK || id == I_CCHICKEN) ? mc_spr_cooked : mc_spr_pork)[y][x]
                 : (id == I_SEED ? mc_spr_seed : id == I_WHEAT ? mc_spr_wheat : id == I_BREAD ? mc_spr_bread : id == I_HOE ? mc_spr_hoe : mc_spr_bucket)[y][x];
    const int chick = id == I_CHICKEN || id == I_CCHICKEN;
    switch (c) {
      case 'H': return id == I_SEED ? 1 : (id == I_HOE ? 4 : (id == I_BUCKET || id == I_WBUCKET ? 18 : 25));
      case 'h': return id == I_SEED ? 13 : (id == I_WHEAT ? 7 : 5);
      case 'q': return id == I_WBUCKET ? 20 : 15;
      case 'S': return 8; case 's': return 9;
      case 'P': return chick ? 22 : 16; case 'p': return chick ? 6 : 17;
      case 'C': return id == I_BREAD ? 10 : (chick ? 25 : 9); case 'c': return id == I_BREAD ? 11 : 8;
      case 'W': return 21; case 'w': return 22;
      default: return MC_TEX_CLEAR;
    }
  }
  if (id == I_INGOT) { spr = mc_spr_ingot; tier = 2; }
  else if (id == I_PORK) spr = mc_spr_pork;
  else if (id == I_COOKED) spr = mc_spr_cooked;
  else { const int k = mc_tool_kind(id); if (!k) return MC_TEX_CLEAR; spr = k == 1 ? mc_spr_pick : (k == 2 ? mc_spr_axe : mc_spr_sword); tier = mc_tool_tier(id); }
  switch (spr[y][x]) {
    case 'H': return headH[tier]; case 'h': return headh[tier]; case 'S': return 8; case 's': return 9;
    case 'P': return 24; case 'p': return 16; case 'C': return 11; case 'c': return 9; case 'W': return 21; case 'w': return 22;
    default: return MC_TEX_CLEAR;
  }
}

static void mc_pal_build(mc_gfx_t* g, float d, float ss) {
  static const uint8_t base[MC_NMAT][3] = {
    {96,168,48},{84,150,40},{134,96,67},{120,85,58},{128,128,128},{112,112,112},{219,207,142},{205,192,128},
    {102,81,50},{86,68,40},{176,144,88},{155,118,70},{52,120,36},{42,100,28},{60,60,60},{40,40,40},
    {150,70,55},{130,58,45},{190,180,170},{38,96,190},{74,140,224},{244,248,252},{222,232,244},{205,235,245},
    {214,166,136},{250,215,60},{84,228,230} };
  static const float fb[3] = { 1.0f, 0.82f, 0.64f };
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
  static const float cave[3] = { 0.22f, 0.25f, 0.32f }, warm[3] = { 1.0f, 0.84f, 0.58f };
  memset(g->pal_rgb, 0, sizeof g->pal_rgb);
  for (int i = 0; i < MC_NMAT; i++) for (int s = 0; s < MC_NS; s++) {
    for (int k = 0; k < 3; k++) {
      float v;
      if (s < 3) v = base[i][k] * fb[s] * lm * tint[k];
      else if (s == 3) v = base[i][k] * 0.82f * lm * tint[k] * 0.4f + haze[k] * 0.6f;
      else if (s < 6) v = base[i][k] * (s == 4 ? 1.0f : 0.78f) * cave[k];
      else v = base[i][k] * (s == 6 ? 1.0f : 0.82f) * warm[k];
      g->pal_rgb[i * MC_NS + s][k] = (uint8_t)mc_clampf(v + 0.5f, 0.0f, 255.0f);
    }
  }
  for (int i = 0; i < MC_NSKY; i++) for (int k = 0; k < 3; k++)
    g->pal_rgb[MC_SKY0 + i][k] = (uint8_t)(haze[k] + (zen[k] - haze[k]) * (i / (float)(MC_NSKY - 1)) + 0.5f);
  { static const float cd[3] = { 238, 243, 252 }, cn[3] = { 36, 42, 70 }, cs[3] = { 252, 190, 150 };
    for (int k = 0; k < 3; k++) { float v = cn[k] + (cd[k] - cn[k]) * d; v += (cs[k] - v) * ss * 0.5f; g->pal_rgb[MC_CLOUD][k] = (uint8_t)mc_clampf(v, 0, 255); } }
  static const uint8_t ui[12][3] = { {255,255,255},{0,0,0},{130,130,130},{70,70,70},{250,210,60},{222,40,50},{110,20,30},{255,140,30},{80,150,255},{190,190,190},{22,22,30},{255,240,150} };
  for (int i = 0; i < 12; i++) for (int k = 0; k < 3; k++) g->pal_rgb[MC_UI_WHITE + i][k] = ui[i][k];
  g->pal_rgb[MC_UI_GREEN][0] = 60; g->pal_rgb[MC_UI_GREEN][1] = 205; g->pal_rgb[MC_UI_GREEN][2] = 80;
  { static const uint8_t mob[5][3] = { {96,150,72},{30,150,170},{58,52,150},{238,160,160},{205,110,120} };
    const float ml = lm < 0.62f ? 0.62f : lm;
    for (int i = 0; i < 5; i++) for (int s = 0; s < 3; s++) for (int k = 0; k < 3; k++)
      g->pal_rgb[MC_MOB0 + i * 3 + s][k] = (uint8_t)mc_clampf(mob[i][k] * fb[s] * ml * (0.5f + 0.5f * tint[k]) + 0.5f, 0.0f, 255.0f); }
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
  memset(g->tex, 14, sizeof g->tex);
  for (int b = 1; b < B_COUNT; b++) for (int f = 0; f < 3; f++) for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++)
    g->tex[b][f][y * 16 + x] = mc_texel(b, f, x, y);
  for (int b = B_COUNT; b < MC_NID; b++) for (int f = 0; f < 3; f++) for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++)
    g->tex[b][f][y * 16 + x] = mc_item_texel(b, x, y);
  g->pal_key = -1; mc_gfx_light(g, 0.2f);
}

// ---------- teks 3x5 ----------
static const char* const mc_glyph_tab =
  "010101111101101" "110101110101110" "011100100100011" "110101101101110" "111100110100111" "111100110100100" "011100101101011"
  "101101111101101" "111010010010111" "001001001101010" "101101110101101" "100100100100111" "101111111101101" "110101101101101"
  "010101101101010" "110101110100100" "010101101111011" "110101110101101" "011100010001110" "111010010010010" "101101101101111"
  "101101101101010" "101101111111101" "101101010101101" "101101010010010" "111001010100111"
  "111101101101111" "010110010010111" "110001010100111" "110001010001110" "101101111001001" "111100110001110" "011100111101111"
  "111001010010010" "111101111101111" "111101111001110"
  "000000000000000" "000010000010000" "001001010100100" "000000111000000" "000010111010000" "000000000000010" "001010100010001" "100010001010100" "010010010000010";
static int mc_glyph_idx(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a';
  if (c >= '0' && c <= '9') return 26 + (c - '0');
  switch (c) { case ':': return 37; case '/': return 38; case '-': return 39; case '+': return 40; case '.': return 41; case '<': return 42; case '>': return 43; case '!': return 44; default: return 36; }
}
static inline void mc_px(uint8_t* o, int x, int y, uint8_t c) { if ((unsigned)x < MC_OUT_W && (unsigned)y < MC_OUT_H) o[y * MC_OUT_W + x] = c; }
static int mc_text_w(const char* s, int sc) { int n = 0; while (s[n]) n++; return n ? n * 4 * sc - sc : 0; }
static void mc_text(uint8_t* o, int x, int y, const char* s, uint8_t col, int sc, int shadow) {
  for (; *s; s++, x += 4 * sc) {
    if (*s == ' ') continue;
    const char* gl = mc_glyph_tab + mc_glyph_idx(*s) * 15;
    for (int r = 0; r < 5; r++) for (int c = 0; c < 3; c++) if (gl[r * 3 + c] == '1') {
      for (int j = 0; j < sc; j++) for (int i = 0; i < sc; i++) {
        if (shadow) mc_px(o, x + c * sc + i + 1, y + r * sc + j + 1, MC_UI_BLACK);
      }
    }
    for (int r = 0; r < 5; r++) for (int c = 0; c < 3; c++) if (gl[r * 3 + c] == '1')
      for (int j = 0; j < sc; j++) for (int i = 0; i < sc; i++) mc_px(o, x + c * sc + i, y + r * sc + j, col);
  }
}
static void mc_rect(uint8_t* o, int x0, int y0, int x1, int y1, uint8_t c) {      // [x0,x1) x [y0,y1)
  for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) mc_px(o, x, y, c);
}
static void mc_icon(uint8_t* o, const mc_gfx_t* gf, int b, int x0, int y0, int dim) {      // ikon blok 16x16
  for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
    const uint8_t v = gf->tex[b][b == B_GRASS ? 0 : 1][y * 16 + x];
    if (v == MC_TEX_CLEAR) continue;
    if (dim && ((x + y) & 1)) continue;
    mc_px(o, x0 + x, y0 + y, v == MC_TEX_FLAME ? MC_UI_ORANGE : (v == MC_TEX_FLAME2 ? MC_UI_YELLOW : (uint8_t)(v * MC_NS)));
  }
}

// ---------- mob: model kotak ----------
typedef struct { float a[3], b[3]; uint8_t mat; } mc_box_t;     // mat 0..4 = bahan mob, 9 = hitam (mata)
static int mc_mob_model(const mc_mob_t* m, mc_box_t* bx) {
  int n = 0;
#define MCB(x0, y0, z0, x1, y1, z1, mt) do { bx[n].a[0] = x0; bx[n].a[1] = y0; bx[n].a[2] = z0; bx[n].b[0] = x1; bx[n].b[1] = y1; bx[n].b[2] = z1; bx[n].mat = mt; n++; } while (0)
  const float sw = sinf(m->ph) * 0.28f;
  if (m->type == MOB_CREEPER) {
    MCB(-0.24f, 0.0f, 0.04f + sw * 0.5f, -0.02f, 0.34f, 0.30f + sw * 0.5f, 113);
    MCB(0.02f, 0.0f, 0.04f - sw * 0.5f, 0.24f, 0.34f, 0.30f - sw * 0.5f, 113);
    MCB(-0.24f, 0.0f, -0.28f, 0.24f, 0.34f, -0.04f, 113);
    MCB(-0.20f, 0.34f, -0.13f, 0.20f, 1.12f, 0.13f, 100);
    MCB(-0.25f, 1.12f, -0.22f, 0.25f, 1.60f, 0.24f, 101);
    MCB(-0.17f, 1.36f, 0.24f, -0.05f, 1.47f, 0.255f, 9);
    MCB(0.05f, 1.36f, 0.24f, 0.17f, 1.47f, 0.255f, 9);
    MCB(-0.07f, 1.18f, 0.24f, 0.07f, 1.36f, 0.255f, 9);
  } else if (m->type == MOB_COW) {
    MCB(-0.30f, 0.55f, -0.52f, 0.30f, 1.12f, 0.32f, 108);
    MCB(-0.31f, 0.70f, -0.28f, 0.31f, 1.00f, 0.02f, 121);
    MCB(-0.22f, 0.85f, 0.32f, 0.22f, 1.35f, 0.66f, 109);
    MCB(-0.14f, 0.85f, 0.66f, 0.14f, 1.02f, 0.72f, 3);
    MCB(-0.18f, 1.15f, 0.66f, -0.10f, 1.23f, 0.67f, 9);
    MCB(0.10f, 1.15f, 0.66f, 0.18f, 1.23f, 0.67f, 9);
    MCB(-0.28f, 0.0f, 0.10f + sw, -0.10f, 0.55f, 0.28f + sw, 109);
    MCB(0.10f, 0.0f, 0.10f - sw, 0.28f, 0.55f, 0.28f - sw, 109);
    MCB(-0.28f, 0.0f, -0.48f - sw, -0.10f, 0.55f, -0.30f - sw, 109);
    MCB(0.10f, 0.0f, -0.48f + sw, 0.28f, 0.55f, -0.30f + sw, 109);
  } else if (m->type == MOB_CHICKEN) {
    MCB(-0.16f, 0.22f, -0.22f, 0.16f, 0.50f, 0.16f, 121);
    MCB(-0.10f, 0.42f, 0.10f, 0.10f, 0.72f, 0.28f, 121);
    MCB(-0.07f, 0.50f, 0.28f, 0.07f, 0.58f, 0.37f, 125);
    MCB(-0.09f, 0.61f, 0.28f, -0.05f, 0.66f, 0.29f, 9);
    MCB(0.05f, 0.61f, 0.28f, 0.09f, 0.66f, 0.29f, 9);
    MCB(-0.03f, 0.72f, 0.14f, 0.03f, 0.75f, 0.24f, 116);
    MCB(-0.10f, 0.0f, -0.04f + sw * 0.5f, -0.05f, 0.22f, 0.02f + sw * 0.5f, 125);
    MCB(0.05f, 0.0f, -0.04f - sw * 0.5f, 0.10f, 0.22f, 0.02f - sw * 0.5f, 125);
  } else if (m->type == MOB_SKELETON) {
    MCB(-0.16f, 0.0f, -0.05f + sw, -0.07f, 0.72f, 0.05f + sw, 121);
    MCB(0.07f, 0.0f, -0.05f - sw, 0.16f, 0.72f, 0.05f - sw, 121);
    MCB(-0.20f, 0.72f, -0.08f, 0.20f, 1.40f, 0.08f, 121);
    MCB(-0.22f, 1.40f, -0.22f, 0.22f, 1.84f, 0.22f, 121);
    MCB(-0.34f, 0.80f, -0.05f, -0.22f, 1.38f, 0.05f, 121);
    MCB(0.22f, 1.20f, -0.05f, 0.32f, 1.34f, 0.55f, 121);
    MCB(-0.16f, 1.58f, 0.22f, -0.06f, 1.68f, 0.235f, 9);
    MCB(0.06f, 1.58f, 0.22f, 0.16f, 1.68f, 0.235f, 9);
  } else if (m->type == MOB_ZOMBIE) {
    MCB(-0.26f, 0.0f, -0.12f + sw, -0.02f, 0.72f, 0.12f + sw, 2);
    MCB(0.02f, 0.0f, -0.12f - sw, 0.26f, 0.72f, 0.12f - sw, 2);
    MCB(-0.26f, 0.72f, -0.14f, 0.26f, 1.40f, 0.14f, 1);
    MCB(-0.22f, 1.40f, -0.22f, 0.22f, 1.84f, 0.22f, 0);
    MCB(-0.48f, 1.10f, -0.10f, -0.26f, 1.38f, 0.74f, 0);
    MCB(0.26f, 1.10f, -0.10f, 0.48f, 1.38f, 0.74f, 0);
    MCB(-0.16f, 1.58f, 0.22f, -0.06f, 1.68f, 0.235f, 9);
    MCB(0.06f, 1.58f, 0.22f, 0.16f, 1.68f, 0.235f, 9);
  } else {
    MCB(-0.26f, 0.32f, -0.42f, 0.26f, 0.72f, 0.30f, 3);
    MCB(-0.20f, 0.42f, 0.28f, 0.20f, 0.82f, 0.64f, 3);
    MCB(-0.10f, 0.46f, 0.64f, 0.10f, 0.62f, 0.72f, 4);
    MCB(-0.16f, 0.64f, 0.64f, -0.10f, 0.72f, 0.65f, 9);
    MCB(0.10f, 0.64f, 0.64f, 0.16f, 0.72f, 0.65f, 9);
    MCB(-0.26f, 0.0f, 0.14f + sw, -0.10f, 0.32f, 0.30f + sw, 3);
    MCB(0.10f, 0.0f, 0.14f - sw, 0.26f, 0.32f, 0.30f - sw, 3);
    MCB(-0.26f, 0.0f, -0.38f - sw, -0.10f, 0.32f, -0.22f - sw, 3);
    MCB(0.10f, 0.0f, -0.38f + sw, 0.26f, 0.32f, -0.22f + sw, 3);
  }
#undef MCB
  return n;
}

// ---------- renderer ----------
static inline int mc_occ(const uint8_t* wb, int x, int y, int z) {
  if (y < 0) return 1;
  if (y >= MC_H) return 0;
  const uint8_t b = wb[MC_IDX(x, y, z)];
  return b && b != B_TORCH && !mc_isw(b) && !mc_isw_wheat(b);
}

static void mc_render_mobs(const mc_game_t* g, const float A[][3], const float Bv[][3], const float f[3], const float r[3], const float u[3],
                           const float eye[3], float TX, float TY, int rw, int rh, float* depth, uint8_t* R) {
  static const float bayer[16] = { 0.5f/16, 8.5f/16, 2.5f/16, 10.5f/16, 12.5f/16, 4.5f/16, 14.5f/16, 6.5f/16,
                                   3.5f/16, 11.5f/16, 1.5f/16, 9.5f/16, 15.5f/16, 7.5f/16, 13.5f/16, 5.5f/16 };
  for (int mi = 0; mi < MC_MAXMOB; mi++) {
    const mc_mob_t* m = &g->mob[mi]; if (!m->type) continue;
    mc_box_t bx[10]; const int nb = mc_mob_model(m, bx);
    const float mx = eye[0] + mc_wrapd(m->x - eye[0], MC_W), mz = eye[2] + mc_wrapd(m->z - eye[2], MC_D), my = m->y;
    float dx0 = mx - eye[0], dz0 = mz - eye[2];
    if (dx0 * dx0 + dz0 * dz0 > mc_view_maxt * mc_view_maxt) continue;
    const float ys = sinf(m->yaw), yc = cosf(m->yaw);
    float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
    for (int i = 0; i < nb; i++) for (int k = 0; k < 3; k++) { if (bx[i].a[k] < lo[k]) lo[k] = bx[i].a[k]; if (bx[i].b[k] > hi[k]) hi[k] = bx[i].b[k]; }
    int x0 = rw, x1 = -1, y0 = rh, y1 = -1, anyfront = 0, behind = 0;
    for (int c = 0; c < 8; c++) {
      const float lx = (c & 1) ? hi[0] : lo[0], ly = (c & 2) ? hi[1] : lo[1], lz = (c & 4) ? hi[2] : lo[2];
      const float vx = mx + lx * yc + lz * ys - eye[0], vy = my + ly - eye[1], vz = mz - lx * ys + lz * yc - eye[2];
      const float zc = vx * f[0] + vy * f[1] + vz * f[2];
      if (zc < 0.15f) { behind = 1; continue; }
      anyfront = 1;
      const float cxs = (vx * r[0] + vy * r[1] + vz * r[2]) / zc / TX, cys = (vx * u[0] + vy * u[1] + vz * u[2]) / zc;
      const int px = (int)floorf((cxs + 1.0f) * 0.5f * rw - 0.5f), py = (int)floorf((1.0f - cys / TY) * 0.5f * rh - 0.5f);
      if (px < x0) x0 = px; if (px > x1) x1 = px; if (py < y0) y0 = py; if (py > y1) y1 = py;
    }
    if (!anyfront) continue;
    if (behind) { x0 = 0; x1 = rw - 1; y0 = 0; y1 = rh - 1; }
    x0 = x0 - 1 < 0 ? 0 : x0 - 1; y0 = y0 - 1 < 0 ? 0 : y0 - 1; x1 = x1 + 1 >= rw ? rw - 1 : x1 + 1; y1 = y1 + 1 >= rh ? rh - 1 : y1 + 1;
    if (x1 < x0 || y1 < y0) continue;
    const float ex = eye[0] - mx, ey = eye[1] - my, ez = eye[2] - mz;
    const float olx = ex * yc - ez * ys, oly = ey, olz = ex * ys + ez * yc;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
      const float dx = A[x][0] + Bv[y][0], dy = A[x][1] + Bv[y][1], dz = A[x][2] + Bv[y][2];
      const float dlx = dx * yc - dz * ys, dly = dy, dlz = dx * ys + dz * yc;
      const float dl[3] = { dlx, dly, dlz }, ol[3] = { olx, oly, olz };
      float bt = depth[y * rw + x]; int bi = -1, bax = 0;
      // kotak pembatas dulu
      { float t0 = 0, t1 = bt; int ok = 1;
        for (int k = 0; k < 3 && ok; k++) {
          if (fabsf(dl[k]) < 1e-8f) { if (ol[k] < lo[k] || ol[k] > hi[k]) ok = 0; }
          else { float a = (lo[k] - ol[k]) / dl[k], b = (hi[k] - ol[k]) / dl[k]; if (a > b) { const float t = a; a = b; b = t; } if (a > t0) t0 = a; if (b < t1) t1 = b; if (t0 > t1) ok = 0; }
        }
        if (!ok) continue; }
      for (int i = 0; i < nb; i++) {
        float t0 = 0, t1 = bt; int ok = 1, ax = 0;
        for (int k = 0; k < 3 && ok; k++) {
          if (fabsf(dl[k]) < 1e-8f) { if (ol[k] < bx[i].a[k] || ol[k] > bx[i].b[k]) ok = 0; }
          else {
            float a = (bx[i].a[k] - ol[k]) / dl[k], b = (bx[i].b[k] - ol[k]) / dl[k];
            if (a > b) { const float t = a; a = b; b = t; }
            if (a > t0) { t0 = a; ax = k; } if (b < t1) t1 = b;
            if (t0 > t1) ok = 0;
          }
        }
        if (ok && t0 > 1e-4f && t0 < bt) { bt = t0; bi = i; bax = ax; }
      }
      if (bi < 0) continue;
      depth[y * rw + x] = bt;
      const int shade = bax == 1 ? (dly < 0 ? 0 : 2) : (bax == 0 ? 1 : 2);
      uint8_t px = bx[bi].mat == 9 ? (uint8_t)MC_UI_BLACK : (uint8_t)(bx[bi].mat >= 100 ? (bx[bi].mat - 100) * MC_NS + shade : MC_MOB0 + bx[bi].mat * 3 + shade);
      if (m->fuse > 0 && ((int)(m->fuse * 8.0f) & 1)) px = MC_UI_WHITE;                 // creeper berkedip sebelum meledak
      if (m->hurt > 0 && bayer[(y & 3) * 4 + (x & 3)] < 0.7f) px = MC_UI_RED;
      R[y * rw + x] = px;
    }
  }
}

// scale 1 = 320x200 penuh, 2 = 160x100 diperbesar 2x. (tx,ty,tz) = blok yang disorot (garis tepi hitam), ty < 0 = tidak ada.
#include "mc_tri.h"
static void mc_render(const mc_game_t* g, const mc_gfx_t* gf, uint8_t* out, int scale, int tx, int ty, int tz) {
  if (mc_tri_on && scale == 1 && mc_render_tri(g, gf, out, tx, ty, tz)) return;
  static float A[MC_OUT_W][3], Bv[MC_OUT_H][3];
  static float depth[MC_OUT_W * MC_OUT_H];
  static uint8_t R[MC_OUT_W * MC_OUT_H];
  static const float bayer[16] = { 0.5f/16, 8.5f/16, 2.5f/16, 10.5f/16, 12.5f/16, 4.5f/16, 14.5f/16, 6.5f/16,
                                   3.5f/16, 11.5f/16, 1.5f/16, 9.5f/16, 15.5f/16, 7.5f/16, 13.5f/16, 5.5f/16 };
  const mc_world_t* w = &g->w; const mc_player_t* p = &g->p;
  const int rw = MC_OUT_W / scale, rh = MC_OUT_H / scale;
  const float sy = sinf(p->yaw), cy = cosf(p->yaw), sp = sinf(p->pitch), cp = cosf(p->pitch);
  const float f[3] = { sy * cp, sp, cy * cp }, r[3] = { cy, 0, -sy }, u[3] = { -sy * sp, cp, -cy * sp };
  const float TX = 0.70f, TY = TX * MC_OUT_H / MC_OUT_W;
  for (int x = 0; x < rw; x++) { const float c = ((x + 0.5f) / rw * 2 - 1) * TX; for (int k = 0; k < 3; k++) A[x][k] = f[k] + r[k] * c; }
  for (int y = 0; y < rh; y++) { const float c = -((y + 0.5f) / rh * 2 - 1) * TY; for (int k = 0; k < 3; k++) Bv[y][k] = u[k] * c; }
  const float ox = p->x, oy = p->y + MC_EYE + p->camoff, oz = p->z, fog0 = mc_view_fog0(), maxt = mc_view_maxt, invf = 1.0f / (maxt - fog0);
  const int cx0 = (int)floorf(ox), cy0 = (int)floorf(oy), cz0 = (int)floorf(oz);
  const int uw = mc_is_water(w, cx0, cy0, cz0);                     // mata di dalam air
  float sun[3]; mc_sun_dir(p->tod, sun);
  float dayv, dusk; mc_light_params(p->tod, &dayv, &dusk);
  const int ph = (int)(p->tod * MC_DAYLEN * 1.6f);                  // fase animasi air
  const float drift = p->tod * MC_DAYLEN * 0.8f;                    // awan bergeser pelan
  const uint8_t* wb = w->b; const int hmax = w->hmax;
  // obor di dekat kamera (koordinat relatif terhadap sel kamera)
  float trx[16], try_[16], trz[16]; int nt = 0;
  for (int i = 0; i < w->ntorch && nt < 16; i++) {
    const float dx = mc_wrapd((float)(w->tx[i] - cx0), MC_W), dz = mc_wrapd((float)(w->tz[i] - cz0), MC_D), dy = (float)(w->ty[i] - cy0);
    if (dx * dx + dz * dz + dy * dy < 26.0f * 26.0f) { trx[nt] = dx; try_[nt] = dy; trz[nt] = dz; nt++; }
  }

  for (int y = 0; y < rh; y++) {
    for (int x = 0; x < rw; x++) {
      const float bay = bayer[(y & 3) * 4 + (x & 3)];
      const float dx = A[x][0] + Bv[y][0], dy = A[x][1] + Bv[y][1], dz = A[x][2] + Bv[y][2];
      int ix = cx0, iy = cy0, iz = cz0;
      const float adx = fabsf(dx), ady = fabsf(dy), adz = fabsf(dz);
      const float ixv = adx > 1e-8f ? 1.0f / adx : 1e30f, iyv = ady > 1e-8f ? 1.0f / ady : 1e30f, izv = adz > 1e-8f ? 1.0f / adz : 1e30f;
      const int sx = dx < 0 ? -1 : 1, sy_ = dy < 0 ? -1 : 1, sz = dz < 0 ? -1 : 1;
      float tmx = adx > 1e-8f ? (dx < 0 ? ox - ix : ix + 1 - ox) * ixv : 1e30f;
      float tmy = ady > 1e-8f ? (dy < 0 ? oy - iy : iy + 1 - oy) * iyv : 1e30f;
      float tmz = adz > 1e-8f ? (dz < 0 ? oz - iz : iz + 1 - oz) * izv : 1e30f;
      float t = 0, wt = -1.0f, uu = 0, vv = 0; int axis = 0, wax = 0, face = 0, lvl = 0, tv = 0; uint8_t blk = 0;
      for (;;) {
        if (tmx < tmy) { if (tmx < tmz) { axis = 0; t = tmx; ix += sx; tmx += ixv; } else { axis = 2; t = tmz; iz += sz; tmz += izv; } }
        else           { if (tmy < tmz) { axis = 1; t = tmy; iy += sy_; tmy += iyv; } else { axis = 2; t = tmz; iz += sz; tmz += izv; } }
        if (t > maxt || (unsigned)iy >= (unsigned)MC_H) break;
        if (iy >= hmax && sy_ > 0) break;                                   // di atas semua blok: pasti langit
        blk = wb[MC_IDX(ix, iy, iz)];
        if (!blk) continue;
        if (mc_isw(blk)) { if (!uw && wt < 0) { wt = t; wax = axis; } blk = 0; continue; }   // air: catat permukaan pertama, terus menembus
        if (mc_blk_see(blk)) {                                              // bisa tembus pandang: cek texel
          const float hx = ox + dx * t, hy = oy + dy * t, hz = oz + dz * t;
          if (axis == 0)      { uu = hz - iz; vv = 1 - (hy - iy); face = 1; lvl = 1; }
          else if (axis == 2) { uu = hx - ix; vv = 1 - (hy - iy); face = 1; lvl = 2; }
          else                { uu = hx - ix; vv = hz - iz; face = dy < 0 ? 0 : 2; lvl = dy < 0 ? 0 : 2; }
          tv = gf->tex[blk][face][((int)(vv * 16) & 15) * 16 + ((int)(uu * 16) & 15)];
          if (tv == MC_TEX_CLEAR) { blk = 0; continue; }
          break;
        }
        break;
      }
      uint8_t px;
      if (!blk) {
        if (uw) px = (uint8_t)(19 * MC_NS + 5);
        else {
          const float len = sqrtf(dx * dx + dy * dy + dz * dz), il = 1.0f / len;
          int s = (int)(dy * il * 24.0f); if (s < 0) s = 0; if (s >= MC_NSKY) s = MC_NSKY - 1;
          px = (uint8_t)(MC_SKY0 + s);
          const float dot = (dx * sun[0] + dy * sun[1] + dz * sun[2]) * il;
          if (dot > 0.9984f && sun[1] > -0.12f) px = MC_UI_YELLOW;                         // matahari
          else if (-dot > 0.9984f && -sun[1] > -0.12f) px = MC_UI_WHITE;                   // bulan
          else if (gf->stars && dy > 0.02f * len) {                                        // bintang (diam di langit)
            const uint32_t qx = (uint32_t)(int)(dx * il * 150.0f + 300.0f), qy = (uint32_t)(int)(dy * il * 150.0f + 300.0f), qz = (uint32_t)(int)(dz * il * 150.0f + 300.0f);
            if (mc_hash(qx, qz * 2654435761u + qy, 31) % 900u < (uint32_t)gf->stars * 2u) px = MC_UI_WHITE;
          }
          if (dy > 0.04f * len) {                                                          // awan kotak di ketinggian tetap
            const float k = (MC_H + 12 - oy) / dy;
            if (k > 0 && mc_hash((uint32_t)((int)floorf((ox + dx * k + drift) / 6) & 255), (uint32_t)((int)floorf((oz + dz * k) / 6) & 255), 77) % 100u < 22u) px = MC_CLOUD;
          }
        }
        depth[y * rw + x] = 1e9f;
      } else {
        if (!mc_blk_see(blk)) {
          const float hx = ox + dx * t, hy = oy + dy * t, hz = oz + dz * t;
          if (axis == 0)      { uu = hz - iz; vv = 1 - (hy - iy); face = 1; lvl = 1; }
          else if (axis == 2) { uu = hx - ix; vv = 1 - (hy - iy); face = 1; lvl = 2; }
          else                { uu = hx - ix; vv = hz - iz; face = dy < 0 ? 0 : 2; lvl = dy < 0 ? 0 : 2; }
          tv = gf->tex[blk][face][((int)(vv * 16) & 15) * 16 + ((int)(uu * 16) & 15)];
        }
        depth[y * rw + x] = t;
        const int ui_ = (int)(uu * 16) & 15, vi = (int)(vv * 16) & 15;
        if (ix == tx && iy == ty && iz == tz && (ui_ == 0 || ui_ == 15 || vi == 0 || vi == 15)) px = MC_UI_BLACK;
        else if (tv >= MC_TEX_FLAME) px = tv == MC_TEX_FLAME ? MC_UI_ORANGE : MC_UI_YELLOW;
        else {
          // sel di depan muka (udara) -> cahaya langit / obor / bayangan sudut
          const int fx = ix - (axis == 0 ? sx : 0), fy = iy - (axis == 1 ? sy_ : 0), fz = iz - (axis == 2 ? sz : 0);
          int l2 = lvl;
          if (t < 14.0f && !uw && !mc_blk_see(blk)) {          // AO: bayangan lembut di sudut / pinggir cekung
            const float eu = uu < 0.5f ? uu : 1.0f - uu, ev = vv < 0.5f ? vv : 1.0f - vv;
            const float pu = 1.0f - 2.0f * eu, pv = 1.0f - 2.0f * ev;
            int ux = 0, uy = 0, uz = 0, vx = 0, vy = 0, vz = 0;
            const int du = uu < 0.5f ? -1 : 1;
            if (axis == 0)      { uz = du; vy = vv < 0.5f ? 1 : -1; }
            else if (axis == 2) { ux = du; vy = vv < 0.5f ? 1 : -1; }
            else                { ux = du; vz = vv < 0.5f ? -1 : 1; }
            const int s1 = mc_occ(wb, fx + ux, fy + uy, fz + uz), s2 = mc_occ(wb, fx + vx, fy + vy, fz + vz);
            float a = (s1 ? pu : 0.0f) + (s2 ? pv : 0.0f);
            if (!(s1 && s2) && mc_occ(wb, fx + ux + vx, fy + uy + vy, fz + uz + vz)) a += pu * pv * 0.7f;
            if (a > 0.0f) { l2 += (int)(a * 1.2f + bay); if (l2 > 2) l2 = 2; }
          }
          const int sky = fy >= MC_H || fy >= (int)w->top[MC_COL(fx, fz)];
          int lit = 0;
          if (nt && !uw && (!sky || dayv < 0.6f)) {
            const float rx = (float)(fx - cx0), ry = (float)(fy - cy0), rz = (float)(fz - cz0);
            float md = 1e9f;
            for (int i = 0; i < nt; i++) { const float ddx = rx - trx[i], ddy = ry - try_[i], ddz = rz - trz[i], d2 = ddx * ddx + ddy * ddy + ddz * ddz; if (d2 < md) md = d2; }
            lit = md < 40.0f * (1.0f - 0.85f * bay);
          }
          const int mat = uw ? 19 : tv;
          int s;
          if (uw) s = l2;
          else if (lit) s = 6 + (l2 > 0);
          else if (!sky) s = 4 + (l2 > 0);
          else s = l2;
          px = (uint8_t)(mat * MC_NS + s);
          if (uw) { if (t * 0.12f > bay) px = (uint8_t)(19 * MC_NS + 5); }
          else if (sky && !lit && t > fog0) {                                 // kabut: dekat -> jauh (60% kabut) -> langit, dicampur dither
            const float fq = (t - fog0) * invf;
            if (fq < 0.5f) { if (fq * 2.0f > bay) px = (uint8_t)(mat * MC_NS + 3); }
            else px = (fq - 0.5f) * 2.0f > bay ? (uint8_t)MC_SKY0 : (uint8_t)(mat * MC_NS + 3);
          }
        }
      }
      if (wt >= 0.0f) {                                         // permukaan air di depan benda: campur (dither) air dengan isi di bawahnya
        const float hx = ox + dx * wt, hy = oy + dy * wt, hz = oz + dz * wt;
        float uu2, vv2; int lv2;
        if (wax == 1) { uu2 = hx - floorf(hx); vv2 = hz - floorf(hz); lv2 = dy < 0 ? 0 : 2; }
        else if (wax == 0) { uu2 = hz - floorf(hz); vv2 = 1 - (hy - floorf(hy)); lv2 = 1; }
        else { uu2 = hx - floorf(hx); vv2 = 1 - (hy - floorf(hy)); lv2 = 2; }
        const int wi = (int)(uu2 * 16) & 15, wv = (int)(vv2 * 16) & 15;
        const int wave = (((wi * 2 + wv + ph) & 15) < 2) != ((mc_hash((uint32_t)wi, (uint32_t)wv, 9u) & 15u) == 0u);
        const int wf = wt > fog0 && (wt - fog0) * invf > bay;
        const uint8_t wpx = (uint8_t)((wave ? 20 : 19) * MC_NS + (wf ? 3 : lv2));
        const float depth_ = (blk ? t : maxt) - wt, thr = 0.5f + 0.5f * mc_clampf(depth_ * (1.0f / 3.0f), 0.0f, 1.0f);
        if (bay < thr) px = wpx;
      }
      R[y * rw + x] = px;
    }
  }
  mc_render_mobs(g, (const float(*)[3])A, (const float(*)[3])Bv, f, r, u, (float[3]){ ox, oy, oz }, TX, TY, rw, rh, depth, R);

  if (scale == 1) memcpy(out, R, MC_OUT_W * MC_OUT_H);
  else for (int y = 0; y < rh; y++) {
    uint8_t* o0 = out + (y * 2) * MC_OUT_W, *o1 = o0 + MC_OUT_W; const uint8_t* s = R + y * rw;
    for (int x = 0; x < rw; x++) { o0[x * 2] = o0[x * 2 + 1] = s[x]; }
    memcpy(o1, o0, MC_OUT_W);
  }
}

// ---------- HUD + menu ----------
// MC_MAP_V1: peta 33x33 (1 piksel = 2 blok), atas = arah pandang; titik kuning = rumah / titik lahir
static void mc_draw_map(const mc_game_t* g, uint8_t* out) {
  const mc_player_t* p = &g->p; const float sn = sinf(p->yaw), cs = cosf(p->yaw);
  mc_rect(out, 3, 3, 38, 38, MC_UI_BLACK);
  for (int j = -16; j <= 16; j++) for (int i = -16; i <= 16; i++) {
    const int x = (int)floorf(p->x + (cs * i - sn * j) * 2.0f) & (MC_W - 1), z = (int)floorf(p->z + (-sn * i - cs * j) * 2.0f) & (MC_D - 1);
    int y = MC_H - 1; while (y > 0 && g->w.b[MC_IDX(x, y, z)] == B_AIR) y--;
    const int b = g->w.b[MC_IDX(x, y, z)];
    const uint8_t c = (b == B_WATER || (b >= B_FLOW6 && b <= B_FLOW1)) ? MC_UI_BLUE : b == B_GRASS ? MC_UI_GREEN : (b == B_SAND || b == B_SANDSTONE) ? MC_UI_YELLOW :
                      b == B_SNOW ? MC_UI_WHITE : (b == B_LEAVES || b == B_LOG || b == B_CACTUS) ? MC_UI_SLOT : (b == B_PLANKS || b == B_BRICK) ? MC_UI_ORANGE : MC_UI_GRAY;
    mc_px(out, 20 + i, 20 + j, c);
  }
  const float hx = mc_wrapd(g->spx - p->x, MC_W), hz = mc_wrapd(g->spz - p->z, MC_D);
  const int mx = 20 + (int)mc_clampf((hx * cs - hz * sn) * 0.5f, -15.0f, 15.0f), my = 20 + (int)mc_clampf(-(hx * sn + hz * cs) * 0.5f, -15.0f, 15.0f);
  mc_rect(out, mx - 2, my - 2, mx + 2, my + 2, MC_UI_BLACK); mc_rect(out, mx - 1, my - 1, mx + 1, my + 1, MC_UI_YELLOW);
  mc_rect(out, 19, 19, 22, 22, MC_UI_RED); mc_px(out, 20, 18, MC_UI_RED);
  char t[24]; snprintf(t, sizeof t, "RUMAH %d", (int)sqrtf(hx * hx + hz * hz)); mc_text(out, 3, 41, t, MC_UI_WHITE, 1, 1);
  if (g->armor) mc_text(out, 3, 50, g->armor == 2 ? "ARMOR BERLIAN" : "ARMOR BESI", MC_UI_LGRAY, 1, 1);
  if (g->bow) mc_text(out, 3, 59, "BUSUR", MC_UI_LGRAY, 1, 1);
}
static void mc_draw_hud(const mc_game_t* g, const mc_gfx_t* gf, uint8_t* out) {
  const mc_player_t* p = &g->p;
  static const uint8_t heart[6][7] = { {0,1,1,0,1,1,0}, {1,1,1,1,1,1,1}, {1,1,1,1,1,1,1}, {0,1,1,1,1,1,0}, {0,0,1,1,1,0,0}, {0,0,0,1,0,0,0} };
  if (p->hurt > 0 && !p->dead) {                                    // kilat merah di pinggir layar
    const float a = mc_clampf(p->hurt * 1.6f, 0.0f, 1.0f);
    for (int y = 0; y < MC_OUT_H; y++) for (int x = 0; x < MC_OUT_W; x++) {
      const int dx = x < MC_OUT_W / 2 ? x : MC_OUT_W - 1 - x, dy = y < MC_OUT_H / 2 ? y : MC_OUT_H - 1 - y;
      const int m = dx < dy * 3 / 2 ? dx : dy * 3 / 2;
      if (m < 34 && ((x + y) & 1) == 0 && (34 - m) * a > 12) out[y * MC_OUT_W + x] = MC_UI_RED;
    }
  }
  // crosshair
  if (g->rain && mc_skylit(&g->w, (int)floorf(p->x) & (MC_W - 1), (int)floorf(p->y + MC_EYE), (int)floorf(p->z) & (MC_D - 1)))
    for (int i = 0; i < 45; i++) { const int rx = (i * 73 + 11) % MC_OUT_W, ry = (i * 47 + (int)(g->anim_t * 260.0f)) % (MC_OUT_H - 6); for (int k = 0; k < 6; k++) mc_px(out, rx, ry + k, MC_UI_BLUE); }
  mc_draw_map(g, out);
  for (int i = -4; i <= 4; i++) if (i < -1 || i > 1) { out[(MC_OUT_H / 2) * MC_OUT_W + MC_OUT_W / 2 + i] = MC_UI_WHITE; out[(MC_OUT_H / 2 + i) * MC_OUT_W + MC_OUT_W / 2] = MC_UI_WHITE; }
  const int x0 = (MC_OUT_W - MC_HOT * 20) / 2, y0 = MC_OUT_H - 21;
  for (int i = 0; i < MC_HOT; i++) {
    const int sx0 = x0 + i * 20, sel = (i == p->sel % MC_HOT);
    mc_rect(out, sx0, y0, sx0 + 18, y0 + 18, MC_UI_SLOT);
    const int item = g->hot[i];
    mc_icon(out, gf, item, sx0 + 1, y0 + 1, g->mode == 0 && g->inv[item] == 0);
    for (int k = 0; k < 18; k++) { const uint8_t c = sel ? MC_UI_WHITE : MC_UI_GRAY; mc_px(out, sx0 + k, y0, c); mc_px(out, sx0 + k, y0 + 17, c); mc_px(out, sx0, y0 + k, c); mc_px(out, sx0 + 17, y0 + k, c); }
    if (g->mode == 0 && g->inv[item] > 0) { char t[8]; snprintf(t, sizeof t, "%d", g->inv[item]); mc_text(out, sx0 + 17 - mc_text_w(t, 1), y0 + 11, t, MC_UI_WHITE, 1, 1); }
  }
  if (g->mode == 0) {                                               // hati: 10 x 2 nyawa
    for (int i = 0; i < 10; i++) {
      const int hx = x0 + i * 8, hy = y0 - 9, full = p->hp >= (i + 1) * 2, half = !full && p->hp >= i * 2 + 1;
      for (int r = 0; r < 6; r++) for (int c = 0; c < 7; c++) if (heart[r][c]) mc_px(out, hx + c, hy + r, full ? MC_UI_RED : (half && c < 4 ? MC_UI_RED : MC_UI_DKRED));
    }
  }
  if (g->mode == 0) {                                               // lapar: 10 paha (MC_HUNGER_V1), habis dari kanan
    static const char* const drum[6] = { ".XXX...", "XXXXX..", "XXXXX..", ".XXXb..", "...bb..", "....bb." };
    for (int i = 0; i < 10; i++) {
      const int j = 9 - i, hx = x0 + MC_HOT * 20 - 80 + i * 8, hy = y0 - 9, full = g->food >= (j + 1) * 2, half = !full && g->food >= j * 2 + 1;
      for (int r = 0; r < 6; r++) for (int c = 0; c < 7; c++) {
        const char ch = drum[r][c]; if (ch == '.') continue;
        mc_px(out, hx + c, hy + r, ch == 'b' ? (full || half ? MC_UI_WHITE : MC_UI_GRAY) : (full || (half && c < 3) ? MC_UI_ORANGE : MC_UI_SLOT));
      }
    }
  }
  if (g->mine_need > 0.3f && g->mine_t > 0.0f) {                      // kemajuan gali
    const int bw = 24, bx = MC_OUT_W / 2 - bw / 2, by = MC_OUT_H / 2 + 12, fw = (int)(bw * mc_clampf(g->mine_t / g->mine_need, 0.0f, 1.0f));
    mc_rect(out, bx - 1, by - 1, bx + bw + 1, by + 4, MC_UI_BLACK); mc_rect(out, bx, by, bx + fw, by + 3, MC_UI_YELLOW);
  }
  if (p->air < 9.95f) {                                             // gelembung napas
    const int nb = (int)ceilf(p->air);
    for (int i = 0; i < nb; i++) { const int bx = x0 + MC_HOT * 20 - 6 - i * 8; mc_rect(out, bx, y0 - 17, bx + 5, y0 - 12, MC_UI_BLUE); mc_px(out, bx + 1, y0 - 16, MC_UI_WHITE); }
  }
  if (g->msg_t > 0 && g->msg[0]) mc_text(out, (MC_OUT_W - mc_text_w(g->msg, 1)) / 2, y0 - (g->mode == 0 ? 24 : 16), g->msg, MC_UI_WHITE, 1, 1);
  if (p->dead) {
    for (int y = 0; y < MC_OUT_H; y++) for (int x = 0; x < MC_OUT_W; x++) if (((x + y) & 1) == 0 || (y & 1)) out[y * MC_OUT_W + x] = (uint8_t)((x + y) & 3 ? MC_UI_DKRED : MC_UI_BLACK);
    mc_text(out, (MC_OUT_W - mc_text_w("KAMU MATI", 3)) / 2, 70, "KAMU MATI", MC_UI_WHITE, 3, 1);
    mc_text(out, (MC_OUT_W - mc_text_w("LAHIR KEMBALI...", 1)) / 2, 100, "LAHIR KEMBALI...", MC_UI_LGRAY, 1, 1);
  }
}

static void mc_draw_menu(const mc_game_t* g, const mc_gfx_t* gf, uint8_t* out) {
  if (!g->menu) return;
  static const char* const tabn[3] = { "INVENTARIS", "CRAFTING", "PENGATURAN" };
  static const int tabx[3] = { 22, 100, 172 };
  mc_rect(out, 8, 8, 312, 166, MC_UI_GRAY); mc_rect(out, 9, 9, 311, 165, MC_UI_PANEL);
  for (int i = 0; i < 3 && g->mtab != 3; i++) {
    mc_text(out, tabx[i], 14, tabn[i], g->mtab == i ? MC_UI_WHITE : MC_UI_GRAY, 1, 0);
    if (g->mtab == i) mc_rect(out, tabx[i], 21, tabx[i] + mc_text_w(tabn[i], 1), 23, MC_UI_YELLOW);
  }
  mc_text(out, 244, 14, g->mode ? "KREATIF" : "SURVIVAL", g->mode ? MC_UI_GREEN : MC_UI_ORANGE, 1, 0);
  char t[64];
  const int chest = g->mtab == 3 && g->chest_i >= 0 && g->chest_i < MC_MAXCHEST;
  if (chest) {
    mc_text(out, 22, 14, "AMBIL DARI PETI", g->chest_put ? MC_UI_GRAY : MC_UI_WHITE, 1, 0);
    mc_text(out, 110, 14, "SIMPAN KE PETI", g->chest_put ? MC_UI_WHITE : MC_UI_GRAY, 1, 0);
    mc_rect(out, g->chest_put ? 110 : 22, 21, g->chest_put ? 165 : 81, 23, MC_UI_YELLOW);
  }
  if (g->mtab == 0 || chest) {
    for (int i = 0; i < MC_NITEM; i++) {
      const int cx = 12 + (i % MC_INVCOL) * 25, cy = 27 + (i / MC_INVCOL) * 24, item = mc_items[i];
      const int cnt = chest && !g->chest_put ? g->chest[g->chest_i].n[item] : g->inv[item];
      mc_rect(out, cx, cy, cx + 23, cy + 23, MC_UI_SLOT);
      mc_icon(out, gf, item, cx + 3, cy + 1, (chest || g->mode == 0) && cnt == 0);
      if (chest || g->mode == 0) { snprintf(t, sizeof t, "%d", cnt); mc_text(out, cx + 12 - mc_text_w(t, 1) / 2, cy + 17, t, cnt ? MC_UI_WHITE : MC_UI_GRAY, 1, 0); }
      else mc_text(out, cx + 8, cy + 17, "~", MC_UI_GRAY, 1, 0);
      if (i == g->mcur) {
        for (int k = 0; k < 23; k++) { mc_px(out, cx + k, cy, MC_UI_SEL); mc_px(out, cx + k, cy + 22, MC_UI_SEL); }
        for (int k = 0; k < 23; k++) { mc_px(out, cx, cy + k, MC_UI_SEL); mc_px(out, cx + 22, cy + k, MC_UI_SEL); }
      }
    }
    snprintf(t, sizeof t, "%s", mc_name[mc_items[g->mcur]]);
    mc_text(out, 14, 125, t, MC_UI_SEL, 1, 0);
    if (chest) {
      mc_text(out, 14, 144, "KETUK: PINDAHKAN SEMUA JENIS ITU", MC_UI_GRAY, 1, 0);
      mc_text(out, 14, 151, "KETUK JUDUL ATAS / LOM: AMBIL ATAU SIMPAN", MC_UI_GRAY, 1, 0);
      mc_text(out, 14, 158, "TAHAN LAYAR: TUTUP", MC_UI_GRAY, 1, 0);
    } else {
      snprintf(t, sizeof t, "SLOT %d: %s", g->p.sel % MC_HOT + 1, mc_name[g->hot[g->p.sel % MC_HOT]]);
      mc_text(out, 14, 134, t, MC_UI_LGRAY, 1, 0);
      mc_text(out, 14, 144, "GESER / JOYSTICK: PILIH   KETUK: PASANG DI SLOT", MC_UI_GRAY, 1, 0);
      mc_text(out, 14, 151, "KETUK SLOT DI BAWAH = GANTI SLOT TUJUAN", MC_UI_GRAY, 1, 0);
      mc_text(out, 14, 158, "LOM: TAB BERIKUT   TAHAN LAYAR: TUTUP", MC_UI_GRAY, 1, 0);
    }
  } else if (g->mtab == 1) {
    const int top = g->mcur >= 6 ? g->mcur - 5 : 0;                   // daftar resep bergulir, 6 baris
    for (int n = 0; n < 6 && top + n < MC_NREC; n++) {
      const int i = top + n;
      const mc_recipe_t* rc = &mc_rec[i]; const int cy = 28 + n * 21, can = g->mode == 0 && mc_can_craft(g, i);
      if (i == g->mcur) mc_rect(out, 12, cy - 2, 308, cy + 18, MC_UI_SLOT);
      mc_icon(out, gf, rc->out, 16, cy, !can);
      snprintf(t, sizeof t, "%s X%d", mc_name[rc->out], rc->on);
      mc_text(out, 38, cy + 5, t, can ? MC_UI_WHITE : MC_UI_GRAY, 1, 0);
      if (rc->bn) snprintf(t, sizeof t, "%s X%d + %s X%d%s", mc_name[rc->a], rc->an, mc_name[rc->b], rc->bn, rc->st ? " + TUNGKU" : "");
      else snprintf(t, sizeof t, "%s X%d%s", mc_name[rc->a], rc->an, rc->st ? " + TUNGKU" : "");
      mc_text(out, 130, cy + 5, t, can ? MC_UI_GREEN : MC_UI_GRAY, 1, 0);
      if (i == g->mcur) for (int k = 12; k < 308; k++) { mc_px(out, k, cy - 2, MC_UI_SEL); mc_px(out, k, cy + 17, MC_UI_SEL); }
    }
    snprintf(t, sizeof t, "%d/%d", g->mcur + 1, MC_NREC); mc_text(out, 308 - mc_text_w(t, 1) - 2, 158, t, MC_UI_GRAY, 1, 0);
    mc_text(out, 14, 158, g->mode ? "MODE KREATIF: SEMUA BLOK SUDAH ADA" : (mc_rec[g->mcur].st && !mc_near_furnace(g) ? "BUTUH TUNGKU DI DEKAT (3 BLOK)" : "KETUK: BUAT   GESER ATAS BAWAH: PILIH   KIRI KANAN: TAB"), MC_UI_GRAY, 1, 0);
  } else {
    for (int i = 0; i < MC_NSET; i++) {
      const int cy = 30 + i * 18;
      if (i == g->mcur) { mc_rect(out, 12, cy - 3, 308, cy + 11, MC_UI_SLOT); for (int k = 12; k < 308; k++) { mc_px(out, k, cy - 3, MC_UI_SEL); mc_px(out, k, cy + 10, MC_UI_SEL); } }
      if (i == 0) snprintf(t, sizeof t, "MODE: %s  (KETUK = TUKAR)", g->mode ? "KREATIF" : "SURVIVAL");
      else if (i == 1) snprintf(t, sizeof t, "PILIH DUNIA: %d/%d  (KETUK = GANTI)", g->pick ? g->pick : g->slot, MC_NWORLD);
      else if (i == 2) snprintf(t, sizeof t, "BUKA DUNIA %d%s", g->pick ? g->pick : g->slot, (!g->pick || g->pick == g->slot) ? "  (AKTIF)" : "");
      else if (i == 3) snprintf(t, sizeof t, "%s", g->newconf > 0 ? "KETUK LAGI = HAPUS DUNIA INI, BUAT BARU" : "DUNIA BARU (ACAK)");
      else if (i == 4) snprintf(t, sizeof t, "SIMPAN SEKARANG");
      else snprintf(t, sizeof t, "PERENDER: %s  (KETUK = TUKAR)", mc_tri_on ? "SEGITIGA" : "LAMA");
      mc_text(out, 20, cy, t, i == g->mcur ? MC_UI_WHITE : MC_UI_LGRAY, 1, 0);
    }
    mc_text(out, 14, 158, "DUNIA LAIN DISIMPAN OTOMATIS SAAT PINDAH", MC_UI_GRAY, 1, 0);
  }
}

// ---------- simpan / muat ----------
// MCW3: header, pemain, inventaris, hotbar, titik lahir, blok. Berkas lama (MCW1/MCW2, dunia 64x32x64) tidak dimuat dan tidak disentuh.
#define MC_MAGIC3 0x3357434Du   /* "MCW3" */
// Format berkas: hdr[7] = 27 -> berkas lama (inv[27], tanpa ekor); hdr[7] = MC_FMT2 -> inv[MC_NID] + ekor 16 byte {lapar, 0, 0, 0}.
#define MC_OLD_NBLK 27
#define MC_FMT2 (0x80000000u | (44u << 8) | 29u)                                  // sebelum MC_FARM_V1: inv[44], tanpa peti
#define MC_FMT3 (0x80000000u | ((uint32_t)MC_NID << 8) | (uint32_t)B_COUNT)       // inv[MC_NID] + ekor + peti
// MC_MOBSAVE_V1: ekor tambahan sesudah peti. Bilangan bulat saja (aman untuk -ffast-math). Berkas tanpa ekor ini tetap terbaca.
#define MC_MOBMAGIC 0x31424F4Du   /* "MOB1" */
typedef struct { uint32_t magic; struct { int32_t type, x, y, z, yaw, hp; } m[MC_MAXMOB]; } mc_mobsave_t;   // posisi x256, yaw x1000, hp x16
static int mc_save(const char* path, const mc_game_t* g) {
  char tmp[300]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE* f = fopen(tmp, "wb"); if (!f) return -1;
  const uint32_t hdr[8] = { MC_MAGIC3, MC_W, MC_D, MC_H, g->w.seed, (uint32_t)sizeof(mc_player_t), (uint32_t)g->mode, MC_FMT3 };
  const float sp[3] = { g->spx, g->spy, g->spz }, tail[4] = { g->food, (float)g->armor, (float)g->bow, 0 };
  mc_mobsave_t ms; memset(&ms, 0, sizeof ms); ms.magic = MC_MOBMAGIC;
  for (int i = 0; i < MC_MAXMOB; i++) { const mc_mob_t* m = &g->mob[i]; if (!m->type) continue;
    ms.m[i].type = m->type; ms.m[i].x = (int32_t)(m->x * 256.0f); ms.m[i].y = (int32_t)(m->y * 256.0f); ms.m[i].z = (int32_t)(m->z * 256.0f);
    ms.m[i].yaw = (int32_t)(m->yaw * 1000.0f); ms.m[i].hp = (int32_t)(m->hp * 16.0f); }
  int ok = fwrite(hdr, sizeof hdr, 1, f) == 1 && fwrite(&g->p, sizeof g->p, 1, f) == 1 && fwrite(g->inv, sizeof g->inv, 1, f) == 1 &&
           fwrite(g->hot, sizeof g->hot, 1, f) == 1 && fwrite(sp, sizeof sp, 1, f) == 1 && fwrite(g->w.b, sizeof g->w.b, 1, f) == 1 &&
           fwrite(tail, sizeof tail, 1, f) == 1 && fwrite(g->chest, sizeof g->chest, 1, f) == 1 &&
           fwrite(&ms, sizeof ms, 1, f) == 1;
  ok = (fclose(f) == 0) && ok;
  if (!ok) { remove(tmp); return -1; }
  return rename(tmp, path) == 0 ? 0 : -1;
}
// 0 = dimuat, -1 = tidak ada / rusak (g tidak disentuh)
static int mc_load(const char* path, mc_game_t* g) {
  memset(mc_chs, 0, sizeof mc_chs);
  FILE* f = fopen(path, "rb"); if (!f) return -1;
  uint32_t hdr[8];
  int ok = fread(hdr, sizeof hdr, 1, f) == 1 && hdr[0] == MC_MAGIC3 && hdr[1] == MC_W && hdr[2] == MC_D && hdr[3] == MC_H &&
           hdr[5] == sizeof(mc_player_t) && hdr[6] <= 1 && (hdr[7] == MC_OLD_NBLK || hdr[7] == MC_FMT2 || hdr[7] == MC_FMT3);
  const int v3 = ok && hdr[7] == MC_FMT3, cur = v3 || (ok && hdr[7] == MC_FMT2);
  const int ninv = v3 ? MC_NID : (cur ? 44 : MC_OLD_NBLK);
  int has_mobs = 0;
  if (ok) {
    const long expect = (long)(sizeof hdr + sizeof(mc_player_t) + (size_t)ninv * sizeof(uint16_t) + sizeof g->hot + 3 * sizeof(float) + sizeof g->w.b +
                               (cur ? 4 * sizeof(float) : 0) + (v3 ? sizeof g->chest : 0));
    fseek(f, 0, SEEK_END); const long len = ftell(f); has_mobs = v3 && len == expect + (long)sizeof(mc_mobsave_t); ok = len == expect || has_mobs; fseek(f, (long)sizeof hdr, SEEK_SET);
  }
  if (!ok) { fclose(f); return -1; }
  mc_player_t pp; float sp[3], tail[4] = { 20.0f, 0, 0, 0 }; uint16_t inv[MC_NID]; uint8_t hot[MC_HOT];
  static mc_chest_t chest[MC_MAXCHEST];
  memset(inv, 0, sizeof inv); memset(chest, 0, sizeof chest);
  ok = fread(&pp, sizeof pp, 1, f) == 1 && fread(inv, sizeof(uint16_t), (size_t)ninv, f) == (size_t)ninv && fread(hot, sizeof hot, 1, f) == 1 &&
       fread(sp, sizeof sp, 1, f) == 1 && fread(g->w.b, sizeof g->w.b, 1, f) == 1 && (!cur || fread(tail, sizeof tail, 1, f) == 1) &&
       (!v3 || fread(chest, sizeof chest, 1, f) == 1);
  mc_mobsave_t ms; memset(&ms, 0, sizeof ms);
  if (ok && has_mobs) ok = fread(&ms, sizeof ms, 1, f) == 1 && ms.magic == MC_MOBMAGIC;
  fclose(f);
  if (!ok) return -1;
  if (hdr[7] == MC_FMT2) {                       // id item lama mulai di 29; blok baru menggesernya ke B_COUNT
    for (int i = 43; i >= 29; i--) { inv[i + B_COUNT - 29] = inv[i]; inv[i] = 0; }
    for (int i = 0; i < MC_HOT; i++) if (hot[i] >= 29 && hot[i] < 44) hot[i] = (uint8_t)(hot[i] + B_COUNT - 29);
  }
  for (int i = 0; i < MC_MAXCHEST; i++) for (int k = 0; k < MC_NID; k++) if (chest[i].n[k] > 999) chest[i].n[k] = 999;
  memcpy(g->chest, chest, sizeof chest);
  if (!(pp.tod >= 0.0f && pp.tod < 1.0f)) pp.tod = 0.2f;          // tahan terhadap file rusak
  if (!(pp.hp > 0.0f && pp.hp <= 20.0f)) pp.hp = 20.0f;
  if (!(tail[0] >= 0.0f && tail[0] <= 20.0f)) tail[0] = 20.0f;
  pp.dead = 0; pp.hurt = 0; pp.dead_t = 0;
  for (int i = 0; i < MC_HOT; i++) if (hot[i] == 0 || hot[i] >= MC_NID) hot[i] = mc_hot_default[i];
  for (int i = 0; i < MC_NID; i++) if (inv[i] > 999) inv[i] = 999;
  memcpy(g->inv, inv, sizeof inv); memcpy(g->hot, hot, sizeof hot);
  g->w.seed = hdr[4]; g->p = pp; g->mode = (int)hdr[6]; g->spx = sp[0]; g->spy = sp[1]; g->spz = sp[2];
  g->armor = tail[1] >= 1.5f ? 2 : (tail[1] >= 0.5f ? 1 : 0); g->bow = tail[2] >= 0.5f;
  g->food = tail[0]; g->hunger_t = 0; g->starve_t = 0;
  mc_rebuild_aux(&g->w);
  mc_game_reset_state(g);
  memset(g->mob, 0, sizeof g->mob);
  for (int i = 0; i < MC_MAXMOB; i++) { const int t = ms.m[i].type; const int32_t x = ms.m[i].x, y = ms.m[i].y, z = ms.m[i].z, hp = ms.m[i].hp;
    if (t <= MOB_NONE || t > MOB_SKELETON || x < 0 || x >= MC_W * 256 || y < 0 || y >= MC_H * 256 || z < 0 || z >= MC_D * 256 || hp <= 0 || hp > 20 * 16) continue;
    mc_mob_t* m = &g->mob[i]; m->type = (uint8_t)t; m->x = x / 256.0f; m->y = y / 256.0f; m->z = z / 256.0f;
    m->yaw = ms.m[i].yaw / 1000.0f; m->hp = hp / 16.0f; m->wyaw = 9999.0f; m->wt = 1.0f; }
  if (pp.sel < 0 || pp.sel >= MC_HOT) g->p.sel = 0;
  return 0;
}

// satu frame lengkap: dunia + mob + HUD + menu
static void mc_frame(const mc_game_t* g, const mc_gfx_t* gf, uint8_t* out, int scale, int hit_ok, const int* hit) {
  mc_render(g, gf, out, scale, hit_ok ? hit[0] : 0, hit_ok ? hit[1] : -1, hit_ok ? hit[2] : 0);
  mc_draw_hud(g, gf, out);
  mc_draw_menu(g, gf, out);
}

// MC_GPU_V1 (mode AGPU): dunia digambar 480x320; HUD + menu tetap 320x200 lalu ditempel diperbesar.
// mc_hud_hd_begin() -> (boleh tulis teks tambahan ke hud) -> mc_hud_hd_end(). MC_HUD_KEY = piksel tembus.
#define MC_HUD_KEY 255
// MC_GPU_V2: ukuran render mode AGPU, diperbesar ke 480x320 (piksel 31% lebih sedikit). mc.c menukarnya lewat /tmp/mc_full.
#define MC_GPU_W 400
#define MC_GPU_H 264
static int mc_gpu_full;                       // 1 = render 480x320 asli (pembanding)
static int mc_gpu_turbo;                      // MC_TURBO_V1: 1 = render 320x214 (FPS lebih tinggi, sedikit lebih kasar)
static void mc_frame_hd(const mc_game_t* g, const mc_gfx_t* gf, uint8_t* hd, uint8_t* hud, int hit_ok, const int* hit) {
  const int hx = hit_ok ? hit[0] : 0, hy = hit_ok ? hit[1] : -1, hz = hit_ok ? hit[2] : 0;
  static uint8_t lo[MC_GPU_W * MC_GPU_H];
  const int lw = mc_gpu_turbo ? 320 : MC_GPU_W, lh = mc_gpu_turbo ? 214 : MC_GPU_H;
  mc_rw = mc_gpu_full ? MC_HD_W : lw; mc_rh = mc_gpu_full ? MC_HD_H : lh;
  const int ok = mc_tri_on && mc_render_tri(g, gf, mc_gpu_full ? hd : lo, hx, hy, hz);
  mc_rw = MC_OUT_W; mc_rh = MC_OUT_H;
  if (ok && !mc_gpu_full) {                    // perbesar 400x264 -> 480x320 (tetangga terdekat, warna palet tidak dicampur)
    static uint16_t mx[MC_HD_W];
    static int mxw;
    if (mxw != lw) { mxw = lw; for (int x = 0; x < MC_HD_W; x++) mx[x] = (uint16_t)(x * lw / MC_HD_W); }
    int last = -1;
    for (int y = 0; y < MC_HD_H; y++) {
      const int sy = y * lh / MC_HD_H; uint8_t* d = hd + y * MC_HD_W;
      if (sy == last) { memcpy(d, d - MC_HD_W, MC_HD_W); continue; }
      const uint8_t* s = lo + sy * lw; last = sy;
      for (int x = 0; x < MC_HD_W; x++) d[x] = s[mx[x]];
    }
  }
  if (!ok) {                                   // perender lama: gambar 320x200 lalu perbesar
    mc_render(g, gf, hud, 1, hx, hy, hz);
    for (int y = 0; y < MC_HD_H; y++) for (int x = 0; x < MC_HD_W; x++) hd[y * MC_HD_W + x] = hud[(y * MC_OUT_H / MC_HD_H) * MC_OUT_W + x * MC_OUT_W / MC_HD_W];
  }
  memset(hud, MC_HUD_KEY, MC_OUT_W * MC_OUT_H);
  mc_draw_hud(g, gf, hud);
  mc_draw_menu(g, gf, hud);
}
static void mc_hud_hd_end(uint8_t* hd, const uint8_t* hud) {
  for (int y = 0; y < MC_HD_H; y++) {
    const uint8_t* s = hud + (y * MC_OUT_H / MC_HD_H) * MC_OUT_W; uint8_t* d = hd + y * MC_HD_W;
    for (int x = 0; x < MC_HD_W; x += 24) {                     // MC_HUD_SKIP_V1: 24 piksel HD = 16 piksel HUD
      uint64_t a_, b_; const uint8_t* h = s + x * MC_OUT_W / MC_HD_W; memcpy(&a_, h, 8); memcpy(&b_, h + 8, 8);
      if ((a_ & b_) == ~(uint64_t)0) continue;
      for (int k = x; k < x + 24; k++) { const uint8_t c = s[k * MC_OUT_W / MC_HD_W]; if (c != MC_HUD_KEY) d[k] = c; }
    }
  }
}
