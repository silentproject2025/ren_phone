// mc_pc.c -- tes logika dan renderer mc_core.h di PC (tanpa SPI). Jalankan: ./run.sh
// Menulis PPM contoh ke folder out/ dan mencetak PASS/FAIL tiap pemeriksaan.
#define _GNU_SOURCE
#include <time.h>
#include <stdlib.h>
#include "../mc_core.h"

static int fails;
#define CHECK(c, ...) do { if (c) printf("PASS  "); else { printf("FAIL  "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static mc_world_t W, W2; static mc_player_t P; static mc_gfx_t G; static uint8_t fb[MC_OUT_W * MC_OUT_H];

static void dump(const char* name) {
  char path[200]; snprintf(path, sizeof path, "out/%s.ppm", name);
  FILE* f = fopen(path, "wb"); fprintf(f, "P6\n%d %d\n255\n", MC_OUT_W, MC_OUT_H);
  for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) fwrite(G.pal_rgb[fb[i]], 3, 1, f);
  fclose(f);
}
static void view(const char* name, float x, float y, float z, float yaw, float pitch, int scale) {
  mc_player_t q = P; q.x = x; q.y = y; q.z = z; q.yaw = yaw; q.pitch = pitch;
  int h[3], pr[3]; const int has = mc_pick(&W, &q, h, pr);
  mc_render(&W, &G, &q, fb, scale, has ? h[0] : 0, has ? h[1] : -1, has ? h[2] : 0);
  dump(name);
}

