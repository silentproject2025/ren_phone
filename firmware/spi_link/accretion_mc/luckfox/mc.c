#define _GNU_SOURCE
// mc.c -- Minecraft clone di Luckfox, tampil di ESP32-S3 lewat SPI link (MC_LFX_V1). Pola sama dengan DOOM
// (accretion_doom/luckfox/dg_luckfox.c): vtx.h mengirim frame 320x200 berpalet, tombol dan geser-lihat datang dari HP.
// Cross: make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static
#include <string.h>
#include <pthread.h>
#include "vtx.h"
#include "mc_core.h"

static const char* opt_dev = "/dev/spidev0.0";
static uint32_t opt_hz = 40000000;
static int opt_gpio = 54, opt_scale = 1, opt_fps = 30;
static float opt_look = 0.006f;                      // radian per piksel geseran jari
static float opt_tod = -1.0f;                        // -tod X: paksa waktu hari saat mulai (0 terbit, 0.25 siang, 0.5 senja, 0.75 malam)
static const char* SAVE_PATH = ".savegame/mcworld.dat";
static int opt_keep = 1;                             // MC_KEEP_V1: -nokeep mematikan
static int opt_pace = 1;   // MC_PACE_DEFAULT_V1: bawaan nyala; -nopace atau file .savegame/nopace mematikan
//                             // MC_PACE_V1: -pace menyalakan
static int opt_lookres = 1;                          // MC_LOOK_LOWRES_V1: -nolookres / .savegame/nolookres mematikan
static int opt_adapt = 0;                            // MC_ADAPT_V1: -adapt menyalakan render adaptif + cache frame

static mc_world_t W; static mc_player_t P; static mc_gfx_t G;

// ---- pengiriman di thread sendiri (waktu per frame = max(render, kirim)), sama seperti doom ----
static pthread_t tx_thr;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static uint8_t slot_pix[2][VF_W * VF_H];
static uint16_t slot_pal[2][256];
static int ready = -1, sending = -1, ready_keep, sending_keep;   // MC_KEEP_V1: *_keep = kiriman penjaga (bukan frame baru)
static volatile unsigned sent, fail;
static volatile double t_send0, send_ema = 0.05;       // MC_PACE_V1: awal kirim terakhir + rata-rata lama kirim
static volatile double t_ok; static volatile int ever_ok;

static void* tx_thread(void* a) {
  (void)a;
  for (;;) {
    pthread_mutex_lock(&mu);
    while (ready < 0) pthread_cond_wait(&cv, &mu);
    sending = ready; ready = -1; sending_keep = ready_keep;
    const int s = sending; const int kp = sending_keep;
    pthread_mutex_unlock(&mu);
    t_send0 = now_s();
    if (vtx_send(slot_pix[s], slot_pal[s]) == 0) { sent++; t_ok = now_s(); ever_ok = 1; } else fail++;
    if (!kp) send_ema = 0.8 * send_ema + 0.2 * (now_s() - t_send0);
    pthread_mutex_lock(&mu); sending = -1; pthread_mutex_unlock(&mu);
  }
  return NULL;
}

// MC_PACE_V1: render baru dimulai ketika pengirim hampir selesai, jadi input dibaca tepat sebelum render dan frame yang dikirim
// paling baru (dulu frame ditunggu 1-2 periode di antrean, dan render ikut merebut CPU yang cuma satu core dari pengirim).
static void pace_wait(double rend_ema) {
  for (int i = 0; i < 100; i++) {
    pthread_mutex_lock(&mu); const int busy = sending >= 0, pend = ready >= 0; pthread_mutex_unlock(&mu);
    if (!pend) {
      if (!busy) return;
      if (now_s() - t_send0 >= send_ema - rend_ema - 0.002) return;
    }
    usleep(1000);
  }
}

