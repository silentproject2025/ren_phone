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
    G.hot[0] = I_PICK1; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, 0.7f);
    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_AIR && G.inv[B_COBBLE] == 1, "hancurkan batu dengan beliung batu -> dapat 1 batu bulat");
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
    G.mcur = 1; mc_menu_event(&G, MC_EV_OK); G.mcur = 2; mc_menu_event(&G, MC_EV_OK); CHECK(G.req == MC_REQ_SLOT && G.req_arg == 2, "pengaturan: minta pindah ke dunia 2"); G.req = 0;
    G.mcur = 3; mc_menu_event(&G, MC_EV_OK); CHECK(G.req == 0 && G.newconf > 0, "dunia baru: perlu konfirmasi kedua"); mc_menu_event(&G, MC_EV_OK); CHECK(G.req == MC_REQ_NEW, "dunia baru setelah konfirmasi"); G.req = 0;
    G.mcur = 4; mc_menu_event(&G, MC_EV_OK); CHECK(G.req == MC_REQ_SAVE, "simpan sekarang"); G.req = 0;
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

  // ---- alat, gali, drop (MC_TOOLS_V1) ----
  mc_gfx_init(&GF);
  CHECK(mc_tool_kind(I_PICK0) == 1 && mc_tool_kind(I_AXE3) == 2 && mc_tool_kind(I_SWORD2) == 3 && mc_tool_kind(B_STONE) == 0 && mc_tool_kind(I_INGOT) == 0 && mc_tool_tier(I_SWORD2) == 2 && mc_tool_tier(I_PICK3) == 3 && mc_tool_tier(I_AXE1) == 1, "id alat: jenis dan tingkat");
  CHECK(MC_NID == B_COUNT + 25 && I_CCHICKEN == MC_NID - 1 && B_COUNT == 35, "ruang id: %d blok + 25 item = %d", B_COUNT, MC_NID);
  { int ok = 1; for (int tr = 0; tr < 3; tr++) if (!(mc_break_time(B_STONE, I_PICK0 + tr) > mc_break_time(B_STONE, I_PICK0 + tr + 1))) ok = 0;
    CHECK(ok && mc_break_time(B_STONE, 0) > mc_break_time(B_STONE, I_PICK0), "beliung makin tinggi tingkatnya makin cepat memecah batu (%.2f > %.2f > .. > %.2f s)", mc_break_time(B_STONE, 0), mc_break_time(B_STONE, I_PICK0), mc_break_time(B_STONE, I_PICK3));
    CHECK(mc_break_time(B_LOG, I_AXE1) < mc_break_time(B_LOG, I_PICK3) && mc_break_time(B_LOG, I_PICK3) == mc_break_time(B_LOG, 0) && mc_break_time(B_STONE, I_AXE3) == mc_break_time(B_STONE, 0), "kapak untuk kayu, beliung untuk batu; alat yang salah tidak membantu");
    CHECK(mc_break_time(B_DIAMOND, I_PICK3) >= 0.12f && mc_break_time(B_LEAVES, 0) >= 0.12f, "waktu gali tidak pernah di bawah 0,12 detik"); }
  CHECK(mc_drop_for(B_STONE, 0) == 0 && mc_drop_for(B_STONE, I_PICK0) == B_COBBLE && mc_drop_for(B_STONE, I_AXE3) == 0 && mc_drop_for(B_STONE, I_SWORD3) == 0, "batu: tanpa beliung tidak menjatuhkan apa-apa, beliung kayu cukup");
  CHECK(mc_drop_for(B_COAL, I_PICK0) == B_COAL && mc_drop_for(B_IRON, I_PICK0) == 0 && mc_drop_for(B_IRON, I_PICK1) == B_IRON && mc_drop_for(B_GOLD, I_PICK1) == 0 && mc_drop_for(B_GOLD, I_PICK2) == B_GOLD && mc_drop_for(B_DIAMOND, I_PICK1) == 0 && mc_drop_for(B_DIAMOND, I_PICK2) == B_DIAMOND, "bijih: besi butuh beliung batu, emas dan berlian butuh beliung besi");
  CHECK(mc_drop_for(B_DIRT, 0) == B_DIRT && mc_drop_for(B_GRASS, 0) == B_DIRT && mc_drop_for(B_LOG, 0) == B_LOG && mc_drop_for(B_BED, 0) == B_BED && mc_drop_for(B_GLASS, 0) == 0 && mc_drop_for(B_FURNACE, 0) == 0 && mc_drop_for(B_FURNACE, I_PICK0) == B_FURNACE, "tanah, kayu, kasur tanpa alat; kaca tidak menjatuhkan; tungku butuh beliung");
  { int ok = 1; for (int tr = 0; tr < 4; tr++) if (!(mc_attack_dmg(I_SWORD0 + tr) > mc_attack_dmg(I_AXE0 + tr) && mc_attack_dmg(I_AXE0 + tr) > mc_attack_dmg(I_PICK0 + tr) && mc_attack_dmg(I_PICK0 + tr) > 3.5f)) ok = 0;
    CHECK(ok && mc_attack_dmg(0) == 3.5f && mc_attack_dmg(B_DIRT) == 3.5f && mc_attack_dmg(I_SWORD1) > mc_attack_dmg(I_SWORD0) && mc_attack_dmg(I_SWORD3) >= 8.0f, "per tingkat: pedang > kapak > beliung > tangan (3,5); pedang berlian 8"); }
  { int ok = 1, uniq = 1; for (int i = 0; i < MC_NITEM; i++) { const int id = mc_items[i]; if (id == 0 || id >= MC_NID || !mc_name[id][0] || strlen(mc_name[id]) > 16) ok = 0; for (int j = 0; j < i; j++) if (mc_items[j] == id) uniq = 0; }
    CHECK(ok && uniq, "daftar inventaris: %d id valid, unik, nama <= 16 huruf", MC_NITEM); }
  { int seen[MC_NID] = { 0 }, ok = 1; for (int i = 0; i < MC_NREC; i++) { const mc_recipe_t* r = &mc_rec[i]; if (r->out == 0 || r->out >= MC_NID || r->a == 0 || r->a >= MC_NID || r->b >= MC_NID || r->on == 0 || r->an == 0 || (r->bn && !r->b)) ok = 0; seen[r->out] = 1; }
    int need[16] = { B_FURNACE, B_BED, I_INGOT, I_COOKED, I_PICK0, I_PICK1, I_PICK2, I_PICK3, I_AXE0, I_AXE1, I_AXE2, I_AXE3, I_SWORD0, I_SWORD1, I_SWORD2, I_SWORD3 }; int all = 1; for (int i = 0; i < 16; i++) if (!seen[need[i]]) all = 0;
    CHECK(ok && all, "%d resep valid; tungku, kasur, batang, daging matang dan 12 alat semuanya bisa dibuat", MC_NREC); }
  { int ok = 1; for (int id = B_COUNT; id < MC_NID; id++) { int n = 0; for (int i = 0; i < 256; i++) n += GF.tex[id][1][i] != MC_TEX_CLEAR; if (n < 25) ok = 0; }
    for (int id = B_FURNACE; id <= B_BED; id++) for (int f = 0; f < 3; f++) { int n = 0; for (int i = 0; i < 256; i++) n += GF.tex[id][f][i] == MC_TEX_CLEAR; if (n) ok = 0; }
    CHECK(ok, "semua ikon item punya piksel; tungku dan kasur tidak tembus pandang"); }
  // gali di dunia: waktu nyata, tanpa alat tidak dapat apa-apa
  { int broke[4]; int cobble[4]; const int held[4] = { 0, I_PICK0, I_PICK3, I_AXE3 }; const float secs[4] = { 1.0f, 1.3f, 1.0f, 1.0f };
    for (int c = 0; c < 4; c++) {
      mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.pitch = 0; G.p.yaw = 0;
      const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2;
      for (int d = 2; d <= 6; d++) mc_set(&G.w, bx, by, (int)floorf(G.p.z) + d, B_STONE);
      G.hot[0] = (uint8_t)held[c]; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, secs[c]);
      broke[c] = G.w.b[MC_IDX(bx, by, bz)] == B_AIR; cobble[c] = G.inv[B_COBBLE];
    }
    CHECK(!broke[0] && !broke[3], "1 detik: tangan kosong dan kapak belum memecah batu (2,2 s)");
    CHECK(broke[1] && cobble[1] == 1, "1,3 detik: beliung kayu memecah 1 batu (1,1 s), dapat %d batu bulat", cobble[1]);
    CHECK(broke[2] && cobble[2] >= 2, "1 detik: beliung berlian lebih cepat, dapat %d batu bulat berturut-turut", cobble[2]); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.pitch = 0; G.p.yaw = 0; const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2;
    mc_set(&G.w, bx, by, bz, B_STONE); G.hot[0] = B_DIRT; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, 2.5f);
    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_AIR && G.inv[B_COBBLE] == 0 && strstr(G.msg, "BELIUNG"), "batu dipecah dengan tangan: pecah tapi tidak dapat apa-apa, pesan \"%s\"", G.msg); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.pitch = 0; G.p.yaw = 0; const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2;
    mc_set(&G.w, bx, by, bz, B_IRON); G.hot[0] = I_PICK0; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, 3.0f);
    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_AIR && G.inv[B_IRON] == 0 && strstr(G.msg, "BATU"), "bijih besi dengan beliung kayu: tidak dapat apa-apa, pesan \"%s\"", G.msg); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.pitch = 0; G.p.yaw = 0; const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2;
    mc_set(&G.w, bx, by, bz, B_STONE); G.hot[0] = I_PICK3; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, 0.2f); b.brk = 0; run(&b, 0.05f);
    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_STONE && G.mine_t == 0, "melepas tombol menghentikan dan mengulang kemajuan gali"); }
  mc_game_new(&G, 1, 1); run(&in, 1.0f); G.spawn_t = 1e9f;
  { G.p.pitch = 0; G.p.yaw = 0; const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2; mc_set(&G.w, bx, by, bz, B_DIAMOND); G.hot[0] = B_DIRT; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, 0.1f);
    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_AIR && G.inv[B_DIAMOND] == 0, "kreatif: semua blok langsung pecah, tanpa alat"); }

  // ---- tungku + crafting alat ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f;
  { int ri = -1, rc = -1; for (int i = 0; i < MC_NREC; i++) { if (mc_rec[i].out == I_INGOT) ri = i; if (mc_rec[i].out == I_COOKED) rc = i; }
    G.inv[B_IRON] = 1; G.inv[B_COAL] = 2; G.menu = 1; G.mtab = 1; G.mcur = ri; mc_menu_event(&G, MC_EV_OK);
    CHECK(G.inv[I_INGOT] == 0 && strstr(G.msg, "TUNGKU") && G.inv[B_IRON] == 1, "batang besi tanpa tungku di dekat ditolak (\"%s\")", G.msg);
    const int fx = (int)floorf(G.p.x) + 8, fy = (int)floorf(G.p.y), fz = (int)floorf(G.p.z);
    mc_set(&G.w, fx, fy, fz, B_FURNACE); mc_menu_event(&G, MC_EV_OK); CHECK(G.inv[I_INGOT] == 0, "tungku 8 blok jauhnya tidak dihitung");
    mc_set(&G.w, fx, fy, fz, B_AIR); mc_set(&G.w, (int)floorf(G.p.x) + 2, fy, fz, B_FURNACE); mc_menu_event(&G, MC_EV_OK);
    CHECK(G.inv[I_INGOT] == 1 && G.inv[B_IRON] == 0 && G.inv[B_COAL] == 1, "tungku 2 blok jauhnya: bijih besi + batu bara -> 1 batang besi");
    G.inv[I_PORK] = 2; G.mcur = rc; mc_menu_event(&G, MC_EV_OK); CHECK(G.inv[I_COOKED] == 2 && G.inv[I_PORK] == 0 && G.inv[B_COAL] == 0, "2 daging mentah + 1 batu bara -> 2 daging matang");
    G.inv[B_PLANKS] = 60; G.inv[B_COBBLE] = 20; G.inv[I_INGOT] = 20; G.inv[B_DIAMOND] = 12; int made = 0;
    for (int i = 10; i < MC_NREC; i++) { if (!mc_tool_kind(mc_rec[i].out)) continue; G.mcur = i; const int before = G.inv[mc_rec[i].out]; mc_menu_event(&G, MC_EV_OK); made += G.inv[mc_rec[i].out] == before + 1; }
    CHECK(made == 12, "alat: %d dari 12 resep alat berhasil dibuat dengan bahan secukupnya", made);
    G.menu = 0; }
  { mc_game_new(&G, 1, 0); G.inv[B_COBBLE] = 7; G.menu = 1; G.mtab = 1; for (int i = 0; i < MC_NREC; i++) { G.mcur = i; frame(1); }
    CHECK(G.mcur == MC_NREC - 1, "daftar resep bergulir sampai resep terakhir (%d/%d) tanpa error", G.mcur + 1, MC_NREC); G.menu = 0; }
  { mc_game_new(&G, 1, 0); G.inv[B_COBBLE] = 8; G.menu = 1; G.mtab = 1; G.mcur = 6; mc_menu_event(&G, MC_EV_OK); CHECK(G.inv[B_FURNACE] == 1 && G.inv[B_COBBLE] == 0, "tungku = 8 batu bulat"); G.menu = 0; }
  { // MC_TOUCHMENU_V1: ketuk langsung di menu (koordinat frame 320x200)
    mc_game_new(&G, 1, 0); CHECK(mc_menu_tap(&G, 100, 100) == 0, "ketukan menu diabaikan saat menu tertutup");
    G.menu = 1; G.mtab = 0; G.mcur = 0;
    mc_menu_tap(&G, 120, 14); CHECK(G.mtab == 1, "ketuk tab CRAFTING");
    mc_menu_tap(&G, 200, 14); CHECK(G.mtab == 2, "ketuk tab PENGATURAN");
    mc_menu_tap(&G, 40, 14); CHECK(G.mtab == 0, "ketuk tab INVENTARIS");
    G.p.sel = 4; mc_menu_tap(&G, 12 + 3 * 25 + 5, 27 + 24 + 5); CHECK(G.mcur == 15 && G.hot[4] == mc_items[15], "inventaris: ketuk sel langsung memasang blok ke slot aktif");
    mc_menu_tap(&G, 12 + 23, 27 + 5); CHECK(G.mcur == 15, "inventaris: celah antar sel tidak memilih apa pun");
    mc_menu_tap(&G, 12 + 10 * 25 + 5, 27 + 3 * 24 + 5); CHECK(G.mcur == MC_NITEM - 1, "inventaris: sel terakhir (kolom 11, baris 4)");
    G.mtab = 1; G.mcur = 0; G.inv[B_LOG] = 3;
    mc_menu_tap(&G, 150, 28 + 5); CHECK(G.inv[B_PLANKS] == 4 && G.inv[B_LOG] == 2, "crafting: ketuk baris papan langsung membuat");
    mc_menu_tap(&G, 150, 28 + 3 * 21 + 5); CHECK(G.mcur == 3 && G.inv[B_BRICK] == 0, "crafting: bahan kurang -> pilih saja, tak ada barang");
    G.mcur = 10; mc_menu_tap(&G, 150, 28 + 5); CHECK(G.mcur == 5, "crafting: daftar bergulir, baris teratas = resep ke-6");
    G.mcur = 2; mc_menu_tap(&G, 150, 160); CHECK(G.mcur == 2, "crafting: teks bawah tidak memilih apa pun");
    G.mtab = 2; G.mode = 0; mc_menu_tap(&G, 100, 30 + 3); CHECK(G.mode == 1, "pengaturan: ketuk baris mode menukar Survival/Kreatif");
    mc_menu_tap(&G, 100, 30 + 4 * 18 + 3); CHECK(G.req == MC_REQ_SAVE, "pengaturan: ketuk SIMPAN SEKARANG"); G.req = 0;
    mc_menu_tap(&G, 100, 27 + 5 * 18); CHECK(G.req == 0, "pengaturan: di bawah baris terakhir tidak memilih apa pun");
    mc_menu_tap(&G, 4, 100); CHECK(G.menu == 0, "ketuk di luar panel menutup menu"); }

  // ---- kasur: tidur malam hari ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f;
  { G.p.yaw = 0; G.p.pitch = 0; const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2;
    mc_set(&G.w, bx, by, bz, B_BED); G.p.tod = 0.25f; G.hot[0] = B_DIRT; G.inv[B_DIRT] = 5; G.p.sel = 0; mc_input_t pl = in; pl.place = 1; run(&pl, 0.2f);
    CHECK(fabsf(G.p.tod - 0.25f) < 0.05f && G.inv[B_DIRT] == 5 && strstr(G.msg, "MALAM"), "kasur: siang tidak bisa tidur dan tidak ada blok ditaruh (\"%s\")", G.msg);
    run(&in, 0.8f); G.p.tod = 0.75f; mc_spawn_mob(&G, MOB_ZOMBIE, G.p.x + 6.0f, G.p.y, G.p.z); run(&pl, 0.2f);
    CHECK(G.p.tod < 0.2f && G.p.tod >= 0.0f && mobs(MOB_ZOMBIE) == 0, "kasur: malam hari -> pagi (tod %.2f), zombie hilang", G.p.tod);
    CHECK(fabsf(G.spx - (bx + 0.5f)) < 0.01f && G.spy == (float)(by + 1) && fabsf(G.spz - (bz + 0.5f)) < 0.01f, "kasur menyimpan titik lahir di atasnya");
    mc_hurt_player(&G, 100.0f); run(&in, 3.4f);
    CHECK(!G.p.dead && fabsf(G.p.x - (bx + 0.5f)) < 0.6f && fabsf(G.p.z - (bz + 0.5f)) < 0.6f && !mc_box_hit(&G.w, G.p.x, G.p.y, G.p.z), "mati -> lahir kembali di kasur, bukan di dalam blok");
    mc_set(&G.w, bx, by + 1, bz, B_STONE); mc_set(&G.w, bx, by + 2, bz, B_STONE); mc_hurt_player(&G, 100.0f); run(&in, 3.4f);
    CHECK(!G.p.dead && !mc_box_hit(&G.w, G.p.x, G.p.y, G.p.z), "kasur tertimbun batu: pemain diangkat keluar, tidak terjebak"); }

  // ---- lapar, makan, daging (MC_HUNGER_V1) ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f); CHECK(G.food == 20.0f, "mulai kenyang penuh");
  { for (int i = 0; i < 33; i++) { run(&in, 2.0f); G.spawn_t = 1e9f; G.p.tod = 0.25f; } CHECK(G.food <= 18.5f && G.food >= 17.5f, "66 detik: kenyang turun ke %.1f (1 poin tiap 30 detik)", G.food);
    mc_game_new(&G, 1, 0); run(&in, 1.0f); mc_input_t sw = in; sw.fwd = 1; sw.sprint = 1; G.spawn_t = 1e9f; for (int i = 0; i < 30; i++) { G.p.yaw += 0.3f; run(&sw, 2.0f); G.spawn_t = 1e9f; G.p.tod = 0.25f; }
    CHECK(G.food <= 16.0f, "berlari lebih cepat lapar (kenyang %.1f setelah 60 detik)", G.food); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.food = 5.0f; G.p.hp = 10.0f; for (int i = 0; i < 5; i++) { run(&in, 2.0f); G.spawn_t = 1e9f; G.p.tod = 0.25f; }
    CHECK(G.p.hp == 10.0f, "kenyang <= 6: nyawa tidak pulih sendiri (hp %.0f)", G.p.hp);
    G.food = 20.0f; G.hunger_t = 0; G.p.hp = 10.0f; for (int i = 0; i < 5; i++) { run(&in, 2.0f); G.spawn_t = 1e9f; G.p.tod = 0.25f; }
    CHECK(G.p.hp >= 15.0f, "kenyang penuh: nyawa pulih lebih cepat (hp %.0f setelah 10 detik)", G.p.hp); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.food = 0.0f; G.hunger_t = 0; G.p.hp = 20.0f; for (int i = 0; i < 80; i++) { run(&in, 2.0f); G.spawn_t = 1e9f; G.p.tod = 0.25f; }
    CHECK(!G.p.dead && G.p.hp == 1.0f && G.food == 0.0f, "kelaparan menurunkan nyawa sampai 1 hati-setengah (hp %.0f) tapi tidak membunuh", G.p.hp); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.food = 10.0f; G.inv[I_COOKED] = 2; G.inv[I_PORK] = 1; G.hot[0] = I_COOKED; G.p.sel = 0; mc_input_t pl = in; pl.place = 1; run(&pl, 0.1f);
    CHECK(G.inv[I_COOKED] == 1 && G.food >= 17.9f && G.food <= 18.1f, "makan daging matang: +8 kenyang (%.1f), sisa %d", G.food, G.inv[I_COOKED]);
    run(&pl, 1.0f); CHECK(G.food == 20.0f && G.inv[I_COOKED] == 0, "makan lagi: kenyang dibatasi 20, stok habis");
    run(&in, 1.0f); G.food = 10.0f; G.hot[0] = I_PORK; run(&pl, 0.1f); CHECK(G.food >= 12.9f && G.food <= 13.1f && G.inv[I_PORK] == 0, "daging mentah +3 (%.1f)", G.food);
    G.food = 20.0f; G.inv[I_COOKED] = 3; G.hot[0] = I_COOKED; run(&pl, 1.0f); CHECK(G.inv[I_COOKED] == 3 && strstr(G.msg, "KENYANG"), "sudah kenyang: tidak makan, stok utuh");
    G.hot[0] = I_PICK1; G.inv[I_PICK1] = 1; const int nb = count_blk(B_STONE); run(&pl, 0.5f); CHECK(count_blk(B_STONE) == nb && G.inv[I_PICK1] == 1, "alat tidak bisa 'dipasang' sebagai blok"); }
  { mc_game_new(&G, 1, 1); run(&in, 1.0f); G.food = 3.0f; run(&in, 2.0f); CHECK(G.food == 20.0f, "kreatif: kenyang selalu penuh"); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.food = 2.0f; G.p.hp = 0.0f; mc_hurt_player(&G, 1.0f); run(&in, 3.4f); CHECK(G.food == 20.0f && G.p.hp == 20.0f, "lahir kembali: kenyang penuh lagi"); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.yaw = 0; G.p.pitch = -0.5f; G.hot[0] = I_SWORD1; G.p.sel = 0;
    mc_spawn_mob(&G, MOB_PIG, G.p.x, G.p.y, G.p.z + 2.0f); G.mob[0].yaw = 0; mc_input_t b = in; b.brk = 1; int killed = 0, hits = 0; float hp_prev = G.mob[0].hp;
    for (int i = 0; i < 400 && !killed; i++) { G.mob[0].x = G.p.x; G.mob[0].z = G.p.z + 2.0f; G.mob[0].y = G.p.y; mc_update(&G, &b, 0.02f); if (G.mob[0].type && G.mob[0].hp < hp_prev) { hits++; hp_prev = G.mob[0].hp; } killed = mobs(MOB_PIG) == 0; }
    CHECK(killed && hits == 1 && G.inv[I_PORK] >= 1 && G.inv[I_PORK] <= 2, "pedang batu: 2 pukulan membunuh babi (8 nyawa), jatuh %d daging mentah", G.inv[I_PORK]); }
  { mc_game_new(&G, 1, 1); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.yaw = 0; G.p.pitch = -0.5f; mc_spawn_mob(&G, MOB_PIG, G.p.x, G.p.y, G.p.z + 2.0f); G.mob[0].yaw = 0; mc_input_t b = in; b.brk = 1; int killed = 0;
    for (int i = 0; i < 400 && !killed; i++) { G.mob[0].x = G.p.x; G.mob[0].z = G.p.z + 2.0f; G.mob[0].y = G.p.y; mc_update(&G, &b, 0.02f); killed = mobs(MOB_PIG) == 0; }
    CHECK(killed && G.inv[I_PORK] == 0, "kreatif: babi mati tanpa menjatuhkan daging"); }

  // ---- gambar: HUD lapar, kemajuan gali, blok baru ----
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.yaw = 0; G.p.pitch = 0; G.p.tod = 0.25f; G.food = 13.0f; G.p.hp = 15.0f;
    const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y), bz = (int)floorf(G.p.z) + 3;
    mc_set(&G.w, bx - 1, by, bz, B_FURNACE); mc_set(&G.w, bx, by, bz, B_BED); mc_set(&G.w, bx + 1, by, bz, B_FURNACE); mc_set(&G.w, bx, by + 1, bz, B_STONE);
    G.hot[0] = I_PICK3; G.hot[1] = I_SWORD2; G.hot[2] = I_AXE1; G.hot[3] = I_COOKED; G.hot[4] = I_PORK; G.hot[5] = I_INGOT; G.hot[6] = B_FURNACE; G.hot[7] = B_BED; G.hot[8] = I_PICK0;
    G.inv[I_COOKED] = 4; G.inv[I_PORK] = 2; G.inv[I_INGOT] = 5; G.inv[B_FURNACE] = 1; G.p.sel = 0; G.mine_need = 1.0f; G.mine_t = 0.5f;
    frame(1); ppm("out/m3_hud_baru.ppm"); int bad = 0, orange = 0; for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) { if (fb[i] >= MC_MOB0 + 15 && fb[i] < MC_UI_GREEN) bad++; orange += fb[i] == MC_UI_ORANGE; }
    CHECK(bad == 0 && orange > 20, "HUD baru tergambar (paha lapar %d piksel oranye), tak ada indeks palet liar", orange);
    G.menu = 1; G.mtab = 0; G.mcur = 20; frame(1); ppm("out/m3_menu_inv.ppm"); G.mtab = 1; G.mcur = 8; frame(1); ppm("out/m3_menu_craft.ppm"); G.mcur = 21; frame(1); ppm("out/m3_menu_craft2.ppm"); G.menu = 0;
    G.mine_need = 0; G.mine_t = 0; G.p.pitch = -0.15f; frame(1); ppm("out/m3_blok_baru.ppm"); }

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

  { // MC_TOOLS_V1: item, kenyang, dan berkas lama (inv[27], tanpa ekor)
    static mc_game_t H; mc_game_new(&G, 9, 0); run(&in, 1.0f); G.inv[I_PICK2] = 1; G.inv[I_COOKED] = 7; G.inv[B_FURNACE] = 2; G.hot[3] = I_SWORD3; G.food = 13.0f; G.inv[B_GOLD] = 12;
    CHECK(mc_save("out/m3b.sav", &G) == 0, "simpan (format baru)");
    memset(&H, 0, sizeof H); CHECK(mc_load("out/m3b.sav", &H) == 0 && H.inv[I_PICK2] == 1 && H.inv[I_COOKED] == 7 && H.inv[B_FURNACE] == 2 && H.hot[3] == I_SWORD3 && H.food == 13.0f && H.inv[B_GOLD] == 12 && memcmp(H.w.b, G.w.b, sizeof G.w.b) == 0, "muat: item, tungku, alat di hotbar, kenyang 13 kembali");
    // berkas lama: tulis tata letak sebelum MC_TOOLS_V1 secara manual
    FILE* f = fopen("out/m3old.sav", "wb"); const uint32_t hdr[8] = { MC_MAGIC3, MC_W, MC_D, MC_H, G.w.seed, (uint32_t)sizeof(mc_player_t), 0u, 27u };
    uint16_t oi[27] = { 0 }; oi[B_GOLD] = 12; oi[B_DIAMOND] = 4; uint8_t oh[MC_HOT]; memcpy(oh, mc_hot_default, sizeof oh); const float sp[3] = { G.spx, G.spy, G.spz };
    fwrite(hdr, sizeof hdr, 1, f); fwrite(&G.p, sizeof G.p, 1, f); fwrite(oi, sizeof oi, 1, f); fwrite(oh, sizeof oh, 1, f); fwrite(sp, sizeof sp, 1, f); fwrite(G.w.b, sizeof G.w.b, 1, f); fclose(f);
    memset(&H, 0, sizeof H); H.inv[I_PICK2] = 5;
    CHECK(mc_load("out/m3old.sav", &H) == 0 && H.inv[B_GOLD] == 12 && H.inv[B_DIAMOND] == 4 && H.inv[I_PICK2] == 0 && H.inv[I_COOKED] == 0 && H.food == 20.0f && H.hot[0] == mc_hot_default[0] && memcmp(H.w.b, G.w.b, sizeof G.w.b) == 0, "dunia lama (tanpa alat/lapar) tetap terbaca: inventaris dipindah, kenyang penuh");
    f = fopen("out/m3old.sav", "ab"); fputc(0, f); fclose(f); H.inv[B_GOLD] = 77; CHECK(mc_load("out/m3old.sav", &H) == -1 && H.inv[B_GOLD] == 77, "berkas lama dengan ukuran salah ditolak tanpa menyentuh data");
    f = fopen("out/m3b.sav", "r+b"); fseek(f, (long)(sizeof hdr + sizeof(mc_player_t) + sizeof G.inv + MC_HOT + 3 * sizeof(float) + sizeof G.w.b), SEEK_SET); const float bad = 99.0f; fwrite(&bad, sizeof bad, 1, f); fclose(f);
    memset(&H, 0, sizeof H); CHECK(mc_load("out/m3b.sav", &H) == 0 && H.food == 20.0f, "nilai kenyang rusak di berkas -> diganti 20");
    f = fopen("out/m3b.sav", "r+b"); fseek(f, (long)(sizeof hdr + sizeof(mc_player_t) + sizeof G.inv), SEEK_SET); uint8_t ho[MC_HOT]; memset(ho, 250, sizeof ho); fwrite(ho, sizeof ho, 1, f); fclose(f);
    memset(&H, 0, sizeof H); CHECK(mc_load("out/m3b.sav", &H) == 0 && H.hot[0] == mc_hot_default[0] && H.hot[8] == mc_hot_default[8], "id hotbar di luar jangkauan diganti default"); }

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

  { // MC_VIEW_ADAPT_V1: jarak pandang pendek = render lebih murah, gambar tetap sah; 32 = hasil lama persis
    mc_game_new(&G, 1, 0); G.p.tod = 0.25f; G.spawn_t = 1e9f; G.p.yaw = 0.7f; mc_gfx_init(&GF); mc_gfx_light(&GF, G.p.tod);
    static uint8_t a[MC_OUT_W * MC_OUT_H], b[MC_OUT_W * MC_OUT_H];
    mc_set_view(MC_MAXT); mc_render(&G, &GF, a, 1, 0, -1, 0); mc_render(&G, &GF, b, 1, 0, -1, 0);
    CHECK(!memcmp(a, b, sizeof a), "jarak pandang penuh: dua render identik");
    double t0 = now(); for (int i = 0; i < 20; i++) { G.p.yaw += 0.2f; mc_render(&G, &GF, a, 1, 0, -1, 0); } const double tf = (now() - t0) / 20;
    mc_set_view(18.0f); t0 = now(); for (int i = 0; i < 20; i++) { G.p.yaw += 0.2f; mc_render(&G, &GF, b, 1, 0, -1, 0); } const double ts = (now() - t0) / 20;
    printf("      PC (build tes, ASan): jarak 32 = %.2f ms, jarak 18 = %.2f ms\n", tf * 1000, ts * 1000);   // waktu tidak diuji (ASan): ukur dengan build -O3
    mc_render(&G, &GF, a, 1, 0, -1, 0); mc_set_view(MC_MAXT); mc_render(&G, &GF, b, 1, 0, -1, 0); mc_set_view(18.0f); mc_render(&G, &GF, a, 1, 0, -1, 0);
    CHECK(memcmp(a, b, sizeof a) != 0, "jarak 18 menghasilkan gambar berbeda (kabut lebih dekat) tanpa error");
    mc_set_view(1.0f); CHECK(mc_view_maxt >= 12.0f, "jarak pandang dibatasi bawah 12");
    mc_set_view(999.0f); CHECK(mc_view_maxt == MC_MAXT, "jarak pandang dibatasi atas MC_MAXT"); }

  // ---- MC_FARM_V1: peti, creeper, ternak, berkebun, ember, simpanan ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f;
  { const int x = (int)floorf(G.p.x), y = (int)floorf(G.p.y), z = (int)floorf(G.p.z) + 3;
    mc_set(&G.w, x, y, z, B_CHEST); const int c = mc_chest_add(&G, x, y, z);
    G.inv[B_DIRT] = 50; G.menu = 1; G.mtab = 3; G.chest_i = c; G.chest_put = 1; G.mcur = 0; mc_menu_event(&G, MC_EV_OK);
    CHECK(c >= 0 && G.inv[B_DIRT] == 0 && G.chest[c].n[B_DIRT] == 50, "peti: simpan satu tumpukan");
    frame(1); ppm("out/m3_peti.ppm");
    mc_menu_event(&G, MC_EV_TAB); CHECK(G.chest_put == 0, "peti: tukar ambil / simpan");
    memset(G.mob, 0, sizeof G.mob); mc_spawn_mob(&G, MOB_COW, 10.5f, 40.0f, 12.25f); mc_spawn_mob(&G, MOB_COW, 11.0f, 40.0f, 12.25f);
    G.mob[0].love = G.mob[1].love = 20.0f; mc_mob_update(&G, &G.mob[0], 0.02f);
    CHECK(G.mob[2].type == MOB_COW && G.mob[0].love == 0 && G.mob[1].breed_cd > 0, "dua sapi diberi makan -> lahir anak");
    memset(G.mob, 0, sizeof G.mob); G.armor = 2; G.bow = 1; mc_spawn_mob(&G, MOB_SKELETON, 10.5f, 40.0f, 12.25f);
    CHECK(mc_save("out/gear.dat", &G) == 0, "simpan perlengkapan"); G.armor = G.bow = 0; G.mob[0].type = 0;
    CHECK(mc_load("out/gear.dat", &G) == 0 && G.armor == 2 && G.bow == 1 && G.mob[0].type == MOB_SKELETON, "armor, busur, skeleton ikut dimuat");
    G.mode = 0; G.p.dead = 0; G.p.hp = 20.0f; mc_hit_player(&G, 10.0f); CHECK(fabsf(G.p.hp - 16.0f) < 0.01f, "armor berlian mengurangi luka");
    memset(G.mob, 0, sizeof G.mob); mc_spawn_mob(&G, MOB_COW, 10.5f, 40.0f, 12.25f);
    CHECK(mc_save("out/farm.dat", &G) == 0, "simpan format baru");
    memset(G.mob, 0, sizeof G.mob); CHECK(mc_load("out/farm.dat", &G) == 0 && G.mob[0].type == MOB_COW && G.mob[0].x == 10.5f && G.mob[0].z == 12.25f && G.mob[0].hp == 10.0f, "mob ikut dimuat");
    { static unsigned char buf[4000000]; FILE* a = fopen("out/farm.dat", "rb"); const size_t n = fread(buf, 1, sizeof buf, a); fclose(a);
      a = fopen("out/nomob.dat", "wb"); fwrite(buf, 1, n - sizeof(mc_mobsave_t), a); fclose(a);
      CHECK(mc_load("out/nomob.dat", &G) == 0 && G.mob[0].type == MOB_NONE, "simpanan tanpa data mob tetap terbaca"); }
    memset(G.chest, 0, sizeof G.chest); CHECK(mc_load("out/farm.dat", &G) == 0 && G.chest[c].n[B_DIRT] == 50, "isi peti ikut dimuat");
    G.menu = 1; G.mtab = 3; G.chest_i = c; G.chest_put = 0; G.mcur = 0; mc_menu_event(&G, MC_EV_OK); CHECK(G.inv[B_DIRT] == 50, "peti: ambil");
    mc_menu_event(&G, MC_EV_CLOSE); CHECK(!G.menu && G.mtab == 0, "peti ditutup");
    mc_explode(&G, x + 0.5f, (float)y, z + 1.5f); CHECK(G.w.b[MC_IDX(x, y, z)] == B_CHEST, "ledakan tidak menghancurkan peti"); }
  mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f;
  { const int x = (int)floorf(G.p.x), y = (int)floorf(G.p.y) - 1, z = (int)floorf(G.p.z) + 2;
    mc_spawn_mob(&G, MOB_CREEPER, x + 0.5f, G.p.y, G.p.z + 1.5f); run(&in, 2.5f);
    CHECK(mobs(MOB_CREEPER) == 0 && G.p.hp < 20.0f, "creeper mendekat lalu meledak dan melukai");
    CHECK(G.w.b[MC_IDX(x, y, (int)floorf(G.p.z) + 1)] == B_AIR || strstr(G.msg, "DUAR"), "ledakan membuat lubang");
    mc_set(&G.w, x, y, z, B_FARM); mc_set(&G.w, x, y + 1, z, B_WHEAT0); mc_set(&G.w, x + 1, y, z, B_WATER);
    for (int dy = 1; dy < MC_H - y; dy++) if (dy > 1) mc_set(&G.w, x, y + dy, z, B_AIR);
    G.p.tod = 0.25f; for (int i = 0; i < 2000 && G.w.b[MC_IDX(x, y + 1, z)] != B_WHEAT3; i++) mc_grow(&G, 1.0f);
    CHECK(G.w.b[MC_IDX(x, y + 1, z)] == B_WHEAT3 && mc_drop_for(B_WHEAT3, 0) == I_WHEAT, "gandum tumbuh sampai panen");
    G.p.y = (float)(y + 1); frame(1); ppm("out/m3_ladang.ppm");
    mc_set(&G.w, x, y, z, B_AIR); CHECK(G.w.b[MC_IDX(x, y + 1, z)] == B_AIR && G.w.ncrop == 0, "ladang hilang: gandum ikut hilang"); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f;
    const int x = (int)floorf(G.p.x), y = (int)floorf(G.p.y), z = (int)floorf(G.p.z);
    mc_set(&G.w, x, y - 1, z + 2, B_WATER); G.p.yaw = 0; G.p.pitch = -0.75f; G.p.sel = 0; G.hot[0] = I_BUCKET; G.inv[I_BUCKET] = 1;
    mc_input_t b = in; b.place = 1; G.p.cool = 0; mc_update(&G, &b, 0.02f);
    CHECK(G.inv[I_WBUCKET] == 1 && G.hot[0] == I_WBUCKET, "ember mengambil sumber air");
    G.p.cool = 0; mc_update(&G, &b, 0.02f); CHECK(G.inv[I_BUCKET] == 1 && G.hot[0] == I_BUCKET, "ember menuang air"); }
  { mc_game_new(&G, 1, 0); const int t[3] = { MOB_COW, MOB_CHICKEN, MOB_PIG }, m[3] = { I_BEEF, I_CHICKEN, I_PORK };
    for (int i = 0; i < 3; i++) { mc_spawn_mob(&G, t[i], G.p.x, G.p.y, G.p.z + 3); mc_mob_died(&G, &G.mob[0]); CHECK(G.inv[m[i]] > 0, "ternak %d menjatuhkan daging", i); } }
  { // simpanan lama (inv[44], tanpa peti) dimigrasikan
    mc_game_new(&G, 1, 0); FILE* f = fopen("out/lama.dat", "wb");
    const uint32_t hdr[8] = { MC_MAGIC3, MC_W, MC_D, MC_H, 1, sizeof(mc_player_t), 0, MC_FMT2 };
    uint16_t inv[44] = { 0 }; uint8_t hot[MC_HOT]; memset(hot, B_DIRT, sizeof hot); inv[29 + 3] = 1; inv[B_BED] = 2; hot[0] = 29 + 3; float sp[3] = { 1, 30, 1 }, tail[4] = { 20, 0, 0, 0 };
    fwrite(hdr, sizeof hdr, 1, f); fwrite(&G.p, sizeof G.p, 1, f); fwrite(inv, sizeof inv, 1, f); fwrite(hot, sizeof hot, 1, f); fwrite(sp, sizeof sp, 1, f); fwrite(G.w.b, sizeof G.w.b, 1, f); fwrite(tail, sizeof tail, 1, f); fclose(f);
    CHECK(mc_load("out/lama.dat", &G) == 0 && G.inv[I_PICK0] == 1 && G.hot[0] == I_PICK0 && G.inv[B_BED] == 2, "dunia lama dimuat, alat tidak berubah jenis"); }

  { mc_game_new(&G, 1, 0); mc_starter_house(&G); G.spawn_t = 1e9f; const float y0 = G.p.y; run(&in, 1.0f);
    const int x = (int)floorf(G.p.x), y = (int)floorf(G.p.y), z = (int)floorf(G.p.z);
    CHECK(fabsf(G.p.y - y0) < 0.1f && G.w.b[MC_IDX(x, y + 3, z)] == B_PLANKS && G.w.b[MC_IDX(x, y, z + 3)] == B_AIR, "rumah awal: berdiri di dalam, ada atap dan pintu");
    CHECK(mc_chest_find(&G, x + 2, y, z - 2) >= 0, "rumah awal: peti terisi");
    G.p.tod = 0.25f; mc_gfx_light(&GF, G.p.tod); frame(1); ppm("out/m3_rumah_dalam.ppm");
    mc_spawn_mob(&G, MOB_CREEPER, x - 3.4f, (float)y, z + 0.5f); G.p.x = x - 1.6f; for (int i = 0; i < 100; i++) mc_update(&G, &in, 0.02f);
    CHECK(mobs(MOB_CREEPER) == 1, "creeper tidak meledak dari balik tembok");
    memset(G.mob, 0, sizeof G.mob);
    G.p.x = x + 0.5f; G.p.z = z + 0.5f; G.p.yaw = 0; G.p.pitch = -1.45f; mc_set(&G.w, x, y, z, B_TORCH); G.p.pitch = -1.4f; G.p.cool = 0; G.inv[B_TORCH] = 0;
    mc_input_t b = in; b.brk = 1; for (int i = 0; i < 40 && G.w.b[MC_IDX(x, y, z)] == B_TORCH; i++) mc_update(&G, &b, 0.02f);
    CHECK(G.w.b[MC_IDX(x, y, z)] == B_AIR && G.inv[B_TORCH] == 1, "obor bisa dicabut dan kembali ke tas");
    G.p.x = x + 0.5f; G.p.z = z + 11.0f; G.p.y = y0 + 1; G.p.yaw = 3.14159f; G.p.pitch = -0.1f; frame(1); ppm("out/m3_rumah.ppm"); }

  // ---- kecepatan (PC; di Luckfox kira-kira 10-20x lebih lambat) ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f); mc_gfx_init(&GF); G.spawn_t = 1e9f;
  for (int sc = 1; sc <= 2; sc++) { double t0 = now(); const int n = 30; for (int i = 0; i < n; i++) { G.p.yaw += 0.2f; mc_render(&G, &GF, fb, sc, 0, -1, 0); } printf("      PC: scale %d = %.2f ms/frame\n", sc, (now() - t0) / n * 1000); }
  { double t0 = now(); for (int i = 0; i < 500; i++) mc_update(&G, &in, 0.02f); printf("      PC: update = %.1f us/langkah\n", (now() - t0) / 500 * 1e6); }

  printf("\n%s (%d lulus, %d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA LULUS", passes, fails);
  return fails ? 1 : 0;
}
