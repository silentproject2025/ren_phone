// mc_smooth_pc.c -- tes PC untuk MC_SMOOTH_V1: upscaler sharp-bilinear (phone/mc_upscale.h), mipmap tekstur dan Scale2x di mc3_core.h.
// Jalankan lewat run.sh (ASan + UBSan).
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../mc3_core.h"
#include "../../../phone/mc_upscale.h"

static int fails = 0, passes = 0;
#define CHECK(c, ...) do { if (c) { passes++; printf("PASS  "); } else { fails++; printf("FAIL  "); } printf(__VA_ARGS__); printf("\n"); } while (0)

static mcu_t U;
static uint8_t FB[320 * 200], FB2[320 * 200];
static uint16_t PAL[256];
static uint16_t REF[320][480], OUT[320][480];
static uint32_t rs = 12345u;
static uint32_t rnd(void) { rs = rs * 1664525u + 1013904223u; return rs >> 8; }

static void fill_random(uint8_t* f, int nidx) { for (int i = 0; i < 320 * 200; i++) f[i] = (uint8_t)(rnd() % nidx); }
static void fill_pal(void) { for (int i = 0; i < 256; i++) PAL[i] = (uint16_t)(rnd() & 0xFFFF); }

static void test_mix(void) {
  int bad = 0;
  for (int t = 0; t < 200000; t++) {
    const uint16_t a = (uint16_t)rnd(), b = (uint16_t)rnd(); const uint32_t w = rnd() % 33;
    const uint16_t m = mcu_mix(a, b, w);
    const int ch[3][2] = { { 11, 31 }, { 5, 63 }, { 0, 31 } };
    for (int c = 0; c < 3; c++) {
      const int sh = ch[c][0], mx = ch[c][1];
      const float av = (a >> sh) & mx, bv = (b >> sh) & mx, mv = (m >> sh) & mx;
      const float ex = av + (bv - av) * w / 32.0f;
      if (fabsf(mv - ex) > 0.501f) bad++;
    }
    if (w == 0 && m != a) bad++;
    if (w == 32 && m != b) bad++;
  }
  CHECK(bad == 0, "mcu_mix cocok dengan campuran per kanal (dibulatkan, galat <= 0,5) dan tepat di bobot 0/32 (%d salah)", bad);
}

// Isi satu frame penuh lewat pita 12 baris seperti paket SPI. fresh = isi pita yang sudah tiba, sisanya "racun" (isi frame lama).
static int render_by_bands(int dw, int dh, int poison) {
  if (!mcu_init(&U, 320, 200, dw, dh)) return 0;
  static uint8_t part[320 * 200];
  memcpy(part, FB2, sizeof part);                         // frame lama (racun)
  static int owned[MCU_MAXH];
  memset(owned, 0, sizeof owned);
  for (int y = 0; y < 200; y += 12) {
    const int n = 200 - y < 12 ? 200 - y : 12;
    memcpy(part + y * 320, FB + y * 320, (size_t)n * 320);   // pita ini baru tiba
    if (!poison) memcpy(part, FB, sizeof part);
    int d0, d1; mcu_rows(&U, y, n, &d0, &d1);
    mcu_begin(&U);
    for (int dy = d0; dy < d1; dy++) { mcu_row(&U, part, PAL, dy, OUT[dy]); owned[dy]++; }
  }
  for (int dy = 0; dy < dh; dy++) if (owned[dy] != 1) return 0;
  return 1;
}

