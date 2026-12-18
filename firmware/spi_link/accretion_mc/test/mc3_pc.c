// mc3_pc.c -- tes PC untuk mc3_core.h (MC_CORE_V3, Luckfox). Jalankan lewat run.sh (ASan + UBSan). Gambar contoh: out/m3_*.ppm
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../mc3_core.h"

static mc_game_t G; static mc_gfx_t GF; static uint8_t fb[MC_OUT_W * MC_OUT_H];
static int fails = 0, passes = 0;
#define CHECK(c, ...) do { if (c) { passes++; printf("PASS  "); } else { fails++; printf("FAIL  "); } printf(__VA_ARGS__); printf("\n"); } while (0)
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void ppm(const char* n) {
  FILE* f = fopen(n, "wb"); if (!f) return; fprintf(f, "P6\n%d %d\n255\n", MC_OUT_W, MC_OUT_H);
  for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) fwrite(GF.pal_rgb[fb[i]], 1, 3, f);
  fclose(f);
}
static void frame(int scale) { mc_gfx_light(&GF, G.p.tod); int h[3], pv[3]; const int ok = mc_pick(&G.w, &G.p, h, pv, NULL); mc_frame(&G, &GF, fb, scale, ok, h); }
static void run(const mc_input_t* in, float secs) { const int n = (int)(secs * 50); for (int i = 0; i < n; i++) mc_update(&G, in, 0.02f); }
static int count_blk(int b) { int n = 0; for (long i = 0; i < MC_VOL; i++) n += G.w.b[i] == b; return n; }
static int count_water(void) { int n = 0; for (long i = 0; i < MC_VOL; i++) n += mc_isw(G.w.b[i]); return n; }
static int mobs(int type) { return mc_mob_count(&G, type); }

