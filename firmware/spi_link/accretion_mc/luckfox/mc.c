#define _GNU_SOURCE
// mc.c -- Minecraft clone di Luckfox, tampil di ESP32-S3 lewat SPI link (MC_LFX_V1, inti MC_CORE_V3 = ../mc3_core.h).
// Pola sama dengan DOOM (accretion_doom/luckfox/dg_luckfox.c): vtx.h mengirim frame 320x200 berpalet, tombol dan
// geser-lihat datang dari HP. Cross: make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <sys/resource.h>
#include <signal.h>
// MC_GPU_V1: balasan paket HD (vtx_hd.h) tidak membaca slot/senjata/ketukan, jadi dibaca lewat hook ini
#include <stdint.h>
static void mc_rx_hook(const uint8_t* p, unsigned len);
#define VTX_RX_HOOK(p, len) mc_rx_hook((p), (len))
#include "vtx.h"
#include "../../agpu/vtx_hd.h"
static void mc_rx_hook(const uint8_t* p, unsigned len) {
  if (len >= 22) { vtx_wpn = p[18]; vtx_slot = p[19]; }
  if (len >= 26) { vtx_tapx = sl_get16(p + 22); const uint16_t tv = sl_get16(p + 24); vtx_tapy = tv & 0x3FF; vtx_tapcap = 1; __atomic_store_n(&vtx_tapseq, (uint8_t)(tv >> 10), __ATOMIC_RELEASE); }
}
#include "mc3_core.h"

static const char* opt_dev = "/dev/spidev0.0";
static uint32_t opt_hz = 40000000;
static int opt_gpio = 54, opt_scale = 1, opt_fps = 30, opt_auto = 0, opt_slot = 0, opt_perf = 1;   // MC_VIEW_ADAPT_V1: adaptif mati secara default (sama dengan perilaku lama, yang tak pernah menyalakannya); -auto menyalakan
static float opt_look = 0.006f;                      // radian per piksel geseran jari
static float opt_tod = -1.0f;                        // -tod X: paksa waktu hari saat mulai (0 terbit, 0.25 siang, 0.5 senja, 0.75 malam)

static mc_game_t G; static mc_gfx_t GF;

// MC_PERF_V1 (aktif default, -noperf mematikan): CPU governor "performance" selama mc jalan (ondemand terlambat menaikkan clock saat beban datang
// per frame -> frame time naik turun) + prioritas sedikit lebih tinggi. Governor lama dikembalikan saat keluar.
static char perf_old[32]; static int perf_on;
static const char* GOV = "/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor";
static void perf_restore(void) { if (!perf_on) return; FILE* f = fopen(GOV, "w"); if (f) { fputs(perf_old, f); fclose(f); } perf_on = 0; }
static void perf_sig(int sg) { perf_restore(); signal(sg, SIG_DFL); raise(sg); }   // dimatikan updater (TERM) / Ctrl-C: governor tetap dikembalikan
static void perf_enable(void) {
  FILE* f = fopen(GOV, "r"); if (!f) { printf("-perf: governor tidak ada, dilewati\n"); return; }
  if (!fgets(perf_old, sizeof perf_old, f)) perf_old[0] = 0; fclose(f);
  perf_old[strcspn(perf_old, "\r\n")] = 0; if (!perf_old[0]) return;
  f = fopen(GOV, "w"); if (!f) { printf("-perf: tak bisa menulis governor\n"); return; }
  fputs("performance", f); fclose(f); perf_on = 1; atexit(perf_restore); signal(SIGTERM, perf_sig); signal(SIGINT, perf_sig); signal(SIGHUP, perf_sig);
  if (setpriority(PRIO_PROCESS, 0, -4) != 0) { /* tanpa hak: abaikan */ }
  printf("-perf: governor %s -> performance\n", perf_old);
}

// MC_VIEW_ADAPT_V1: tangga kualitas. Turun satu anak tangga bila render lebih lama dari jatah frame; naik lagi bila ada ruang.
// Jarak pandang dikurangi dulu (kabut menyembunyikannya), baru resolusi. cost = perkiraan biaya relatif (piksel x jarak).
typedef struct { int scale; float maxt; float cost; } qlev_t;
static qlev_t QL[] = { {1, 32.0f, 0}, {1, 24.0f, 0}, {1, 18.0f, 0}, {2, 32.0f, 0}, {2, 24.0f, 0}, {2, 18.0f, 0} };
#define NQL ((int)(sizeof QL / sizeof QL[0]))
static void ql_init(void) { for (int i = 0; i < NQL; i++) QL[i].cost = (QL[i].scale == 2 ? 0.3125f : 1.0f) * (0.4f + 0.6f * QL[i].maxt / 32.0f); }