int main(void) {
  test_mix();
  fill_random(FB, 40); fill_random(FB2, 40); fill_pal();

  // ---- kepemilikan baris tujuan oleh pita ----
  const int sizes[][2] = { { 480, 320 }, { 400, 250 }, { 320, 200 }, { 640, 400 }, { 300, 311 }, { 480, 200 } };
  for (int s = 0; s < 6; s++) {
    const int dw = sizes[s][0], dh = sizes[s][1];
    if (dw > MCU_MAXW || dh > MCU_MAXH) continue;
    mcu_init(&U, 320, 200, dw, dh);
    int mono = 1; for (int k = 1; k < dh; k++) if (U.yl[k] < U.yl[k - 1]) mono = 0;
    CHECK(mono, "%dx%d: baris sumber terbawah tidak pernah mundur", dw, dh);
    CHECK(render_by_bands(dw, dh, 1), "%dx%d: tiap baris tujuan digambar tepat 1x oleh pita yang memilikinya", dw, dh);
    // hasil lewat pita (sisa frame = isi lama) harus SAMA dengan hasil dari frame lengkap -> tidak bergantung pada baris yang belum tiba
    memcpy(REF, OUT, sizeof REF);
    render_by_bands(dw, dh, 0);
    int diff = 0; for (int dy = 0; dy < dh; dy++) for (int x = 0; x < dw; x++) diff += REF[dy][x] != OUT[dy][x];
    CHECK(diff == 0, "%dx%d: tidak membaca baris sumber yang belum tiba (%d piksel beda)", dw, dh, diff);
  }

  // ---- identitas: ukuran sama = sama persis dengan pemetaan palet ----
  mcu_init(&U, 320, 200, 320, 200); mcu_begin(&U);
  int idbad = 0;
  for (int dy = 0; dy < 200; dy++) { static uint16_t row[320]; mcu_row(&U, FB, PAL, dy, row); for (int x = 0; x < 320; x++) idbad += row[x] != MCU_BS16(PAL[FB[dy * 320 + x]]); }
  CHECK(idbad == 0, "ukuran sama (320x200): sama persis dengan palet (%d beda)", idbad);

  // ---- warna rata tetap rata; hanya warna yang ada di tetangganya muncul di sambungan ----
  memset(FB, 7, sizeof FB); mcu_init(&U, 320, 200, 480, 320); mcu_begin(&U);
  int flat = 0; for (int dy = 0; dy < 320; dy++) { static uint16_t row[480]; mcu_row(&U, FB, PAL, dy, row); for (int x = 0; x < 480; x++) flat += row[x] != MCU_BS16(PAL[7]); }
  CHECK(flat == 0, "frame satu warna tetap satu warna di 480x320 (%d beda)", flat);

  // ---- piksel sama lebar: pita 1 kolom di sumber harus punya lebar tujuan yang rata (sebelumnya 1 atau 2 selang-seling) ----
  memset(FB, 0, sizeof FB); for (int y = 0; y < 200; y++) for (int x = 0; x < 320; x++) FB[y * 320 + x] = (uint8_t)((x & 1) ? 1 : 0);
  for (int i = 0; i < 256; i++) PAL[i] = 0; PAL[1] = 0xFFFF;
  mcu_init(&U, 320, 200, 480, 320); mcu_begin(&U);
  { static uint16_t row[480]; mcu_row(&U, FB, PAL, 10, row);
    float lum[480]; double sum = 0; for (int x = 0; x < 480; x++) { lum[x] = (MCU_BS16(row[x]) >> 11) / 31.0f; sum += lum[x]; }
    // total cahaya ideal = separuh lebar (kolom ganjil putih). Sharp bilinear tidak persis menjaga energi (kurva bobotnya tidak linear), tapi harus dekat
    CHECK(fabs(sum - 240.0) < 7.2, "kolom selang-seling: total cahaya dalam 3%% dari ideal (%.2f dari 240)", sum);
    int maxrun = 0, run = 0; for (int x = 0; x < 480; x++) { if (lum[x] > 0.98f) { run++; if (run > maxrun) maxrun = run; } else run = 0; }
    CHECK(maxrun <= 1, "kolom putih tidak melebar jadi 2 piksel penuh (run penuh terpanjang = %d)", maxrun);
  }

  // ---- mipmap tekstur ----
  mc_gfx_t* gf = (mc_gfx_t*)calloc(1, sizeof(mc_gfx_t)); mc_gfx_init(gf);
  int mbad = 0, mcount = 0;
  for (int b = 1; b < B_COUNT; b++) for (int f = 0; f < 3; f++) {
    const uint8_t* t = gf->tex[b][f];
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
      uint8_t v[4] = { t[(2*y)*16 + 2*x], t[(2*y)*16 + 2*x+1], t[(2*y+1)*16 + 2*x], t[(2*y+1)*16 + 2*x+1] };
      const uint8_t m = gf->mip1[b][f][y * 8 + x]; int found = 0, cm = 0, cmax = 0;
      for (int k = 0; k < 4; k++) { found |= v[k] == m; int c = 0; for (int j = 0; j < 4; j++) c += v[j] == v[k]; if (v[k] == m) cm = c; if (c > cmax) cmax = c; }
      mcount++; if (!found || cm != cmax) mbad++;
    }
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { const uint8_t m = gf->mip2[b][f][y * 4 + x]; int found = 0;
      for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) found |= t[(4*y+j)*16 + 4*x+i] == m; mcount++; if (!found) mbad++; }
    for (int y = 0; y < 2; y++) for (int x = 0; x < 2; x++) { const uint8_t m = gf->mip3[b][f][y * 2 + x]; int found = 0;
      for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) found |= t[(8*y+j)*16 + 8*x+i] == m; mcount++; if (!found) mbad++; }
  }
  CHECK(mbad == 0, "mipmap: tiap texel mip = bahan paling sering di blok asalnya (%d dari %d salah)", mbad, mcount);

  // ---- Scale2x ----
  static uint8_t s_in[16 * 16], s_out[32 * 32];
  memset(s_in, 3, sizeof s_in); mc_scale2x(s_in, 16, 16, s_out, 32);
  int c2 = 0; for (int i = 0; i < 32 * 32; i++) c2 += s_out[i] != 3;
  CHECK(c2 == 0, "Scale2x: gambar rata tetap rata");
  for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) s_in[y * 16 + x] = x < 8 ? 1 : 2;
  mc_scale2x(s_in, 16, 16, s_out, 32);
  int e2 = 0; for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) e2 += s_out[y * 32 + x] != (x < 16 ? 1 : 2);
  CHECK(e2 == 0, "Scale2x: tepi lurus tidak berubah (sama dengan perbesaran biasa)");
  memset(s_in, 1, sizeof s_in); s_in[8 * 16 + 8] = 9; mc_scale2x(s_in, 16, 16, s_out, 32);
  int iso = 0; for (int y = 16; y < 18; y++) for (int x = 16; x < 18; x++) iso += s_out[y * 32 + x] == 9;
  CHECK(iso == 4, "Scale2x: piksel tunggal tetap utuh 2x2");
  for (int i = 0; i < 16 * 16; i++) s_in[i] = (uint8_t)(rnd() % 4);
  mc_scale2x(s_in, 16, 16, s_out, 32);
  int fresh = 0;
  for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) for (int k = 0; k < 4; k++) {
    const uint8_t o = s_out[(2 * y + (k >> 1)) * 32 + 2 * x + (k & 1)]; int ok = 0;
    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { const int yy = y + dy, xx = x + dx; if (yy >= 0 && yy < 16 && xx >= 0 && xx < 16) ok |= s_in[yy * 16 + xx] == o; }
    fresh += !ok;
  }
  CHECK(fresh == 0, "Scale2x: tidak pernah membuat warna baru di luar 3x3 tetangga (%d)", fresh);

  // ---- render lewat inti: scale 1 dan 2 jalan, hasil tidak kosong ----
  static mc_game_t G; static uint8_t fb[MC_OUT_W * MC_OUT_H];
  mc_game_new(&G, 3, 0);
  for (int sc = 1; sc <= 2; sc++) {
    mc_gfx_light(gf, G.p.tod); int h[3], pv[3]; const int ok = mc_pick(&G.w, &G.p, h, pv, NULL);
    mc_frame(&G, gf, fb, sc, ok, h);
    int hist[256] = { 0 }, used = 0; for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) hist[fb[i]]++;
    for (int i = 0; i < 256; i++) used += hist[i] > 0;
    CHECK(used > 8, "render scale %d: %d warna terpakai", sc, used);
  }
  free(gf);
  printf("%d lolos, %d gagal\n", passes, fails);
  return fails ? 1 : 0;
}