// MC_ATOMIC_V1 -- begin
// FAT tidak punya jurnal. Urutan aman: data ke .tmp -> fsync -> simpanan lama jadi .bak -> .tmp jadi simpanan -> fsync folder.
// Kalau daya putus di tengah, selalu tersisa minimal satu salinan utuh (mcworld.dat, .tmp, atau .bak).
#define MC_SAVE_TMP ".savegame/mcworld.dat.tmp"
#define MC_SAVE_BAK ".savegame/mcworld.dat.bak"
static int save_safe(void) {
  FILE* f = fopen(MC_SAVE_TMP, "wb"); if (!f) return -1;
  const uint32_t hdr[5] = { MC_MAGIC2, MC_W, MC_D, MC_H, W.seed };
  int ok = fwrite(hdr, sizeof hdr, 1, f) == 1 && fwrite(&P, sizeof P, 1, f) == 1 && fwrite(W.b, sizeof W.b, 1, f) == 1;
  ok = ok && fflush(f) == 0 && fsync(fileno(f)) == 0;
  ok = (fclose(f) == 0) && ok;
  if (!ok) { remove(MC_SAVE_TMP); return -1; }
  if (access(SAVE_PATH, F_OK) == 0) {
    remove(MC_SAVE_BAK);
    if (rename(SAVE_PATH, MC_SAVE_BAK) != 0) { remove(MC_SAVE_TMP); return -1; }
  }
  if (rename(MC_SAVE_TMP, SAVE_PATH) != 0) return -1;   // .tmp utuh tetap ada, dipakai saat muat
  { int d = open(".savegame", O_RDONLY); if (d >= 0) { fsync(d); close(d); } }
  return 0;
}
// Muat ke buffer sementara dulu: file rusak tidak menimpa dunia yang sedang berjalan. P tidak berubah kalau semua gagal.
static int load_world(void) {
  static mc_world_t T; mc_player_t tp;
  const char* c[3] = { SAVE_PATH, MC_SAVE_TMP, MC_SAVE_BAK };
  for (int i = 0; i < 3; i++) {
    memset(&tp, 0, sizeof tp);
    if (mc_load(c[i], &T, &tp) == 0) {
      memcpy(W.b, T.b, sizeof W.b); W.seed = T.seed; P = tp;
      if (i) printf("simpanan utama rusak/hilang, dimuat dari %s\n", c[i]);
      return 0;
    }
  }
  return -1;
}
// MC_ATOMIC_V1 -- end

static void save_world(void) {
  if (access(".savegame", F_OK) != 0) { if (system("mkdir -p .savegame") != 0) return; }
  if (save_safe() == 0) printf("dunia tersimpan\n"); else printf("gagal menyimpan dunia\n");
  fflush(stdout);
}

static void quit_now(const char* why) { printf("%s\n", why); save_world(); exit(0); }