// ---- pengiriman di thread sendiri (waktu per frame = max(render, kirim)), sama seperti doom ----
static pthread_t tx_thr;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static uint8_t slot_pix[2][MC_HD_W * MC_HD_H];
static int slot_hd[2];                               // MC_GPU_V1: 1 = isi slot 480x320
static uint16_t slot_pal[2][256];
static int ready = -1, sending = -1;
static volatile unsigned sent, fail;
static volatile double t_ok; static volatile int ever_ok;

static void* tx_thread(void* a) {
  (void)a;
  for (;;) {
    pthread_mutex_lock(&mu);
    while (ready < 0) pthread_cond_wait(&cv, &mu);
    sending = ready; ready = -1;
    const int s = sending;
    pthread_mutex_unlock(&mu);
    if ((slot_hd[s] ? vtx_send_hd(slot_pix[s], slot_pal[s]) : vtx_send(slot_pix[s], slot_pal[s])) == 0) { sent++; t_ok = now_s(); ever_ok = 1; } else fail++;
    pthread_mutex_lock(&mu); sending = -1; pthread_mutex_unlock(&mu);
  }
  return NULL;
}

// LINKTEST_V1: ada berkas .update/LINKTEST saat mc dibuka -> uji clock 20/30/40/50 MHz (10 dtk per clock), sekali saja.
static int lt_step = -1; static double lt_t0; static unsigned lt_pkt0, lt_bad0, lt_fail0, lt_sent0; static int lt_base;
static void lt_clock(uint32_t hz) { vtx_hz = hz; ioctl(vtx_fd, SPI_IOC_WR_MAX_SPEED_HZ, &vtx_hz); }
static void lt_start(int step, double now) {
  char t[40]; lt_step = step; lt_t0 = now; lt_base = 0; lt_clock((uint32_t)(20 + step * 10) * 1000000u);
  snprintf(t, sizeof t, "TES %d MHZ", 20 + step * 10); mc_msg(&G, t); G.msg_t = 10.0f;
}
static void lt_tick(double now) {
  if (lt_step < 0) return;
  if (!lt_base && now - lt_t0 >= 2.0) { lt_base = 1; lt_pkt0 = vtx_pkts; lt_bad0 = vtx_rx_bad; lt_fail0 = fail; lt_sent0 = sent; }   // 2 dtk pertama diabaikan
  if (now - lt_t0 < 10.0) return;
  char line[160]; const unsigned n = vtx_pkts - lt_pkt0;
  snprintf(line, sizeof line, "TES %d MHz: paket=%u balasan_rusak=%u gagal=%u kirim=%.1f fps S3_tampil=%u fps",
           20 + lt_step * 10, n, vtx_rx_bad - lt_bad0, fail - lt_fail0, (sent - lt_sent0) / 8.0, (unsigned)vtx_s3_fps);
  puts(line); fflush(stdout);
  FILE* f = fopen(".update/linktest.txt", "a"); if (f) { fprintf(f, "%s\n", line); fclose(f); }
  if (lt_step < 3) lt_start(lt_step + 1, now);
  else { lt_step = -1; lt_clock(opt_hz); vtx_use_sparse = 1; mc_msg(&G, "TES SELESAI"); }
}

static void slot_path(int slot, char* out, size_t n) { snprintf(out, n, ".savegame/mcworld3_%d.dat", slot); }
static void save_world(void) {
  char p[64]; slot_path(G.slot, p, sizeof p);
  if (access(".savegame", F_OK) != 0) { if (system("mkdir -p .savegame") != 0) return; }
  if (mc_save(p, &G) == 0) printf("dunia %d tersimpan\n", G.slot); else printf("gagal menyimpan dunia %d\n", G.slot);
  fflush(stdout);
}
static void quit_now(const char* why) { printf("%s\n", why); save_world(); exit(0); }

