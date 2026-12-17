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
    const uint8_t before = W.b[MC_IDX(p2[0], p2[1], p2[2])];
    mc_update(&W, &P, &in, 0.01f);
    CHECK(before == B_AIR && W.b[MC_IDX(p2[0], p2[1], p2[2])] == B_AIR, "tidak bisa menaruh blok di dalam badan sendiri"); }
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
  view("v7_high", sx, sy + 14, sz, 2.0f, -0.35f, 1);
  { int sky = 0, ground = 0; view("v5_up", sx, sy + 14, sz, 0.6f, 0.6f, 1);
    for (int i = 0; i < MC_OUT_W * 60; i++) if (fb[i] >= MC_SKY0 && fb[i] < MC_SKY0 + MC_NSKY) sky++;
    view("v4_down", sx, sy, sz, 0.6f, -0.7f, 1);
    for (int i = 0; i < MC_OUT_W * 60; i++) if (fb[i] < MC_SKY0) ground++;
    CHECK(sky > 9000 && ground > 9000, "menengadah = langit, menunduk = tanah (langit %d/19200, tanah %d/19200)", sky, ground); }

  // 7. kecepatan (PC; HANYA perbandingan relatif, bukan angka Luckfox)
  for (int sc = 1; sc <= 2; sc++) {
    mc_player_t q = P; q.x = sx; q.z = sz; q.y = sy; q.pitch = -0.1f;
    const double t0 = now_s(); const int N = 60;
    for (int i = 0; i < N; i++) { q.yaw = i * 0.1f; mc_render(&W, &G, &q, fb, sc, 0, -1, 0); }
    printf("      PC: scale %d = %.2f ms/frame\n", sc, (now_s() - t0) / N * 1000.0);
  }
  printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA LULUS", fails);
  return fails ? 1 : 0;
}