int main(int argc, char** argv) {
  uint32_t seed = 1;
  for (int i = 1; i + 1 < argc; i++) {
    if (!strcmp(argv[i], "-hs")) opt_gpio = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-spihz")) opt_hz = (uint32_t)strtoul(argv[i + 1], NULL, 0);
    else if (!strcmp(argv[i], "-spidev")) opt_dev = argv[i + 1];
    else if (!strcmp(argv[i], "-scale")) opt_scale = atoi(argv[i + 1]) == 2 ? 2 : 1;
    else if (!strcmp(argv[i], "-fps")) opt_fps = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-look")) opt_look = (float)atof(argv[i + 1]);
    else if (!strcmp(argv[i], "-tod")) opt_tod = (float)atof(argv[i + 1]);
    else if (!strcmp(argv[i], "-seed")) seed = (uint32_t)strtoul(argv[i + 1], NULL, 0);
  }
  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-nosparse")) vtx_use_sparse = 0;
  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-nokeep")) opt_keep = 0;   // MC_KEEP_V1
  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-pace")) opt_pace = 1;
  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-nopace")) opt_pace = 0;   // MC_PACE_DEFAULT_V1
  if (access(".savegame/nopace", F_OK) == 0) opt_pace = 0;   // MC_PACE_DEFAULT_V1: pintu keluar tanpa build ulang
  //   // MC_PACE_V1: bawaan mati
  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-adapt")) opt_adapt = 1;   // MC_ADAPT_V1: bawaan mati (render tiap frame, input selalu mengalir)
  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-nolookres")) opt_lookres = 0;   // MC_LOOK_LOWRES_V1
  if (access(".savegame/nolookres", F_OK) == 0) opt_lookres = 0;   // MC_LOOK_LOWRES_V1
  if (opt_fps < 5) opt_fps = 5; if (opt_fps > 60) opt_fps = 60;

  mc_gfx_init(&G);
  if (load_world() == 0) printf("dunia dimuat dari simpanan\n");
  else { mc_world_gen(&W, seed); mc_spawn(&W, &P); printf("dunia baru, seed %u\n", (unsigned)seed); }
  if (opt_tod >= 0.0f && opt_tod < 1.0f) P.tod = opt_tod;
  if (vtx_open(opt_dev, opt_hz, opt_gpio) < 0) { fprintf(stderr, "link SPI gagal dibuka\n"); return 1; }
  pthread_create(&tx_thr, NULL, tx_thread, NULL);

  static uint8_t fb[MC_OUT_W * MC_OUT_H];
  const double period = 1.0 / opt_fps;
  double t_prev = now_s(), t_stat = t_prev, render_acc = 0; unsigned render_n = 0, sent0 = 0;
  uint16_t prev_btn = 0; uint8_t prev_wpn = 0;
  int last_w = -1; double rend_ema = 0.025; double t_idle0 = now_s(), t_rend = 0; float last_v[9] = { 0 }; int last_sel = 0, last_swim = 0, have_st = 0;   // MC_ADAPT_V1

  for (;;) {
    if (opt_pace) pace_wait(rend_ema);
    const double t0 = now_s(); float dt = (float)(t0 - t_prev); t_prev = t0;
    const uint16_t b = vtx_buttons; const uint8_t wpn = vtx_wpn & 3;
    if (b & BTN_QUIT) quit_now("S3 minta keluar");
    if (!t_ok) t_ok = t0;
    if (t0 - t_ok > (ever_ok ? 4.0 : 25.0)) quit_now("link ke S3 putus, mc berhenti");

    const uint16_t rise = b & ~prev_btn, wrise = wpn & ~prev_wpn; prev_btn = b; prev_wpn = wpn;
    if (rise & BTN_QSAVE) save_world();
    if (rise & BTN_QLOAD) { if (load_world() == 0) printf("dunia dimuat\n"); else printf("belum ada simpanan\n"); }
    if ((rise & BTN_MENU) || (wrise & 2)) P.sel = (P.sel + 1) % MC_HOT;
    if (wrise & 1) P.sel = (P.sel + MC_HOT - 1) % MC_HOT;

    mc_input_t in; memset(&in, 0, sizeof in);
    const int look = (b & BTN_MAP) != 0;            // sementara: tahan MAP + atas/bawah = dongak/tunduk (belum ada geseran vertikal)
    if (b & BTN_UP)    { if (look) in.pitch += 1; else in.fwd += 1; }
    if (b & BTN_DOWN)  { if (look) in.pitch -= 1; else in.fwd -= 1; }
    if (b & BTN_LEFT)  in.turn -= 1;
    if (b & BTN_RIGHT) in.turn += 1;
    if (b & BTN_SLEFT) in.side -= 1;
    if (b & BTN_SRIGHT) in.side += 1;
    in.jump = (b & BTN_OK) != 0; in.brk = (b & BTN_FIRE) != 0; in.place = (b & BTN_USE) != 0; in.sprint = (b & BTN_RUN) != 0;
    int dx = __atomic_exchange_n(&vtx_mouse_acc, 0, __ATOMIC_RELAXED);
    if (dx > 4000) dx = 4000; else if (dx < -4000) dx = -4000;
    in.look_dx = dx * opt_look;
    int dyy = __atomic_exchange_n(&vtx_mouse_y_acc, 0, __ATOMIC_RELAXED);
    if (dyy > 4000) dyy = 4000; else if (dyy < -4000) dyy = -4000;
    in.look_dy = -dyy * opt_look;                  // geser ke bawah = menunduk
    if (vtx_slot >= 1 && vtx_slot <= MC_HOT) P.sel = vtx_slot - 1;

    mc_update(&W, &P, &in, dt);
    mc_gfx_light(&G, P.tod);                        // palet siang-malam (hanya dibangun ulang kalau berubah; dikirim bersama frame)
    int hit[3], prv[3];
    const int has = mc_pick(&W, &P, hit, prv);
    // MC_ADAPT_V1: bergerak = render biasa; diam >= 0,3 dtk = render tajam tiap 0,5 dtk, frame lama dipakai ulang di antaranya
    int do_render = 1, rs = opt_scale;
    if (opt_adapt) {
      const float cur[9] = { P.x, P.y, P.z, P.yaw, P.pitch, P.camoff, P.lyaw, P.lpitch, P.vy };
      int moved = !have_st || P.sel != last_sel || P.swim != last_swim;
      for (int k = 0; k < 9 && !moved; k++)
        if (fabsf(cur[k] - last_v[k]) > ((k < 3 || k == 5 || k == 8) ? 0.002f : 0.0005f)) moved = 1;
      if (moved) { memcpy(last_v, cur, sizeof cur); last_sel = P.sel; last_swim = P.swim; have_st = 1; }
      if (moved || b || dx || dyy) t_idle0 = t0;
      if (t0 - t_idle0 >= 0.3) { rs = 1; do_render = (t0 - t_rend >= 0.5); }
    }
    // MC_LOOK_LOWRES_V1: selama kamera digeser render ringan (scale 2), diam 0,25 dtk -> tajam lagi
    { static double t_look = -1.0;
      if (dx || dyy || (b & (BTN_LEFT | BTN_RIGHT))) t_look = t0;
      if (rs == 1 && opt_lookres && t_look >= 0 && t0 - t_look < 0.25) rs = 2; }
    if (do_render) {
    t_rend = t0;
    const double r0 = now_s();
    mc_render(&W, &G, &P, fb, rs, has ? hit[0] : 0, has ? hit[1] : -1, has ? hit[2] : 0);
    { const double rd = now_s() - r0; render_acc += rd; render_n++; rend_ema = 0.8 * rend_ema + 0.2 * rd; }

    pthread_mutex_lock(&mu);
    const int w = (sending == 0) ? 1 : 0;
    ready = -1;
    pthread_mutex_unlock(&mu);
    memcpy(slot_pix[w], fb, sizeof fb);
    memcpy(slot_pal[w], G.pal565, sizeof G.pal565);
    pthread_mutex_lock(&mu); ready = w; ready_keep = 0; last_w = w; pthread_cond_signal(&cv); pthread_mutex_unlock(&mu);
    } else if (opt_keep && last_w >= 0) {
      // MC_KEEP_V1: saat diam, frame lama tidak dirender ulang, tapi S3 hanya menyerahkan tombol + geseran lewat transaksi SPI, dan isinya
      // sudah dibekukan sejak transaksi dipasang. Tanpa kiriman, input baru dibaca tiap 0,5 dtk dan terlambat satu transaksi lagi (sampai ~1 dtk).
      // Kirim ulang frame terakhir (mode jarang: hanya paket penutup) supaya input terus mengalir.
      pthread_mutex_lock(&mu);
      if (ready < 0 && sending < 0) { ready = last_w; ready_keep = 1; pthread_cond_signal(&cv); }
      pthread_mutex_unlock(&mu);
    }   // MC_ADAPT_V1: akhir blok render (frame yang dilewati tidak dikirim ulang)

    const double t1 = now_s();
    if (t1 - t_stat >= 2.0) {
      printf("render=%.1f ms (%u fps)  kirim=%.1f fps  S3 tampil=%u fps  gagal=%u  pos=%.1f,%.1f,%.1f hari=%.2f%s%s%s\n",
             render_n ? render_acc / render_n * 1000.0 : 0.0, (unsigned)(render_n / (t1 - t_stat)), (sent - sent0) / (t1 - t_stat),
             vtx_s3_fps, fail, P.x, P.y, P.z, P.tod, P.swim ? " [air]" : "", (vtx_caps & VTX_CAP_SPARSE) && vtx_use_sparse ? " [jarang]" : "", (vtx_caps & VTX_CAP_MOUSE) ? " [mouse]" : "");
      { char pl[300]; if (vtx_prof_line(pl, sizeof pl)) printf("%s\n", pl); }   // MC_PROF_V1
      fflush(stdout); t_stat = t1; render_acc = 0; render_n = 0; sent0 = sent;
    }
    const double left = period - (t1 - t0);
    if (left > 0.001) usleep((useconds_t)(left * 1e6));
  }
}