int main(void) {
  if (system("mkdir -p out")) return 2;
  mc_gfx_init(&G);

  // 1. dunia
  mc_world_gen(&W, 1); mc_world_gen(&W2, 1);
  CHECK(memcmp(W.b, W2.b, sizeof W.b) == 0, "pembuatan dunia deterministik untuk seed sama");
  mc_world_gen(&W2, 2);
  CHECK(memcmp(W.b, W2.b, sizeof W.b) != 0, "seed beda -> dunia beda");
  long cnt[B_COUNT] = {0};
  for (int i = 0; i < MC_W * MC_D * MC_H; i++) cnt[W.b[i]]++;
  printf("      blok: grass=%ld dirt=%ld stone=%ld sand=%ld log=%ld leaves=%ld bedrock=%ld\n", cnt[B_GRASS], cnt[B_DIRT], cnt[B_STONE], cnt[B_SAND], cnt[B_LOG], cnt[B_LEAVES], cnt[B_BEDROCK]);
  CHECK(cnt[B_GRASS] > 500 && cnt[B_STONE] > 5000 && cnt[B_LOG] > 10 && cnt[B_LEAVES] > 50 && cnt[B_BEDROCK] == MC_W * MC_D, "komposisi dunia masuk akal (ada rumput, batu, pohon, bedrock penuh)");
  int bad = 0; for (int z = 0; z < MC_D; z++) for (int x = 0; x < MC_W; x++) if (W.b[MC_IDX(x, MC_H - 1, z)]) bad++;
  CHECK(bad == 0, "lapisan paling atas kosong (pohon tidak keluar dunia)");

  // 2. fisika: jatuh lalu berdiri
  mc_spawn(&W, &P); P.y += 6;
  mc_input_t in; memset(&in, 0, sizeof in);
  for (int i = 0; i < 120; i++) mc_update(&W, &P, &in, 1.0f / 30);
  const int gy = mc_ground(&W, (int)P.x, (int)P.z);
  CHECK(P.ground && fabsf(P.y - gy) < 0.15f && !mc_box_hit(&W, P.x, P.y, P.z), "jatuh dari 6 blok lalu berdiri di tanah (y=%.2f, tanah=%d)", P.y, gy);

  // 3. jalan + lompat 8 detik: tidak pernah masuk ke dalam blok, posisi bergerak
  float x0 = P.x, z0 = P.z; int inside = 0, wrapped = 0;
  for (int i = 0; i < 240; i++) {
    in.fwd = 1; in.jump = (i % 40) == 0; in.turn = (i % 90) < 20 ? 1 : 0; in.sprint = i > 120;
    mc_update(&W, &P, &in, 1.0f / 30);
    if (mc_box_hit(&W, P.x, P.y, P.z)) inside++;
  }
  CHECK(inside == 0, "8 dtk jalan+lompat+lari: 0 frame di dalam blok");
  CHECK(fabsf(P.x - x0) + fabsf(P.z - z0) > 3.0f, "pemain benar-benar berpindah (%.1f, %.1f)", P.x - x0, P.z - z0);
  { mc_player_t q; mc_spawn(&W, &q); q.x = 0.5f; q.z = 0.5f; q.y = (float)mc_ground(&W, 0, 0); q.yaw = -1.5707963f;   // hadap -X
    mc_input_t w2; memset(&w2, 0, sizeof w2); w2.fwd = 1; w2.jump = 1;
    for (int i = 0; i < 90; i++) { mc_update(&W, &q, &w2, 1.0f / 30); if (q.x > 32) wrapped = 1; }
    CHECK(wrapped && q.x >= 0 && q.x < MC_W && q.y > -1, "dunia menyambung: jalan melewati x=0 muncul di sisi lain (x=%.1f)", q.x); }

  // 4. pilih / hancurkan / taruh blok
  mc_spawn(&W, &P); mc_update(&W, &P, &(mc_input_t){0}, 0.03f);
  P.y = (float)mc_ground(&W, (int)P.x, (int)P.z); P.pitch = -0.6f; P.yaw = 0.3f; P.cool = 0;
  int h[3], pr[3];
  CHECK(mc_pick(&W, &P, h, pr), "mc_pick kena tanah saat menunduk (blok %d,%d,%d)", h[0], h[1], h[2]);
  const uint8_t was = W.b[MC_IDX(h[0], h[1], h[2])];
  memset(&in, 0, sizeof in); in.brk = 1;
  mc_update(&W, &P, &in, 0.01f);
  CHECK(was != B_AIR && W.b[MC_IDX(h[0], h[1], h[2])] == B_AIR, "FIRE menghancurkan blok yang disorot (tadinya %d)", was);
  in.brk = 0; in.place = 1; P.cool = 0; P.sel = 1;
  const int hy = h[1];
  mc_update(&W, &P, &in, 0.01f);
  CHECK(W.b[MC_IDX(h[0], hy, h[2])] == mc_hotbar[1], "USE menaruh blok hotbar #2 di lubang tadi (%d)", W.b[MC_IDX(h[0], hy, h[2])]);
  P.cool = 0; P.pitch = -1.45f; { int h2[3], p2[3]; mc_pick(&W, &P, h2, p2);
    const float yb = P.y;
    mc_update(&W, &P, &in, 0.01f);
    CHECK(!mc_box_hit(&W, P.x, P.y, P.z) && P.y >= yb && P.y <= yb + 1.001f, "menaruh blok di kaki: badan tidak pernah masuk ke dalam blok, paling naik 1 blok (y %.2f -> %.2f)", yb, P.y); }
  { mc_player_t q = P; q.pitch = 0; q.y = 0; /* menunduk ke bedrock */ q.x = 10.5f; q.z = 10.5f; q.y = 1.0f - MC_EYE + 0.0f; q.pitch = -1.45f; q.cool = 0;
    if (mc_pick(&W, &q, h, pr)) { mc_input_t b2; memset(&b2, 0, sizeof b2); b2.brk = 1;
      const int isb = W.b[MC_IDX(h[0], h[1], h[2])] == B_BEDROCK; mc_update(&W, &q, &b2, 0.01f);
      if (isb) CHECK(W.b[MC_IDX(h[0], h[1], h[2])] == B_BEDROCK, "bedrock tidak bisa dihancurkan"); } }

  // 5. simpan / muat
  { mc_save("out/test.sav", &W, &P);
    mc_world_t* L = malloc(sizeof *L); mc_player_t LP;
    const int r = mc_load("out/test.sav", L, &LP);
    CHECK(r == 0 && memcmp(L->b, W.b, sizeof W.b) == 0 && LP.x == P.x && LP.yaw == P.yaw, "simpan lalu muat mengembalikan dunia dan pemain persis");
    CHECK(mc_load("out/tidak_ada.sav", L, &LP) != 0, "muat file yang tidak ada -> gagal bersih");
    free(L); }

  // 6. renderer
  mc_world_gen(&W, 1); mc_spawn(&W, &P);
  const float sx = 32.5f, sz = 32.5f, sy = (float)mc_ground(&W, 32, 32);
  view("v0_yaw0", sx, sy, sz, 0.0f, -0.15f, 1);
  uint32_t sum0 = 0; for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) sum0 = sum0 * 31 + fb[i];
  view("v0_yaw0", sx, sy, sz, 0.0f, -0.15f, 1);
  uint32_t sum1 = 0; for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) sum1 = sum1 * 31 + fb[i];
  CHECK(sum0 == sum1, "render deterministik");
  view("v1_yaw1p5", sx, sy, sz, 1.5f, -0.15f, 1);
  view("v2_yaw3", sx, sy, sz, 3.0f, -0.15f, 1);
  view("v3_yaw4p5", sx, sy, sz, 4.5f, -0.15f, 1);
  view("v4_down", sx, sy, sz, 0.6f, -0.7f, 1);
  view("v5_up", sx, sy, sz, 0.6f, 0.6f, 1);
  view("v6_scale2", sx, sy, sz, 0.0f, -0.15f, 2);
  view("v6_scale4", sx, sy, sz, 0.0f, -0.15f, 4);
  { // scale 4: tiap blok 4x4 piksel (di luar HUD) seragam
    mc_player_t q = P; q.x = sx; q.z = sz; q.y = sy; q.pitch = -0.1f; mc_render(&W, &G, &q, fb, 4, 0, -1, 0);
    int bad = 0; for (int y = 0; y < 150; y += 4) for (int x = 0; x < 316; x += 4) { if (abs(x - 160) < 12 && abs(y - 100) < 12) continue; const uint8_t c = fb[y * MC_OUT_W + x]; for (int k = 0; k < 4; k++) for (int j = 0; j < 4; j++) if (fb[(y + k) * MC_OUT_W + x + j] != c) bad++; }
    CHECK(bad == 0, "scale 4: blok 4x4 piksel seragam"); }
  view("v7_high", sx, sy + 14, sz, 2.0f, -0.35f, 1);
  { int sky = 0, ground = 0; view("v5_up", sx, sy + 14, sz, 0.6f, 0.6f, 1);
    for (int i = 0; i < MC_OUT_W * 60; i++) if (fb[i] >= MC_SKY0 && fb[i] < MC_SKY0 + MC_NSKY) sky++;
    view("v4_down", sx, sy, sz, 0.6f, -0.7f, 1);
    for (int i = 0; i < MC_OUT_W * 60; i++) if (fb[i] < MC_SKY0) ground++;
    CHECK(sky > 9000 && ground > 9000, "menengadah = langit, menunduk = tanah (langit %d/19200, tanah %d/19200)", sky, ground); }

  // 6b. TIDAK BISA TERPERANGKAP + naik otomatis + sub-langkah
  { static mc_world_t F;                                       // dunia datar: batu sampai y=9, rumput y=10 (tanah = 11)
    memset(&F, 0, sizeof F);
    for (int z = 0; z < MC_D; z++) for (int x = 0; x < MC_W; x++) { F.b[MC_IDX(x, 0, z)] = B_BEDROCK; for (int y = 1; y <= 9; y++) F.b[MC_IDX(x, y, z)] = B_STONE; F.b[MC_IDX(x, 10, z)] = B_GRASS; }
    mc_input_t q0; memset(&q0, 0, sizeof q0);

    // lubang 1x1 sedalam 4 blok: tidak bisa keluar hanya dengan lompat
    for (int y = 7; y <= 10; y++) F.b[MC_IDX(20, y, 20)] = B_AIR;
    { mc_player_t q; mc_spawn(&F, &q); q.x = 20.5f; q.z = 20.5f; q.y = 7.0f; q.pitch = 0;
      mc_input_t a = q0; a.jump = 1; a.fwd = 1; float maxy = 0;
      for (int i = 0; i < 180; i++) { mc_update(&F, &q, &a, 1.0f / 30); if (q.y > maxy) maxy = q.y; }
      CHECK(maxy < 9.0f, "lubang 4 blok: lompat saja tidak cukup (tertinggi y=%.2f, tepi di 11) = keadaan terperangkap", maxy);
      // jalan keluar 1: lompat + taruh blok di bawah (menara klasik)
      q.pitch = -1.45f; q.sel = 1; a = q0; a.jump = 1; a.place = 1; int t_out = -1;
      for (int i = 0; i < 300; i++) { mc_update(&F, &q, &a, 1.0f / 30); if (q.y >= 10.99f) { t_out = i; break; } }
      CHECK(t_out >= 0, "keluar dari lubang: lompat + taruh blok di bawah, naik ke tepi dalam %.1f dtk (y=%.2f)", t_out / 30.0f, q.y);
      CHECK(!mc_box_hit(&F, q.x, q.y, q.z), "...dan badan tidak pernah tersangkut di dalam blok"); }
    for (int y = 7; y <= 10; y++) F.b[MC_IDX(20, y, 20)] = B_AIR;      // gali ulang lubang (tadi sudah terisi menara)
    { mc_player_t q; mc_spawn(&F, &q); q.x = 20.5f; q.z = 20.5f; q.y = 7.0f; q.pitch = -1.45f; q.sel = 1;
      mc_input_t a = q0; a.place = 1; int t_out = -1;
      for (int i = 0; i < 300; i++) { mc_update(&F, &q, &a, 1.0f / 30); if (q.y >= 10.99f) { t_out = i; break; } }
      CHECK(t_out >= 0 && t_out < 60, "keluar dari lubang: cukup menunduk + taruh blok (tanpa lompat), %.1f dtk", t_out / 30.0f); }
    // terkurung batu sendiri di semua sisi (termasuk atas): harus bisa dihancurkan keluar
    { for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) for (int dy = 0; dy <= 3; dy++) F.b[MC_IDX(40 + dx, 11 + dy, 40 + dz)] = B_STONE;
      for (int dy = 0; dy < 2; dy++) F.b[MC_IDX(40, 11 + dy, 40)] = B_AIR;
      mc_player_t q; mc_spawn(&F, &q); q.x = 40.5f; q.z = 40.5f; q.y = 11.0f; q.yaw = 1.5707963f;       // hadap +X
      mc_input_t a = q0; a.brk = 1; a.fwd = 1; int out = 0;
      for (int i = 0; i < 360 && !out; i++) { q.pitch = (i / 15) % 2 ? -0.45f : 0.0f; mc_update(&F, &q, &a, 1.0f / 30); if (q.x > 43.0f) out = 1; }
      CHECK(out, "terkurung batu di semua sisi: bisa menghancurkan jalan keluar (x=%.1f)", q.x); }

    // naik 1 blok otomatis, dinding 2 blok tidak
    for (int z = 5; z <= 9; z++) for (int x = 25; x < 40; x++) F.b[MC_IDX(x, 11, z)] = B_STONE;
    for (int z = 14; z <= 18; z++) for (int x = 25; x < 40; x++) { F.b[MC_IDX(x, 11, z)] = B_STONE; F.b[MC_IDX(x, 12, z)] = B_STONE; }
    { mc_player_t q; mc_spawn(&F, &q); q.x = 22.5f; q.z = 7.5f; q.y = 11.0f; q.yaw = 1.5707963f; mc_input_t a = q0; a.fwd = 1;
      float cammin = 0;
      for (int i = 0; i < 90; i++) { mc_update(&F, &q, &a, 1.0f / 30); if (q.camoff < cammin) cammin = q.camoff; }
      CHECK(q.x > 27.0f && fabsf(q.y - 12.0f) < 0.05f, "jalan menabrak tangga 1 blok: naik sendiri tanpa lompat (x=%.1f y=%.2f)", q.x, q.y);
      CHECK(cammin < -0.5f && q.camoff > -0.05f, "kamera naik mulus (offset terendah %.2f, akhir %.3f)", cammin, q.camoff); }
    { mc_player_t q; mc_spawn(&F, &q); q.x = 22.5f; q.z = 16.5f; q.y = 11.0f; q.yaw = 1.5707963f; mc_input_t a = q0; a.fwd = 1;
      for (int i = 0; i < 90; i++) mc_update(&F, &q, &a, 1.0f / 30);
      CHECK(q.x < 25.0f && fabsf(q.y - 11.0f) < 0.05f, "dinding 2 blok: tidak bisa dinaiki otomatis (x=%.2f)", q.x); }

    // jatuh dari tinggi dengan dt besar (0,1 dtk) ke lantai setipis 1 blok: tidak menembus
    { static mc_world_t T; memset(&T, 0, sizeof T);
      for (int z = 0; z < MC_D; z++) for (int x = 0; x < MC_W; x++) T.b[MC_IDX(x, 10, z)] = B_STONE;
      mc_player_t q; mc_spawn(&T, &q); q.x = 30.5f; q.z = 30.5f; q.y = 29.0f; q.pitch = 0;
      for (int i = 0; i < 60; i++) mc_update(&T, &q, &q0, 0.1f);
      CHECK(q.y > 10.99f && q.y < 11.2f && q.ground, "jatuh 18 blok dengan dt 0,1 dtk tidak menembus lantai 1 blok (y=%.2f)", q.y); }

    // air: berenang, keluar kolam ke tepi
    for (int z = 30; z <= 34; z++) for (int x = 20; x <= 24; x++) for (int y = 8; y <= 10; y++) F.b[MC_IDX(x, y, z)] = B_WATER;
    { mc_player_t q; mc_spawn(&F, &q); q.x = 22.5f; q.z = 32.5f; q.y = 16.0f; q.pitch = 0;
      for (int i = 0; i < 150; i++) mc_update(&F, &q, &q0, 1.0f / 30);
      CHECK(q.swim && q.y > 7.9f && q.y < 9.2f, "jatuh ke kolam: tenggelam pelan lalu duduk di dasar (y=%.2f, swim=%d)", q.y, q.swim);
      mc_input_t a = q0; a.jump = 1; float maxy = 0;
      for (int i = 0; i < 60; i++) { mc_update(&F, &q, &a, 1.0f / 30); if (q.y > maxy) maxy = q.y; }
      CHECK(maxy > 9.8f, "tahan lompat di air = berenang ke permukaan (y tertinggi %.2f, permukaan 11)", maxy);
      q.yaw = 1.5707963f; a.fwd = 1;
      for (int i = 0; i < 150; i++) mc_update(&F, &q, &a, 1.0f / 30);
      CHECK(q.x > 25.5f && !q.swim && q.y > 10.9f, "berenang ke tepi lalu naik ke daratan (x=%.1f y=%.2f)", q.x, q.y);
      // dasar kolam bisa dihancurkan dan air bisa ditimpa blok
      mc_player_t r; mc_spawn(&F, &r); r.x = 22.5f; r.z = 32.5f; r.y = 11.0f; r.pitch = -1.45f; r.sel = 1; r.cool = 0;
      mc_input_t b = q0; b.place = 1; mc_update(&F, &r, &b, 0.01f);
      int stone_in_pond = 0; for (int z = 30; z <= 34; z++) for (int x = 20; x <= 24; x++) for (int y = 8; y <= 10; y++) stone_in_pond += F.b[MC_IDX(x, y, z)] == B_STONE;
      CHECK(stone_in_pond == 1, "bisa menaruh blok menimpa air (tepat 1 blok batu di kolam)"); }
  }

  // 6c. dunia asli: ada air, spawn selalu di darat
  { long nw = 0; for (int i = 0; i < MC_W * MC_D * MC_H; i++) nw += W.b[i] == B_WATER;
    int ok = 1;
    for (uint32_t sd = 1; sd <= 30; sd++) { static mc_world_t S; mc_world_gen(&S, sd); mc_player_t q; mc_spawn(&S, &q);
      if (mc_box_hit(&S, q.x, q.y, q.z) || mc_is_water(&S, (int)q.x, (int)q.y, (int)q.z) || q.y < MC_SEA + 1) ok = 0; }
    CHECK(nw > 100, "seed 1 punya air (%ld blok)", nw);
    CHECK(ok, "spawn di darat (bukan air, bukan dalam blok) untuk seed 1..30"); }

  // 6d. geser-lihat diperhalus, simpanan lama (MCW1) tetap terbaca, hotbar 9 slot
  { mc_player_t q; mc_spawn(&W, &q); mc_input_t a; memset(&a, 0, sizeof a); a.look_dx = 0.5f;
    mc_update(&W, &q, &a, 1.0f / 30); const float y1 = q.yaw; a.look_dx = 0;
    for (int i = 0; i < 30; i++) mc_update(&W, &q, &a, 1.0f / 30);
    CHECK(y1 > 0.1f && y1 < 0.45f && fabsf(q.yaw - 0.5f) < 0.01f, "geser-lihat 0,5 rad: frame 1 = %.2f (halus), lalu tepat 0,5 (%.3f)", y1, q.yaw); }
  { mc_player_v1_t o; memset(&o, 0, sizeof o); o.x = 12.5f; o.y = 14.0f; o.z = 9.5f; o.yaw = 1.0f; o.sel = 3;
    static mc_world_t L1; mc_world_gen(&L1, 7);
    FILE* f = fopen("out/lama.sav", "wb"); const uint32_t hdr[5] = { MC_MAGIC1, MC_W, MC_D, MC_H, 7 };
    fwrite(hdr, sizeof hdr, 1, f); fwrite(&o, sizeof o, 1, f); fwrite(L1.b, sizeof L1.b, 1, f); fclose(f);
    static mc_world_t L2; mc_player_t lp; const int r = mc_load("out/lama.sav", &L2, &lp);
    CHECK(r == 0 && lp.x == 12.5f && lp.sel == 3 && lp.yaw == 1.0f && lp.tod == 0.2f && memcmp(L1.b, L2.b, sizeof L1.b) == 0, "simpanan format lama (MCW1) tetap termuat"); }
  CHECK(mc_hotbar[0] == B_DIRT && mc_hotbar[1] == B_STONE && mc_hotbar[2] == B_SAND && mc_hotbar[3] == B_LOG && mc_hotbar[4] == B_PLANKS && mc_hotbar[5] == B_BRICK,
        "6 slot pertama hotbar sama seperti dulu (tombol HP tidak bergeser)");

  // 6e. siang-malam: palet berubah, tapi hanya saat senja / fajar
  { mc_gfx_t* g2 = malloc(sizeof *g2); mc_gfx_init(g2);
    mc_gfx_light(g2, 0.25f); const int day = g2->pal_rgb[MC_SKY0 + 5][0] + g2->pal_rgb[MC_SKY0 + 5][1] + g2->pal_rgb[MC_SKY0 + 5][2];
    mc_gfx_light(g2, 0.75f); const int night = g2->pal_rgb[MC_SKY0 + 5][0] + g2->pal_rgb[MC_SKY0 + 5][1] + g2->pal_rgb[MC_SKY0 + 5][2];
    CHECK(day > 400 && night < 120, "langit siang terang (%d), malam gelap (%d)", day, night);
    int ch_all = 0, ch_mid = 0, ch_night = 0, last = g2->pal_key;
    for (int i = 0; i <= 10000; i++) { const float tod = i / 10000.0f * 0.9999f; mc_gfx_light(g2, tod);
      if (g2->pal_key != last) { ch_all++; if (tod > 0.1f && tod < 0.4f) ch_mid++; if (tod > 0.6f && tod < 0.9f) ch_night++; last = g2->pal_key; } }
    CHECK(ch_mid == 0 && ch_night == 0, "palet TIDAK berubah di tengah hari / tengah malam (supaya link SPI tidak kebanjiran frame penuh)");
    printf("      palet berubah %d kali dalam sehari (%d dtk) = rata-rata tiap %.1f dtk saat senja/fajar\n", ch_all, (int)MC_DAYLEN, MC_DAYLEN / ch_all);
    // gambar contoh: siang, senja, malam
    mc_world_gen(&W, 1); mc_player_t q; mc_spawn(&W, &q);
    const float tods[4] = { 0.20f, 0.50f, 0.75f, 0.01f }; const char* nm[4] = { "d_siang", "d_senja", "d_malam", "d_fajar" };
    for (int i = 0; i < 4; i++) { q.tod = tods[i]; q.yaw = 2.4f; q.pitch = 0.05f; mc_gfx_light(&G, q.tod); mc_render(&W, &G, &q, fb, 1, 0, -1, 0); dump(nm[i]); }
    free(g2); mc_gfx_light(&G, 0.2f); }
  // gambar contoh: danau dari tepi, dan di bawah air
  { mc_world_gen(&W, 1); int bx = -1, bz = -1, bh = 0;
    for (int z = 0; z < MC_D && bx < 0; z++) for (int x = 0; x < MC_W; x++) { int nwc = 0; for (int dz = -6; dz <= 6; dz++) for (int dx = -6; dx <= 6; dx++) nwc += mc_is_water(&W, x + dx, MC_SEA, z + dz);
      if (nwc > 120 && !mc_is_water(&W, x, MC_SEA, z) && mc_ground(&W, x, z) > MC_SEA) { bx = x; bz = z; bh = mc_ground(&W, x, z); break; } }
    if (bx >= 0) { mc_player_t q; mc_spawn(&W, &q); q.x = bx + 0.5f; q.z = bz + 0.5f; q.y = (float)bh; q.tod = 0.2f; mc_gfx_light(&G, q.tod);
      for (int k = 0; k < 8; k++) { q.yaw = k * 0.785f; q.pitch = -0.2f; int cnt = 0; mc_render(&W, &G, &q, fb, 1, 0, -1, 0);
        for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) if (fb[i] >= 24 * MC_NSHADE && fb[i] < 26 * MC_NSHADE) cnt++;
        if (cnt > 12000) { dump("d_danau"); break; } }
      q.y = (float)(MC_SEA - 1) - 0.5f; q.y = 6.0f; q.pitch = 0.1f; mc_render(&W, &G, &q, fb, 1, 0, -1, 0); dump("d_dalam_air"); } }

  // 7. kecepatan (PC; HANYA perbandingan relatif, bukan angka Luckfox)
  for (int sc = 1; sc <= 4; sc *= 2) {
    mc_player_t q = P; q.x = sx; q.z = sz; q.y = sy; q.pitch = -0.1f;
    const double t0 = now_s(); const int N = 60;
    for (int i = 0; i < N; i++) { q.yaw = i * 0.1f; mc_render(&W, &G, &q, fb, sc, 0, -1, 0); }
    printf("      PC: scale %d = %.2f ms/frame\n", sc, (now_s() - t0) / N * 1000.0);
  }
  printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA LULUS", fails);
  return fails ? 1 : 0;
}