static uint32_t fresh_seed(void) { struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); return (uint32_t)(ts.tv_nsec ^ (ts.tv_sec * 2654435761u)) | 1u; }

// muat dunia slot `slot`; tidak ada / rusak -> dunia baru (mode dipertahankan)
static void open_world(int slot, int mode, uint32_t seed) {
  char p[64]; slot_path(slot, p, sizeof p);
  G.slot = slot;
  if (mc_load(p, &G) == 0) { printf("dunia %d dimuat\n", slot); return; }
  mc_game_new(&G, seed, mode); mc_starter_house(&G); G.slot = slot;
  printf("dunia %d baru, seed %u\n", slot, (unsigned)seed);
}

// ulang tombol navigasi menu: sekali saat ditekan, lalu berulang kalau ditahan
static int nav_rep(int down, double now, double* next) {
  if (!down) { *next = 0; return 0; }
  if (*next == 0) { *next = now + 0.35; return 1; }
  if (now >= *next) { *next = now + 0.13; return 1; }
  return 0;
}

// MC_PGO_V1: `mc -bench` menjalankan adegan contoh tanpa SPI (dipakai untuk mengumpulkan profil saat build, juga untuk ukur di HP)
static int bench(void) {
  static uint8_t fb[MC_OUT_W * MC_OUT_H];
  mc_gfx_init(&GF);
  static uint8_t hd[MC_HD_W * MC_HD_H];
  const double a = now_s(); int n = 0;
  for (int sc = 1; sc <= 2; sc++)
    for (int t = 0; t < 4; t++) {                      // siang, senja, malam, pagi
      mc_game_new(&G, 7u + (uint32_t)t, t & 1); G.p.tod = 0.25f * t + 0.02f;
      for (int i = 0; i < 40; i++, n++) {
        mc_input_t in; memset(&in, 0, sizeof in);
        in.fwd = 1; in.jump = (i & 15) == 0; in.look_dx = 0.09f; in.look_dy = i < 20 ? 0.02f : -0.02f;
        mc_update(&G, &in, 0.033f); mc_gfx_light(&GF, G.p.tod);
        int hit[3], prv[3]; const int has = mc_pick(&G.w, &G.p, hit, prv, NULL);
        mc_frame(&G, &GF, fb, sc, has, hit);
        if (sc == 1) { mc_frame_hd(&G, &GF, hd, fb, has, hit); mc_hud_hd_end(hd, fb); }   // MC_GPU_V1: ikut diprofil PGO
      }
    }
  printf("bench: %d frame, rata-rata %.2f ms\n", n, (now_s() - a) * 1000.0 / n);
  return 0;
}

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "-bench")) return bench();
  uint32_t seed = 1; int mode = 0;
  for (int i = 1; i + 1 < argc; i++) {
    if (!strcmp(argv[i], "-hs")) opt_gpio = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-spihz")) opt_hz = (uint32_t)strtoul(argv[i + 1], NULL, 0);
    else if (!strcmp(argv[i], "-spidev")) opt_dev = argv[i + 1];
    else if (!strcmp(argv[i], "-scale")) opt_scale = atoi(argv[i + 1]) == 2 ? 2 : 1;
    else if (!strcmp(argv[i], "-fps")) opt_fps = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-look")) opt_look = (float)atof(argv[i + 1]);
    else if (!strcmp(argv[i], "-tod")) opt_tod = (float)atof(argv[i + 1]);
    else if (!strcmp(argv[i], "-seed")) seed = (uint32_t)strtoul(argv[i + 1], NULL, 0);
    else if (!strcmp(argv[i], "-slot")) opt_slot = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-mode")) mode = atoi(argv[i + 1]) ? 1 : 0;       // hanya untuk dunia baru: 0 survival, 1 kreatif
  }
  for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "-nosparse")) vtx_use_sparse = 0; if (!strcmp(argv[i], "-auto")) opt_auto = 1; if (!strcmp(argv[i], "-noauto")) opt_auto = 0; if (!strcmp(argv[i], "-perf")) opt_perf = 1; if (!strcmp(argv[i], "-noperf")) opt_perf = 0; }
  if (opt_fps < 5) opt_fps = 5; if (opt_fps > 60) opt_fps = 60;
  if (opt_slot < 1 || opt_slot > MC_NWORLD) opt_slot = 1;

  ql_init(); if (opt_perf) perf_enable();
  mc_gfx_init(&GF);
  open_world(opt_slot, mode, seed);
  if (opt_tod >= 0.0f && opt_tod < 1.0f) G.p.tod = opt_tod;
  vtx_hd_rle = 1;                                    // MC_GPU_V1: padatkan paket HD
  if (vtx_open(opt_dev, opt_hz, opt_gpio) < 0) { fprintf(stderr, "link SPI gagal dibuka\n"); return 1; }
  pthread_create(&tx_thr, NULL, tx_thread, NULL);

  static uint8_t fb[MC_OUT_W * MC_OUT_H];
  static uint8_t hdfb[MC_HD_W * MC_HD_H];
  double period = 1.0 / opt_fps;
  int cur_scale = opt_scale, lvl = opt_scale == 2 ? 3 : 0;   // -scale 1 = tajam, turun sendiri kalau render tak kekejar (kecuali -noauto)
  double t_next = now_s();                          // tenggat frame absolut: irama tetap walau satu frame telat
  double t_prev = now_s(), t_stat = t_prev, t_save = t_prev, t_hold = 0, render_acc = 0, ema = 0; unsigned render_n = 0, sent0 = 0;
  uint16_t prev_btn = 0; uint8_t prev_wpn = 0, prev_slot = 0; double t_menu = -9, nx_u = 0, nx_d = 0, nx_l = 0, nx_r = 0; int fire_lock = 0;
  uint8_t tap_last = 255; double use_pend = -1, use_lock = 0, tap_t = -9;   // MC_TOUCHMENU_V1

  for (;;) {
    const double t0 = now_s(); float dt = (float)(t0 - t_prev); t_prev = t0;
    if (lt_step == -1 && access(".update/LINKTEST", F_OK) == 0 && ever_ok) { remove(".update/LINKTEST"); remove(".update/linktest.txt"); vtx_use_sparse = 0; lt_start(0, t0); }
    lt_tick(t0);
    const uint16_t b = vtx_buttons; const uint8_t wpn = vtx_wpn & 3, slot = vtx_slot;
    if (b & BTN_QUIT) quit_now("S3 minta keluar");
    if (!t_ok) t_ok = t0;
    if (t0 - t_ok > (ever_ok ? 4.0 : 25.0)) quit_now("link ke S3 putus, mc berhenti");

    const uint16_t rise = b & ~prev_btn; const uint8_t wrise = wpn & ~prev_wpn;
    prev_btn = b; prev_wpn = wpn;
    if (rise & BTN_QSAVE) save_world();
    if (rise & BTN_QLOAD) { char p[64]; slot_path(G.slot, p, sizeof p); if (mc_load(p, &G) == 0) printf("dunia dimuat\n"); else printf("belum ada simpanan\n"); }

    // pilih slot hotbar: ketukan BARU pada slot (HP mengirim pulsa; HP lama mengirim nilai tetap = hanya ketukan pertama terbaca)
    if (slot >= 1 && slot <= MC_HOT && slot != prev_slot) {
      if (!G.menu && G.p.sel == slot - 1) mc_menu_event(&G, MC_EV_TOGGLE);        // ketuk slot yang sudah aktif = buka inventaris
      else G.p.sel = slot - 1;
    }
    if (slot != prev_slot && slot == 0) prev_slot = 0; else prev_slot = slot;
    if ((rise & BTN_MENU) && !G.menu) {                                            // tombol jeda: ganti slot; dua kali cepat = buka inventaris
      if (t0 - t_menu < 0.4) { mc_menu_event(&G, MC_EV_TOGGLE); t_menu = -9; }
      else { G.p.sel = (G.p.sel + 1) % MC_HOT; t_menu = t0; }
    }

    {   // MC_TOUCHMENU_V1: ketukan baru dari HP (layar 480x320 -> frame 320x200). Di luar menu ketukan tetap = taruh blok lewat BTN_USE.
      const uint8_t ts = __atomic_load_n(&vtx_tapseq, __ATOMIC_ACQUIRE);
      if (tap_last == 255) tap_last = ts;                                          // sinkron sekali: ketukan lama dari sesi sebelumnya tidak dijalankan
      else if (ts != tap_last) {
        tap_last = ts;
        if (ts && G.menu) {
          mc_menu_tap(&G, (int)vtx_tapx * 2 / 3, (int)vtx_tapy * 5 / 8);
          tap_t = t0; if (!G.menu) use_lock = t0 + 0.4;                            // menu baru ditutup oleh ketukan: jangan taruh blok dari pulsa USE yang sama
        }
      }
    }
    mc_input_t in; memset(&in, 0, sizeof in);
    if (G.menu) {
      if (nav_rep((b & (BTN_UP)) != 0, t0, &nx_u)) mc_menu_event(&G, MC_EV_UP);
      if (nav_rep((b & (BTN_DOWN)) != 0, t0, &nx_d)) mc_menu_event(&G, MC_EV_DOWN);
      if (nav_rep((b & (BTN_SLEFT | BTN_LEFT)) != 0, t0, &nx_l)) mc_menu_event(&G, MC_EV_LEFT);
      if (nav_rep((b & (BTN_SRIGHT | BTN_RIGHT)) != 0, t0, &nx_r)) mc_menu_event(&G, MC_EV_RIGHT);
      if (wrise & 1) mc_menu_event(&G, MC_EV_LEFT);
      if (wrise & 2) mc_menu_event(&G, MC_EV_RIGHT);
      if (rise & BTN_USE) { if (vtx_tapcap) use_pend = t0; else mc_menu_event(&G, MC_EV_OK); }   // MC_TOUCHMENU_V1: HP baru: USE dari ketukan layar ditunda 0,1 dtk dan dibuang kalau koordinatnya ikut datang
      if (use_pend >= 0 && t0 - use_pend >= 0.1) { if (tap_t < use_pend - 0.3) mc_menu_event(&G, MC_EV_OK); use_pend = -1; }
      if (rise & BTN_OK) mc_menu_event(&G, MC_EV_TAB);
      if (rise & (BTN_FIRE | BTN_MENU)) { mc_menu_event(&G, MC_EV_CLOSE); fire_lock = 1; }
      {   // MC_MENU_DRAG_V1: geser jari di menu = pindah kursor / ganti tab (dulu geseran dibuang). Satuan = piksel layar HP (baris menu x 1,5).
        static double dgx = 0, dgy = 0, t_mv = 0;
        const int mx = __atomic_exchange_n(&vtx_mouse_acc, 0, __ATOMIC_RELAXED), my = __atomic_exchange_n(&vtx_mouse_y_acc, 0, __ATOMIC_RELAXED);
        if (mx || my) {
          if (t0 - t_mv > 0.3) dgx = dgy = 0;                       // jari baru: buang sisa geseran lama
          t_mv = t0; dgx += mx; dgy += my;
          if (dgx > 400.0) dgx = 400.0; else if (dgx < -400.0) dgx = -400.0;
          if (dgy > 400.0) dgy = 400.0; else if (dgy < -400.0) dgy = -400.0;
        }
        const double sy = (G.mtab == 0 || G.mtab == 3) ? 36.0 : (G.mtab == 1 ? 32.0 : 27.0);
        while (dgy <= -sy) { mc_menu_event(&G, MC_EV_DOWN); dgy += sy; }   // jari naik = kursor turun
        while (dgy >=  sy) { mc_menu_event(&G, MC_EV_UP);   dgy -= sy; }
        if (G.mtab == 0 || G.mtab == 3) {
          while (dgx <= -48.0) { mc_menu_event(&G, MC_EV_RIGHT); dgx += 48.0; }
          while (dgx >=  48.0) { mc_menu_event(&G, MC_EV_LEFT);  dgx -= 48.0; }
        } else if (dgx <= -90.0) { mc_menu_event(&G, MC_EV_TAB);     dgx = dgy = 0; }
        else if (dgx >=  90.0)   { mc_menu_event(&G, MC_EV_TABPREV); dgx = dgy = 0; }
      }
    } else {
      nx_u = nx_d = nx_l = nx_r = 0;
      if (wrise & 2) G.p.sel = (G.p.sel + 1) % MC_HOT;
      if (wrise & 1) G.p.sel = (G.p.sel + MC_HOT - 1) % MC_HOT;
      const int look = (b & BTN_MAP) != 0;            // tombol fisik: tahan MAP + atas/bawah = dongak/tunduk
      if (b & BTN_UP)    { if (look) in.pitch += 1; else in.fwd += 1; }
      if (b & BTN_DOWN)  { if (look) in.pitch -= 1; else in.fwd -= 1; }
      if (b & BTN_LEFT)  in.turn -= 1;
      if (b & BTN_RIGHT) in.turn += 1;
      if (b & BTN_SLEFT) in.side -= 1;
      if (b & BTN_SRIGHT) in.side += 1;
      in.jump = (b & BTN_OK) != 0; in.brk = (b & BTN_FIRE) != 0 && !fire_lock; in.place = (b & BTN_USE) != 0 && t0 >= use_lock; in.sprint = (b & BTN_RUN) != 0;
      int dx = __atomic_exchange_n(&vtx_mouse_acc, 0, __ATOMIC_RELAXED);
      if (dx > 4000) dx = 4000; else if (dx < -4000) dx = -4000;
      in.look_dx = dx * opt_look;
      int dyy = __atomic_exchange_n(&vtx_mouse_y_acc, 0, __ATOMIC_RELAXED);
      if (dyy > 4000) dyy = 4000; else if (dyy < -4000) dyy = -4000;
      in.look_dy = -dyy * opt_look;                  // geser ke bawah = menunduk
    }
    if (!(b & BTN_FIRE)) fire_lock = 0;

    mc_update(&G, &in, dt);
    if (G.req) {                                     // permintaan dari menu pengaturan
      const int rq = G.req, arg = G.req_arg; G.req = MC_REQ_NONE;
      if (rq == MC_REQ_SAVE) { save_world(); mc_msg(&G, "DUNIA TERSIMPAN"); }
      else if (rq == MC_REQ_SLOT) { const int md = G.mode; save_world(); open_world(arg, md, fresh_seed()); G.menu = 0; mc_msg(&G, "DUNIA DIMUAT"); }
      else if (rq == MC_REQ_NEW) { const int md = G.mode, sl = G.slot; mc_game_new(&G, fresh_seed(), md); mc_starter_house(&G); G.slot = sl; save_world(); mc_msg(&G, "DUNIA BARU"); }
    }
    mc_gfx_light(&GF, G.p.tod);                      // palet siang-malam (hanya dibangun ulang kalau berubah; dikirim bersama frame)
    int hit[3], prv[3];
    const int has = !G.menu && !G.p.dead && mc_pick(&G.w, &G.p, hit, prv, NULL);
    const double r0 = now_s();
    const int hd = (vtx_caps & VTX_CAP_HD) != 0;   // MC_GPU_V1: HP meminta 480x320 (mode AGPU)
    mc_gpu_full = hd && access("/tmp/mc_full", F_OK) == 0;   // MC_GPU_V2
    mc_gpu_turbo = hd && access(".update/mc_turbo", F_OK) == 0;   // MC_TURBO_V1
    period = 1.0 / (mc_gpu_turbo && opt_fps < 45 ? 45 : opt_fps);   // MC_TURBO_FPS_V1: batas 45 FPS khusus Turbo
    if (hd) mc_frame_hd(&G, &GF, hdfb, fb, has, hit);
    else mc_frame(&G, &GF, fb, cur_scale, has, hit);
    const double rd = now_s() - r0; render_acc += rd; render_n++;
    {                                                // MC_TRI_V1: fps + waktu render di layar
      static double f0, ms; static int fn; static char ft[32];
      fn++; ms += rd * 1000.0;
      if (r0 - f0 >= 1.0) { snprintf(ft, sizeof ft, "%d FPS %d MS", (int)(fn / (r0 - f0) + 0.5), (int)(ms / fn + 0.5)); f0 = r0; fn = 0; ms = 0; }
      if (!G.menu) mc_text(fb, 110, 3, ft, MC_UI_WHITE, 1, 1);
    }
    if (hd) mc_hud_hd_end(hdfb, fb);
    ema = ema == 0 ? rd : ema * 0.9 + rd * 0.1;

    pthread_mutex_lock(&mu);
    const int w = (sending == 0) ? 1 : 0;
    ready = -1;
    pthread_mutex_unlock(&mu);
    slot_hd[w] = hd;
    memcpy(slot_pix[w], hd ? hdfb : fb, hd ? sizeof hdfb : sizeof fb);
    memcpy(slot_pal[w], GF.pal565, sizeof GF.pal565);
    pthread_mutex_lock(&mu); ready = w; pthread_cond_signal(&cv); pthread_mutex_unlock(&mu);

    const double t1 = now_s();
    if (vtx_caps & VTX_CAP_HD) mc_set_view(MC_MAXT);   // MC_AGPU_JARAK_V1: AGPU selalu jarak penuh (32), tak pernah turun ke 22
    else if (!opt_auto && mc_tri_on && t1 > t_hold) {  // MC_TRI_V2: jarak pandang menyesuaikan (22..32) supaya fps stabil
      if (ema > 0.042 && mc_view_maxt > 22.0f) { mc_set_view(mc_view_maxt - 2.0f); t_hold = t1 + 1.5; }
      else if (ema < 0.027 && mc_view_maxt < 32.0f) { mc_set_view(mc_view_maxt + 2.0f); t_hold = t1 + 3.0; }
    }
    const int lvl_min = opt_scale == 2 ? 3 : 0;      // -scale 2 (ringan) tak pernah naik ke resolusi penuh, tapi jarak pandangnya ikut menyesuaikan
    if (opt_auto && t1 > t_hold) {   // tangga kualitas (lihat QL): turun cepat (2 dtk), naik hati-hati (6 dtk)
      if (lvl < NQL - 1 && ema > period * 0.85) {
        ema *= QL[lvl + 1].cost / QL[lvl].cost; lvl++; t_hold = t1 + 2.0;
        cur_scale = QL[lvl].scale; mc_set_view(QL[lvl].maxt); printf("render lambat -> scale %d, jarak %.0f\n", cur_scale, QL[lvl].maxt);
      } else if (lvl > lvl_min && ema * (QL[lvl - 1].cost / QL[lvl].cost) < period * 0.65) {
        ema *= QL[lvl - 1].cost / QL[lvl].cost; lvl--; t_hold = t1 + 6.0;
        cur_scale = QL[lvl].scale; mc_set_view(QL[lvl].maxt); printf("render kuat -> scale %d, jarak %.0f\n", cur_scale, QL[lvl].maxt);
      }
    }
    if (t1 - t_save > 120.0) { t_save = t1; save_world(); }
    if (t1 - t_stat >= 2.0) {
      int nm = 0; for (int i = 0; i < MC_MAXMOB; i++) if (G.mob[i].type) nm++;
      printf("render=%.1f ms (%u fps) scale=%d jarak=%.0f  kirim=%.1f fps  S3 tampil=%u fps  gagal=%u  pos=%.1f,%.1f,%.1f hari=%.2f hp=%.0f mob=%d %s%s%s%s\n",
             render_n ? render_acc / render_n * 1000.0 : 0.0, (unsigned)(render_n / (t1 - t_stat)), cur_scale, mc_view_maxt, (sent - sent0) / (t1 - t_stat),
             vtx_s3_fps, fail, G.p.x, G.p.y, G.p.z, G.p.tod, G.p.hp, nm, G.mode ? "[kreatif]" : "[survival]", G.p.swim ? " [air]" : "",
             (vtx_caps & VTX_CAP_SPARSE) && vtx_use_sparse ? " [jarang]" : "", (vtx_caps & VTX_CAP_MOUSE) ? " [mouse]" : "");
      printf("mode=%s\n", !(vtx_caps & VTX_CAP_HD) ? "BAWAAN 320x200" : mc_gpu_full ? "AGPU 480x320" : mc_gpu_turbo ? "AGPU TURBO 320x214" : "AGPU 400x264");   // MC_GPU_V2
      printf("link: rusak ke HP=%u  rusak dari HP=%u  paket=%u\n", vtx_s3_drop, vtx_rx_bad, (unsigned)vtx_pkts);   // LFX_BAD_V1
      printf("susun muka=%.1f ms/frame (%s)\n", render_n ? mc_tri_build_ms / render_n : 0.0, mc_tri_on ? "segitiga" : "lama"); mc_tri_build_ms = 0;
      fflush(stdout); t_stat = t1; render_acc = 0; render_n = 0; sent0 = sent;
    }
    t_next += period; if (t_next < t1 - period) t_next = t1;   // telat > 1 frame: mulai irama baru, jangan kejar-kejaran
    const double left = t_next - now_s();
    if (left > 0.0005) usleep((useconds_t)(left * 1e6));
  }
}