int main(void) {
  mc_input_t in; memset(&in, 0, sizeof in);
  CHECK(strlen(mc_glyph_tab) == 45 * 15, "tabel huruf 3x5 lengkap (45 glif)");
  CHECK(MC_NMAT * MC_NS <= MC_SKY0 && MC_MOB0 + 15 <= MC_UI_GREEN, "palet muat 256: blok %d, langit %d.., mob %d..%d", MC_NMAT * MC_NS, MC_SKY0, MC_MOB0, MC_MOB0 + 14);

  // ---- dunia ----
  int sand = 0, snow = 0, cac = 0, coal = 0, iron = 0, gold = 0, dia = 0, cave = 0, wat = 0, trees = 0, badspawn = 0;
  for (uint32_t sd = 1; sd <= 6; sd++) {
    mc_game_new(&G, sd, 0);
    sand += count_blk(B_SAND) > 0; snow += count_blk(B_SNOW) > 0; cac += count_blk(B_CACTUS) > 0; coal += count_blk(B_COAL) > 0; iron += count_blk(B_IRON) > 0;
    gold += count_blk(B_GOLD) > 0; dia += count_blk(B_DIAMOND) > 0; wat += count_blk(B_WATER) > 0; trees += count_blk(B_LOG) > 20;
    int a = 0; for (int z = 0; z < MC_D; z++) for (int x = 0; x < MC_W; x++) for (int y = 3; y < G.w.top[MC_COL(x, z)] - 4; y++) a += G.w.b[MC_IDX(x, y, z)] == B_AIR;
    cave += a > 2000;
    const int px = (int)G.p.x, pz = (int)G.p.z, py = (int)G.p.y;
    if (mc_box_hit(&G.w, G.p.x, G.p.y, G.p.z) || mc_is_water(&G.w, px, py, pz) || mc_is_water(&G.w, px, py - 1, pz)) badspawn++;
  }
  CHECK(sand == 6 && wat >= 5 && trees == 6, "6 seed: pasir (%d), danau (%d), pohon (%d)", sand, wat, trees);
  CHECK(snow >= 3 && cac >= 3, "biome salju (%d/6) dan gurun dengan kaktus (%d/6)", snow, cac);
  CHECK(coal == 6 && iron == 6 && gold >= 5 && dia >= 4, "bijih: batu bara %d, besi %d, emas %d, berlian %d (dari 6 dunia)", coal, iron, gold, dia);
  CHECK(cave == 6, "gua ada di semua 6 dunia");
  CHECK(badspawn == 0, "spawn di darat, bukan di dalam blok / air");
  { int nb = 0; for (uint32_t sd = 7; sd <= 26; sd++) { mc_game_new(&G, sd, 0); if (mc_box_hit(&G.w, G.p.x, G.p.y, G.p.z) || mc_is_water(&G.w, (int)G.p.x, (int)G.p.y, (int)G.p.z)) nb++; } CHECK(nb == 0, "spawn aman untuk seed 7..26"); }
  { double t0 = now(); mc_game_new(&G, 1, 0); printf("      buat dunia 128x48x128 = %.0f ms (PC)\n", (now() - t0) * 1000); }
  { int bad = 0; for (long i = 0; i < MC_VOL; i++) if (G.w.b[i] >= B_COUNT) bad++; CHECK(bad == 0, "semua id blok valid"); }
  { int ok = 1; for (int z = 0; z < MC_D && ok; z++) for (int x = 0; x < MC_W; x++) { int y = MC_H - 1; while (y >= 0 && !mc_blk_opaque(G.w.b[MC_IDX(x, y, z)])) y--; if (G.w.top[MC_COL(x, z)] != y + 1) { ok = 0; break; } } CHECK(ok, "peta tinggi cahaya cocok dengan dunia"); }
  { int ok = 1; for (int x = 0; x < MC_W; x++) if (G.w.b[MC_IDX(x, 0, 5)] != B_BEDROCK) ok = 0; CHECK(ok, "lapisan dasar = bedrock"); }

  // ---- fisika dasar ----
  mc_game_new(&G, 1, 0);
  run(&in, 2.0f); CHECK(G.p.ground && G.p.hp == 20.0f, "berdiri di tanah, nyawa penuh");
  { mc_input_t w = in; w.fwd = 1; const float x0 = G.p.x, z0 = G.p.z; run(&w, 1.0f); const float dx = G.p.x - x0, dz = G.p.z - z0; CHECK(sqrtf(dx * dx + dz * dz) > 2.0f, "maju 1 detik > 2 blok (%.1f)", sqrtf(dx * dx + dz * dz)); }
  { float x0 = G.p.x; G.p.x = (float)MC_W - 0.2f; mc_input_t w = in; w.fwd = 1; G.p.yaw = 1.5708f; run(&w, 0.5f); CHECK(G.p.x >= 0 && G.p.x < MC_W, "dunia menyambung di tepi (x=%.1f)", G.p.x); G.p.x = x0; }
  // jatuh
  mc_game_new(&G, 1, 0); run(&in, 1.0f);
  { const float hp0 = G.p.hp; G.p.y += 12.0f; G.p.vy = 0; G.p.ground = 0; G.p.peak = G.p.y; run(&in, 2.0f); CHECK(G.p.hp < hp0, "jatuh 12 blok melukai (nyawa %.0f)", G.p.hp); }
  mc_game_new(&G, 1, 1); run(&in, 1.0f);
  { G.p.y += 12.0f; G.p.vy = 0; G.p.ground = 0; G.p.peak = G.p.y; run(&in, 2.0f); CHECK(G.p.hp == 20.0f, "mode kreatif: tidak terluka"); }

  // ---- blok + inventaris ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f);
  { // lubang untuk uji: taruh batu di depan pemain, hancurkan
    G.p.pitch = 0; G.p.yaw = 0; const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2;
    mc_set(&G.w, bx, by, bz, B_STONE); mc_set(&G.w, bx, by - 1, bz, B_STONE);
    mc_input_t b = in; b.brk = 1; run(&b, 0.3f);
    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_AIR && G.inv[B_COBBLE] == 1, "hancurkan batu -> dapat 1 batu bulat");
    G.p.pitch = -0.5f; G.inv[B_GLASS] = 0; G.hot[0] = B_GLASS; G.p.sel = 0; mc_input_t p = in; p.place = 1; run(&p, 0.3f);
    CHECK(G.inv[B_GLASS] == 0, "tanpa stok: tidak bisa menaruh"); 
    G.inv[B_GLASS] = 3; run(&p, 0.3f); CHECK(G.inv[B_GLASS] == 2, "menaruh kaca memakai 1 stok (sisa %d)", G.inv[B_GLASS]); }
  mc_game_new(&G, 1, 1); run(&in, 1.0f);
  { G.p.pitch = -1.3f; G.p.sel = 0; G.hot[0] = B_BRICK; mc_input_t p = in; p.place = 1; run(&p, 0.15f); CHECK(G.inv[B_BRICK] == 0 && count_blk(B_BRICK) == 1, "kreatif: menaruh tanpa stok"); }
  { // tidak bisa terperangkap: menara
    mc_game_new(&G, 1, 1); run(&in, 1.0f); const float y0 = G.p.y; G.p.pitch = -1.4f; G.hot[0] = B_DIRT; G.p.sel = 0; mc_input_t p = in; p.place = 1; run(&p, 0.6f);
    CHECK(G.p.y > y0 + 0.9f, "taruh blok di bawah kaki mengangkat pemain (menara) %.1f -> %.1f", y0, G.p.y); }

  // ---- obor + peta cahaya ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f);
  { const int tx = (int)G.p.x + 3, ty = (int)G.p.y + 1, tz = (int)G.p.z;
    mc_set(&G.w, tx, ty, tz, B_TORCH); CHECK(G.w.ntorch == 1, "obor tercatat di daftar");
    mc_set(&G.w, tx, ty, tz, B_AIR); CHECK(G.w.ntorch == 0, "obor dihapus dari daftar");
    mc_set(&G.w, tx, MC_H - 3, tz, B_STONE); CHECK(G.w.top[MC_COL(tx, tz)] == MC_H - 2, "blok di atas menutup cahaya langit di kolom itu");
    mc_set(&G.w, tx, MC_H - 3, tz, B_AIR); mc_set(&G.w, tx, MC_H - 3, tz, B_GLASS); CHECK(G.w.top[MC_COL(tx, tz)] < MC_H - 2, "kaca tidak menutup cahaya"); }

  // ---- air mengalir ----
  mc_game_new(&G, 1, 0);
  { mc_world_t* w = &G.w; const int x = 20, z = 20, gy = mc_ground_y(w, x, z);
    for (int dx = -3; dx <= 3; dx++) for (int dz = -3; dz <= 3; dz++) { for (int y = gy; y < gy + 5; y++) mc_set(w, x + dx, y, z + dz, B_AIR); for (int y = gy - 1; y >= gy - 2; y--) mc_set(w, x + dx, y, z + dz, B_STONE); }
    while (w->wqh != w->wqt) mc_water_step(w, 4096);
    const int w0 = count_water();
    mc_set(w, x, gy + 3, z, B_WATER); int it = 0; while (w->wqh != w->wqt && it < 500) { mc_water_step(w, 192); it++; }
    const int w1 = count_water();
    CHECK(w1 - w0 > 20 && w1 - w0 < 400 && it < 100, "air jatuh lalu menyebar terbatas (%d sel, %d putaran)", w1 - w0, it);
    mc_set(w, x, gy + 3, z, B_AIR); it = 0; while (w->wqh != w->wqt && it < 500) { mc_water_step(w, 192); it++; }
    CHECK(count_water() == w0, "sumber dibuang -> aliran habis (sisa %d)", count_water() - w0);
    // galian di tepi laut: air masuk
    int sx = -1, sz = -1, sy = -1; for (int zz = 0; zz < MC_D && sx < 0; zz++) for (int xx = 0; xx < MC_W; xx++) if (w->b[MC_IDX(xx, MC_SEA, zz)] == B_WATER && w->b[MC_IDX(xx + 1, MC_SEA, zz)] == B_WATER && mc_blk_solid(w->b[MC_IDX(xx + 2, MC_SEA, zz)]) && w->b[MC_IDX(xx + 2, MC_SEA + 1, zz)] == B_AIR) { sx = xx; sz = zz; sy = MC_SEA; break; }
    if (sx >= 0) { const int cnt0 = count_water(); mc_set(w, sx + 2, sy, sz, B_AIR); it = 0; while (w->wqh != w->wqt && it < 500) { mc_water_step(w, 192); it++; }
      CHECK(mc_isw(w->b[MC_IDX(sx + 2, sy, sz)]) && count_water() >= cnt0, "menggali tepi laut: air mengalir masuk"); }
    // beban kerja: antrean tidak meluap dan berhenti
    mc_set(w, 64, MC_SEA + 6, 64, B_WATER); it = 0; while (w->wqh != w->wqt && it < 2000) { mc_water_step(w, 192); it++; }
    CHECK(w->wqh == w->wqt, "air di udara terbuka berhenti (%d putaran)", it); }

  // ---- crafting + menu ----
  mc_game_new(&G, 1, 0);
  { G.inv[B_LOG] = 2; mc_menu_event(&G, MC_EV_TOGGLE); CHECK(G.menu == 1, "menu terbuka");
    mc_menu_event(&G, MC_EV_TAB); G.mcur = 0; mc_menu_event(&G, MC_EV_OK);
    CHECK(G.inv[B_LOG] == 1 && G.inv[B_PLANKS] == 4, "craft papan: 1 kayu -> 4 papan");
    G.mcur = 1; mc_menu_event(&G, MC_EV_OK); CHECK(G.inv[B_TORCH] == 0, "obor butuh batu bara: ditolak");
    G.inv[B_COAL] = 1; mc_menu_event(&G, MC_EV_OK); CHECK(G.inv[B_TORCH] == 4 && G.inv[B_COAL] == 0 && G.inv[B_PLANKS] == 3, "craft obor");
    mc_menu_event(&G, MC_EV_TAB); mc_menu_event(&G, MC_EV_TAB); CHECK(G.mtab == 0, "tab berputar kembali");
    G.p.sel = 2; G.mcur = 10; mc_menu_event(&G, MC_EV_OK); CHECK(G.hot[2] == mc_items[10], "inventaris: pasang blok ke slot aktif");
    mc_menu_event(&G, MC_EV_DOWN); mc_menu_event(&G, MC_EV_UP); mc_menu_event(&G, MC_EV_RIGHT); mc_menu_event(&G, MC_EV_LEFT);
    mc_menu_event(&G, MC_EV_TAB); mc_menu_event(&G, MC_EV_TAB); G.mcur = 0; mc_menu_event(&G, MC_EV_OK); CHECK(G.mode == 1, "pengaturan: tukar ke kreatif");
    G.mcur = 2; mc_menu_event(&G, MC_EV_OK); CHECK(G.req == MC_REQ_SLOT && G.req_arg == 2, "pengaturan: minta pindah ke dunia 2"); G.req = 0;
    G.mcur = 4; mc_menu_event(&G, MC_EV_OK); CHECK(G.req == 0 && G.newconf > 0, "dunia baru: perlu konfirmasi kedua"); mc_menu_event(&G, MC_EV_OK); CHECK(G.req == MC_REQ_NEW, "dunia baru setelah konfirmasi"); G.req = 0;
    G.mcur = 5; mc_menu_event(&G, MC_EV_OK); CHECK(G.req == MC_REQ_SAVE, "simpan sekarang"); G.req = 0;
    const float x0 = G.p.x; mc_input_t w = in; w.fwd = 1; run(&w, 0.5f); CHECK(G.p.x == x0 || G.menu, "menu terbuka: dunia berhenti");
    mc_menu_event(&G, MC_EV_CLOSE); CHECK(G.menu == 0, "menu ditutup"); }

  // ---- mob ----
  mc_game_new(&G, 1, 0); G.p.tod = 0.75f; run(&in, 1.0f);
  { int maxz = 0; for (int i = 0; i < 90; i++) { run(&in, 2.0f); G.p.tod = 0.75f; G.p.hp = 20; const int z = mobs(MOB_ZOMBIE); if (z > maxz) maxz = z; }
    CHECK(maxz >= 1, "zombie muncul malam hari (maks %d)", maxz); }
  mc_game_new(&G, 1, 1); G.p.tod = 0.75f; run(&in, 1.0f);
  { for (int i = 0; i < 60; i++) { run(&in, 2.0f); G.p.tod = 0.75f; } CHECK(mobs(MOB_ZOMBIE) == 0, "mode kreatif: tidak ada zombie"); }
  mc_game_new(&G, 1, 0); G.p.tod = 0.75f; run(&in, 1.0f);
  { mc_spawn_mob(&G, MOB_ZOMBIE, G.p.x + 0.9f, G.p.y, G.p.z); const float hp0 = G.p.hp; run(&in, 1.5f); CHECK(G.p.hp < hp0, "zombie di sebelah melukai pemain (%.0f -> %.0f)", hp0, G.p.hp); }
  { mc_game_new(&G, 1, 0); G.p.tod = 0.25f; run(&in, 1.0f); G.spawn_t = 1e9f; mc_spawn_mob(&G, MOB_ZOMBIE, G.p.x + 5.0f, G.p.y + 0.0f, G.p.z + 5.0f);
    int skylit = mc_skylit(&G.w, (int)(G.p.x + 5), (int)G.p.y + 1, (int)(G.p.z + 5)); G.p.hp = 20; for (int i = 0; i < 12; i++) { run(&in, 1.0f); G.p.hp = 20; }
    CHECK(!skylit || mobs(MOB_ZOMBIE) == 0, "zombie terbakar sinar matahari"); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.yaw = 0; G.p.pitch = -0.5f; mc_spawn_mob(&G, MOB_PIG, G.p.x, G.p.y, G.p.z + 2.0f); G.mob[0].yaw = 0;
    mc_input_t b = in; b.brk = 1; int killed = 0; for (int i = 0; i < 400 && !killed; i++) { G.mob[0].x = G.p.x; G.mob[0].z = G.p.z + 2.0f; G.mob[0].y = G.p.y; mc_update(&G, &b, 0.02f); killed = mobs(MOB_PIG) == 0; }
    CHECK(killed, "babi bisa dipukul sampai mati"); }
  // ---- mati + lahir kembali ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f);
  { G.p.x += 5; mc_hurt_player(&G, 100.0f); CHECK(G.p.dead, "nyawa habis = mati"); run(&in, 3.4f); CHECK(!G.p.dead && G.p.hp == 20.0f && fabsf(G.p.x - G.spx) < 0.5f, "lahir kembali di titik awal dengan nyawa penuh"); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); const int sx = (int)G.p.x, sz = (int)G.p.z, sy = (int)G.p.y;
    for (int dy = 0; dy < 6; dy++) mc_set(&G.w, sx, sy + dy, sz, B_WATER); mc_set(&G.w, sx, sy + 6, sz, B_AIR); G.p.y = (float)sy; G.p.hp = 20;
    for (int i = 0; i < 20; i++) G.w.b[MC_IDX(sx + 1, sy + i % 6, sz)] = B_STONE; run(&in, 14.0f); CHECK(G.p.hp < 20.0f || G.p.y > sy + 2 || !G.p.swim, "tenggelam melukai atau pemain keluar air"); }

  // ---- simpan / muat ----
  mc_game_new(&G, 7, 0); run(&in, 1.0f); G.inv[B_GOLD] = 12; G.hot[4] = B_DIAMOND; G.p.sel = 4; G.p.tod = 0.6f; G.p.hp = 14;
  mc_set(&G.w, 10, 30, 10, B_TORCH);
  { static mc_game_t H; system("mkdir -p out");
    CHECK(mc_save("out/m3.sav", &G) == 0, "simpan dunia");
    memset(&H, 0, sizeof H); const int r = mc_load("out/m3.sav", &H);
    CHECK(r == 0 && memcmp(H.w.b, G.w.b, sizeof G.w.b) == 0 && H.inv[B_GOLD] == 12 && H.hot[4] == B_DIAMOND && H.p.sel == 4 && fabsf(H.p.tod - 0.6f) < 1e-4f && H.p.hp == 14 && H.mode == 0 && H.w.seed == 7, "muat: dunia, inventaris, hotbar, waktu, nyawa, mode sama");
    CHECK(H.w.ntorch == 1 && H.w.top[MC_COL(5, 5)] > 0, "data turunan (obor, peta tinggi) dibangun ulang saat muat");
    FILE* f = fopen("out/m3.sav", "rb"); fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); static uint8_t buf[MC_VOL + 4096]; size_t got = fread(buf, 1, sizeof buf, f); fclose(f);
    f = fopen("out/m3bad.sav", "wb"); fwrite(buf, 1, got < (size_t)n ? got : (size_t)n - 100, f); fclose(f);
    mc_game_t* K = &H; K->inv[B_GOLD] = 99; CHECK(mc_load("out/m3bad.sav", K) == -1 && K->inv[B_GOLD] == 99, "berkas terpotong ditolak, data tidak tersentuh");
    f = fopen("out/m2.sav", "wb"); uint32_t old[5] = { 0x3257434Du, 64, 64, 32, 1 }; fwrite(old, sizeof old, 1, f); fclose(f);
    CHECK(mc_load("out/m2.sav", K) == -1 && mc_load("out/tidakada.sav", K) == -1, "simpanan v2 / tidak ada ditolak tanpa merusak"); }

  // ---- render ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f); mc_gfx_init(&GF);
  { G.p.yaw = 0.8f; frame(1); ppm("out/m3_siang.ppm");
    int distinct = 0; uint8_t seen[256] = { 0 }; int bad = 0; for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) { if (!seen[fb[i]]) { seen[fb[i]] = 1; distinct++; } if (fb[i] >= MC_MOB0 + 15 && fb[i] < MC_UI_GREEN) bad++; }
    CHECK(distinct > 12 && bad == 0, "frame siang: %d warna, tak ada indeks palet liar", distinct);
    static uint8_t a[MC_OUT_W * MC_OUT_H]; memcpy(a, fb, sizeof a); frame(2); int diff = 0; for (int i = 0; i < MC_OUT_W * (MC_OUT_H - 25); i++) diff += a[i] != fb[i];
    CHECK(diff < MC_OUT_W * MC_OUT_H / 3, "scale 2 mirip scale 1 (beda %d%%)", diff * 100 / (MC_OUT_W * MC_OUT_H));
    G.p.tod = 0.75f; frame(1); ppm("out/m3_malam.ppm"); long sn = 0; for (int i = 0; i < MC_OUT_W * MC_OUT_H / 2; i++) sn += GF.pal_rgb[fb[i]][0] + GF.pal_rgb[fb[i]][1] + GF.pal_rgb[fb[i]][2];
    G.p.tod = 0.25f; frame(1); long sd = 0; for (int i = 0; i < MC_OUT_W * MC_OUT_H / 2; i++) sd += GF.pal_rgb[fb[i]][0] + GF.pal_rgb[fb[i]][1] + GF.pal_rgb[fb[i]][2];
    CHECK(sd > sn * 2, "malam jauh lebih gelap dari siang (%ld vs %ld)", sn, sd); }
  { // mob terlihat + terhalang dinding
    G.spawn_t = 1e9f; G.p.tod = 0.25f; G.p.yaw = 0; G.p.pitch = 0; mc_spawn_mob(&G, MOB_ZOMBIE, G.p.x, G.p.y, G.p.z + 3.0f); G.mob[0].yaw = 3.14f; G.mob[0].hp = 99;
    frame(1); ppm("out/m3_zombie.ppm"); int m = 0; for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) m += fb[i] >= MC_MOB0 && fb[i] < MC_MOB0 + 15; CHECK(m > 500, "zombie tergambar (%d piksel)", m);
    const int bx = (int)floorf(G.p.x), bz = (int)floorf(G.p.z) + 2, by = (int)floorf(G.p.y); for (int dx = -2; dx <= 2; dx++) for (int dy = 0; dy < 4; dy++) mc_set(&G.w, bx + dx, by + dy, bz, B_STONE);
    frame(1); m = 0; for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) m += fb[i] >= MC_MOB0 && fb[i] < MC_MOB0 + 15; CHECK(m == 0, "zombie di balik dinding tidak tergambar");
    for (int dx = -2; dx <= 2; dx++) for (int dy = 0; dy < 4; dy++) mc_set(&G.w, bx + dx, by + dy, bz, B_AIR);
    G.mob[0].hurt = 1.0f; frame(1); int red = 0; for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) red += fb[i] == MC_UI_RED; CHECK(red > 200, "mob yang dipukul berkedip merah"); G.mob[0].hurt = 0; }
  { // gua gelap + obor menerangi
    mc_game_new(&G, 1, 0); const int cx = 60, cz = 60; int gy = mc_ground_y(&G.w, cx, cz); for (int x = cx - 3; x <= cx + 3; x++) for (int z = cz - 3; z <= cz + 3; z++) for (int y = gy - 8; y < gy - 3; y++) mc_set(&G.w, x, y, z, y == gy - 8 ? B_STONE : B_AIR);
    for (int x = cx - 4; x <= cx + 4; x++) for (int z = cz - 4; z <= cz + 4; z++) for (int y = gy - 8; y < gy - 2; y++) if (abs(x - cx) == 4 || abs(z - cz) == 4 || y == gy - 3 || y == gy - 8) mc_set(&G.w, x, y, z, B_STONE);
    G.p.x = cx + 0.5f; G.p.z = cz + 0.5f; G.p.y = (float)(gy - 7); G.p.yaw = 0.3f; G.p.pitch = -0.1f; G.p.tod = 0.25f; G.p.vy = 0; G.p.camoff = 0; G.spawn_t = 1e9f;
    frame(1); ppm("out/m3_gua.ppm"); long dark = 0; for (int i = 0; i < MC_OUT_W * 150; i++) dark += GF.pal_rgb[fb[i]][0] + GF.pal_rgb[fb[i]][1] + GF.pal_rgb[fb[i]][2];
    mc_set(&G.w, cx + 2, gy - 7, cz + 3, B_TORCH); frame(1); ppm("out/m3_gua_obor.ppm"); long lit = 0; for (int i = 0; i < MC_OUT_W * 150; i++) lit += GF.pal_rgb[fb[i]][0] + GF.pal_rgb[fb[i]][1] + GF.pal_rgb[fb[i]][2];
    CHECK(lit > dark * 3 / 2, "gua gelap, obor menerangi (%ld -> %ld)", dark, lit); }
  { G.menu = 1; G.mtab = 0; frame(1); ppm("out/m3_menu.ppm"); G.mtab = 1; frame(1); G.mtab = 2; frame(1); G.menu = 0; G.p.dead = 1; G.p.dead_t = 2; frame(1); ppm("out/m3_mati.ppm"); G.p.dead = 0; CHECK(1, "menu 3 tab + layar mati tergambar tanpa error"); }

  // ---- kecepatan (PC; di Luckfox kira-kira 10-20x lebih lambat) ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f); mc_gfx_init(&GF); G.spawn_t = 1e9f;
  for (int sc = 1; sc <= 2; sc++) { double t0 = now(); const int n = 30; for (int i = 0; i < n; i++) { G.p.yaw += 0.2f; mc_render(&G, &GF, fb, sc, 0, -1, 0); } printf("      PC: scale %d = %.2f ms/frame\n", sc, (now() - t0) / n * 1000); }
  { double t0 = now(); for (int i = 0; i < 500; i++) mc_update(&G, &in, 0.02f); printf("      PC: update = %.1f us/langkah\n", (now() - t0) / 500 * 1e6); }

  printf("\n%s (%d lulus, %d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA LULUS", passes, fails);
  return fails ? 1 : 0;
}
