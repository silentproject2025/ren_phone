#define _GNU_SOURCE
// webview.c -- browser teks di Luckfox, tampil di ESP32-S3 lewat jalur video SPI (WEB_LFX_V1).
// Frame 320x200 berpalet dikirim dengan vtx.h (sama seperti Doom/Minecraft). Halaman datang dari S3 lewat splweb.h:
//   Luckfox -> S3: frame 'U' (GET url / ack)     S3 -> Luckfox: potongan halaman di ekor frame INPUT.
// Cross: make CC=arm-linux-gnueabihf-gcc LDFLAGS=-static
// Uji tanpa perangkat: ./webview -nospi -f halaman.html -keys "dnno" -dump hasil.ppm   (lihat README.md)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <pthread.h>
#include "splweb.h"

static web_rx_t g_rx;                                    // diisi oleh hook di utas pengirim
static void web_hook(const uint8_t* p, uint16_t len);
#define VTX_RX_HOOK(p, l) web_hook((p), (l))
#include "vtx.h"
#include "webdraw.h"
#include "webimg.h"

static const char* opt_dev = "/dev/spidev0.0";
static uint32_t opt_hz = 40000000;
static int opt_gpio = 54, opt_fps = 15, opt_kb = 768, opt_nospi = 0, opt_dragsign = 1;
static const char *opt_file = NULL, *opt_base = "https://local/", *opt_url = "https://example.com/", *opt_dump = NULL, *opt_keys = NULL, *opt_pages = NULL;

// ---------------- penerimaan halaman ----------------
static uint8_t* pagebuf; static uint32_t pagecap;
static char g_url[WT_URLMAX]; static volatile uint16_t g_id; static volatile int g_final_acks;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;

static void web_hook(const uint8_t* p, uint16_t len) {
  web_chunk_t c;
  if (web_parse_chunk(p, len, &c)) (void)web_rx_feed(&g_rx, &c);
}

// ---------------- pengiriman: video + frame 'U' dari satu utas (satu jalur SPI) ----------------
static uint8_t slot_pix[2][VF_W * VF_H]; static uint16_t slot_pal[2][256];
static int ready = -1, last_slot = -1, sending = -1;
static volatile unsigned sent, fail; static volatile double t_ok; static volatile int ever_ok;

static void wv_parse_input(const uint8_t* rx) {          // sama dengan blok INPUT di vtx_send, untuk balasan frame 'U'
  sl_hdr_t h;
  if (sl_open(rx, &h) != SL_OK || h.type != SL_T_INPUT || h.len < 8) return;
  vtx_buttons = sl_get16(rx + SL_HDR); vtx_s3_fps = sl_get16(rx + SL_HDR + 2); vtx_s3_drop = sl_get32(rx + SL_HDR + 4);
  if (h.len >= 12) { __atomic_fetch_add(&vtx_mouse_acc, (int32_t)(int16_t)sl_get16(rx + SL_HDR + 8), __ATOMIC_RELAXED); vtx_caps = sl_get16(rx + SL_HDR + 10); } else vtx_caps = 0;
  if (h.len >= 22) { vtx_slot = rx[SL_HDR + 19]; __atomic_fetch_add(&vtx_mouse_y_acc, (int32_t)(int16_t)sl_get16(rx + SL_HDR + 20), __ATOMIC_RELAXED); }
  web_hook(rx + SL_HDR, h.len);
}
static int send_wreq(uint16_t id, uint8_t op, uint32_t ack, const char* url) {
  static uint8_t tx[SL_FRAME], rx[SL_FRAME];
  const uint16_t l = web_pack_req(tx + SL_HDR, id, op, ack, url);
  sl_seal(tx, SL_T_WREQ, 1, ++vtx_seq, 0, l);
  if (hs_wait(200) != 0) return -1;
  struct spi_ioc_transfer tr; memset(&tr, 0, sizeof tr);
  tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx; tr.len = SL_FRAME; tr.speed_hz = vtx_hz; tr.bits_per_word = 8;
  if (ioctl(vtx_fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) return -1;
  wv_parse_input(rx);
  t_ok = now_s(); ever_ok = 1;
  return 0;
}
static void send_video(int s) {
  if (vtx_send(slot_pix[s], slot_pal[s]) == 0) { sent++; t_ok = now_s(); ever_ok = 1; } else fail++;
  pthread_mutex_lock(&mu); sending = -1; pthread_mutex_unlock(&mu);
}
static int take_slot(int allow_last) {                    // ambil frame baru (atau ulangi yang terakhir) dan tandai sedang dikirim
  pthread_mutex_lock(&mu);
  int s = ready >= 0 ? ready : (allow_last ? last_slot : -1);
  ready = -1; if (s >= 0) sending = s;
  pthread_mutex_unlock(&mu);
  return s;
}

static void* tx_thread(void* a) {
  (void)a; double t_video = 0;
  for (;;) {
    const int st = __atomic_load_n(&g_rx.state, __ATOMIC_ACQUIRE);
    const int fin = (st == WRX_DONE || st == WRX_ERR);
    if (st == WRX_RECV || (fin && g_final_acks < 3)) {   // transaksi 'U' beruntun: tiap transaksi juga membawa satu potongan dari S3
      char url[WT_URLMAX]; pthread_mutex_lock(&mu); memcpy(url, g_url, sizeof url); const uint16_t id = g_id; pthread_mutex_unlock(&mu);
      const uint32_t got = g_rx.got;
      const int r = (st == WRX_RECV && got == 0) ? send_wreq(id, WOP_GET, 0, url) : send_wreq(id, WOP_ACK, web_rx_ack(&g_rx), NULL);
      if (r == 0 && fin) g_final_acks++;
      if (r != 0) usleep(300);
      if (now_s() - t_video > 0.12) {                      // jaga link video tetap hidup selama memuat
        const int s = take_slot(1);
        if (s >= 0) { send_video(s); t_video = now_s(); }
      }
      continue;
    }
    pthread_mutex_lock(&mu);
    if (ready < 0) { struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_nsec += 100 * 1000000L; if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; } pthread_cond_timedwait(&cv, &mu, &ts); }
    pthread_mutex_unlock(&mu);
    int s = take_slot(0);
    if (s < 0 && now_s() - t_video > 0.25) s = take_slot(1);   // kirim ulang frame terakhir agar S3 tidak mengira link putus
    if (s >= 0) { send_video(s); t_video = now_s(); }
  }
  return NULL;
}

// ---------------- keadaan penampil ----------------
static wt_t PG; static int have_page; static wt_t EMPTY_PG;
static char cur_url[WT_URLMAX], from_url[WT_URLMAX];
static char hist[16][WT_URLMAX]; static int nhist;
static int top, sel, pend_push, loading, fin_wait; static double t_req, t_fin;
static char msg[96]; static int msg_err; static double t_msg;

static void set_msg(const char* m, int err) { snprintf(msg, sizeof msg, "%s", m); msg_err = err; t_msg = now_s(); }
static int max_top(void) { return PG.nlines > WD_ROWS ? PG.nlines - WD_ROWS : 0; }
static void clamp_top(void) { const int m = max_top(); if (top > m) top = m; if (top < 0) top = 0; }
static int link_line(int id) { for (int i = 0; i < PG.nlines; i++) for (int c = 0; c < PG.lines[i].len; c++) if (PG.lines[i].lk[c] == id) return i; return -1; }
static int link_in_view(int id) { const int l = link_line(id); return l >= top && l < top + WD_ROWS; }
static int view_link(int last) {                         // link pertama (atau terakhir) yang sedang terlihat
  int r = 0;
  for (int i = top; i < top + WD_ROWS && i < PG.nlines; i++) for (int c = 0; c < PG.lines[i].len; c++) { const int k = PG.lines[i].lk[c]; if (k) { if (!last) return k; r = k; } }
  return r;
}
static void move_link(int dir) {
  if (PG.nlinks == 0) { set_msg("tidak ada tautan di halaman ini", 0); return; }
  if (sel == 0 || !link_in_view(sel)) { const int v = view_link(dir < 0); if (v) { sel = v; return; } sel = dir > 0 ? 1 : PG.nlinks; }
  else { sel += dir; if (sel < 1) sel = PG.nlinks; if (sel > PG.nlinks) sel = 1; }
  const int l = link_line(sel);
  if (l >= 0 && (l < top || l >= top + WD_ROWS)) { top = l - 3; clamp_top(); }
}

static uint16_t img_pal[256];   // palet UI + palet adaptif gambar
static int img_next, img_busy;   // WEB_IMG_V1: gambar diunduh satu per satu sesudah teks tampil
static void navigate(const char* url, int push) {
  img_busy = 0; img_next = WT_IMGS;
  pthread_mutex_lock(&mu);
  snprintf(g_url, sizeof g_url, "%s", url); g_id++; if (g_id == 0) g_id++;
  pthread_mutex_unlock(&mu);
  snprintf(from_url, sizeof from_url, "%s", cur_url); pend_push = push; loading = 1; fin_wait = 0; t_req = now_s(); g_final_acks = 0;
  __atomic_store_n(&g_rx.state, WRX_IDLE, __ATOMIC_SEQ_CST);
  web_rx_begin(&g_rx, pagebuf, pagecap, g_id);
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  if (opt_nospi) {                                       // tanpa S3: "unduh" dari folder -pages (nama = segmen terakhir URL, "/" = index.html)
    char name[256] = "index.html"; const char* e = strstr(url, "://"); e = e ? strchr(e + 3, '/') : NULL;
    if (e && e[1]) { const char* b = strrchr(e, '/') + 1; if (*b) snprintf(name, sizeof name, "%s", b); }
    char path[600]; snprintf(path, sizeof path, "%s/%s", opt_pages ? opt_pages : ".", name);
    FILE* f = fopen(path, "rb");
    if (!f) { g_rx.state = WRX_ERR; g_rx.status = WS_HTTP; return; }
    const size_t n = fread(pagebuf, 1, pagecap, f); fclose(f);
    g_rx.got = (uint32_t)n; g_rx.state = WRX_DONE; g_final_acks = 3;
  }
}
static void load_page(void) {                            // dipanggil saat state == DONE
  wt_t np; wt_init(&np); wt_parse(&np, (const char*)pagebuf, g_rx.got);
  if (have_page) wt_free(&PG);
  PG = np; have_page = 1;
  if (pend_push && cur_url[0] && !(nhist > 0 && !strcmp(hist[nhist - 1], from_url))) {
    if (nhist == 16) { memmove(hist[0], hist[1], 15 * sizeof hist[0]); nhist--; }
    snprintf(hist[nhist++], sizeof hist[0], "%s", from_url);
  }
  pthread_mutex_lock(&mu); snprintf(cur_url, sizeof cur_url, "%s", g_url); pthread_mutex_unlock(&mu);
  top = 0; sel = 0; loading = 0; img_next = 0;
  set_msg(PG.truncated ? "halaman dipotong (terlalu panjang)" : "", PG.truncated);
}
static void load_error(void) {
  static const char* const why[] = { "gagal", "galat jaringan", "galat HTTP / tidak ditemukan", "halaman terlalu besar", "S3 sibuk" };
  const int s = g_rx.status < 5 ? g_rx.status : 0;
  loading = 0;
  set_msg(why[s], 1);
}
static void img_request(const char* url) {
  pthread_mutex_lock(&mu); snprintf(g_url, sizeof g_url, "%s", url); g_id++; if (g_id == 0) g_id++; pthread_mutex_unlock(&mu);
  g_final_acks = 0; t_req = now_s(); img_busy = 1;
  __atomic_store_n(&g_rx.state, WRX_IDLE, __ATOMIC_SEQ_CST);
  web_rx_begin(&g_rx, pagebuf, pagecap, g_id);
  if (opt_nospi) {
    const char* b = strrchr(url, '/'); char path[600]; snprintf(path, sizeof path, "%.200s/%.300s", opt_pages ? opt_pages : ".", b ? b + 1 : url);
    FILE* f = fopen(path, "rb");
    if (!f) { g_rx.state = WRX_ERR; return; }
    g_rx.got = (uint32_t)fread(pagebuf, 1, pagecap, f); fclose(f); g_rx.state = WRX_DONE; g_final_acks = 3;
  }
}
static void img_poll(double t0) {
  const int st = __atomic_load_n(&g_rx.state, __ATOMIC_ACQUIRE);
  if (img_busy) {
    if (st != WRX_DONE && st != WRX_ERR && t0 - t_req < 30.0) return;
    if (st == WRX_DONE) wi_decode(&PG.img[img_next], pagebuf, (int)g_rx.got);
    if (st == WRX_DONE) wi_quantize(&PG, img_pal);
    img_busy = 0; img_next++; fin_wait = 1; t_fin = t0;
  } else if (have_page && !loading && !fin_wait && img_next < PG.nimg) {
    char out[WT_URLMAX];
    if (wt_resolve(cur_url, PG.img[img_next].src, out, sizeof out)) img_request(out); else img_next++;
  }
}
static void follow(void) {
  if (!have_page || sel < 1 || sel > PG.nlinks) { set_msg("pilih tautan dulu: < >", 0); return; }
  char out[WT_URLMAX];
  if (!wt_resolve(cur_url, PG.href[sel], out, sizeof out)) { set_msg("tautan tidak bisa dibuka", 1); return; }
  navigate(out, 1);
}
static void go_back(void) {
  if (nhist == 0) { set_msg("tidak ada halaman sebelumnya", 0); return; }
  char u[WT_URLMAX]; snprintf(u, sizeof u, "%s", hist[--nhist]); navigate(u, 0);
}

static int nav_rep(int down, double now, double* next) {
  if (!down) { *next = 0; return 0; }
  if (*next == 0) { *next = now + 0.35; return 1; }
  if (now >= *next) { *next = now + 0.08; return 1; }
  return 0;
}
static void quit_now(const char* why) { printf("%s\n", why); fflush(stdout); exit(0); }
static void dump_ppm(const char* path, const uint8_t* fb, const uint16_t* pal) {
  FILE* f = fopen(path, "wb"); if (!f) return;
  fprintf(f, "P6\n%d %d\n255\n", WD_W, WD_H);
  for (int i = 0; i < WD_W * WD_H; i++) { const uint16_t v = pal[fb[i]]; const unsigned char rgb[3] = { (unsigned char)(((v >> 11) & 31) * 255 / 31), (unsigned char)(((v >> 5) & 63) * 255 / 63), (unsigned char)((v & 31) * 255 / 31) }; fwrite(rgb, 1, 3, f); }
  fclose(f);
}
static uint8_t* read_all(const char* path, size_t* n) {
  FILE* f = fopen(path, "rb"); if (!f) return NULL;
  fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET); if (sz < 0) { fclose(f); return NULL; }
  uint8_t* b = (uint8_t*)malloc((size_t)sz + 1); if (!b) { fclose(f); return NULL; }
  *n = fread(b, 1, (size_t)sz, f); fclose(f); b[*n] = 0; return b;
}

int main(int argc, char** argv) {
  for (int i = 1; i < argc; i++) {
    const char* a = argv[i]; const char* v = i + 1 < argc ? argv[i + 1] : NULL;
    if (!strcmp(a, "-nospi")) { opt_nospi = 1; continue; }
    if (!v) break;
    if (!strcmp(a, "-hs")) opt_gpio = atoi(v);
    else if (!strcmp(a, "-spihz")) opt_hz = (uint32_t)strtoul(v, NULL, 0);
    else if (!strcmp(a, "-spidev")) opt_dev = v;
    else if (!strcmp(a, "-fps")) opt_fps = atoi(v);
    else if (!strcmp(a, "-maxkb")) opt_kb = atoi(v);
    else if (!strcmp(a, "-f")) opt_file = v;
    else if (!strcmp(a, "-b")) opt_base = v;
    else if (!strcmp(a, "-u")) opt_url = v;
    else if (!strcmp(a, "-dump")) opt_dump = v;
    else if (!strcmp(a, "-keys")) opt_keys = v;
    else if (!strcmp(a, "-pages")) opt_pages = v;
    else if (!strcmp(a, "-dragsign")) opt_dragsign = atoi(v) < 0 ? -1 : 1;
    else continue;
    i++;
  }
  if (opt_fps < 5) { opt_fps = 5; }
  if (opt_fps > 30) { opt_fps = 30; }
  if (opt_kb < 64) { opt_kb = 64; }
  if (opt_kb > 2048) { opt_kb = 2048; }
  pagecap = (uint32_t)opt_kb * 1024u; pagebuf = (uint8_t*)malloc(pagecap);
  if (!pagebuf) { fprintf(stderr, "RAM kurang untuk penyangga halaman\n"); return 1; }
  wt_init(&PG);
  for (int s = 0; s < 2; s++) wd_palette(slot_pal[s]);
  wd_palette(img_pal);

  if (opt_file) {
    size_t n = 0; uint8_t* b = read_all(opt_file, &n);
    if (!b) { fprintf(stderr, "tidak bisa membaca %s\n", opt_file); return 1; }
    wt_parse(&PG, (const char*)b, n); free(b); have_page = 1;
    snprintf(cur_url, sizeof cur_url, "%s", opt_base); snprintf(g_url, sizeof g_url, "%s", opt_base);
  }
  if (!opt_nospi) {
    if (vtx_open(opt_dev, opt_hz, opt_gpio) < 0) { fprintf(stderr, "link SPI gagal dibuka\n"); return 1; }
    pthread_t th; pthread_create(&th, NULL, tx_thread, NULL);
  }
  if (!opt_file) navigate(opt_url, 0);

  static uint8_t fb[VF_W * VF_H];
  uint16_t prev_btn = 0; uint8_t prev_wpn = 0; double nx_u = 0, nx_d = 0, t_prev = now_s(); int drag_acc = 0; size_t ki = 0; int frame_n = 0;
  for (;;) {
    const double t0 = now_s(); (void)t_prev; t_prev = t0;
    uint16_t b = vtx_buttons;
    if (opt_nospi) {                                     // masukan skrip: satu karakter = satu ketukan tombol
      b = 0;
      if (opt_keys) {
        const char k = opt_keys[ki++];
        if (!k) { if (opt_dump) dump_ppm(opt_dump, fb, img_pal); return 0; }
        switch (k) { case 'd': b = BTN_DOWN; break; case 'u': b = BTN_UP; break; case 'n': b = BTN_SRIGHT; break; case 'p': b = BTN_SLEFT; break;
                     case 'o': b = BTN_OK; break; case 'b': b = BTN_USE; break; case 'f': b = BTN_FIRE; break; case 'g': b = BTN_MENU; break; case 'q': b = BTN_QUIT; break; default: break; }
      } else return 0;
      prev_btn = 0;
    } else {
      if (!t_ok) t_ok = t0;
      if (t0 - t_ok > (ever_ok ? 4.0 : 25.0)) quit_now("link ke S3 putus, webview berhenti");
    }
    if (b & BTN_QUIT) quit_now("S3 minta keluar");
    const uint16_t rise = b & ~prev_btn; prev_btn = b;
    const uint8_t wpn = opt_nospi ? 0 : (uint8_t)(vtx_wpn & 3), wrise = (uint8_t)(wpn & ~prev_wpn); prev_wpn = wpn;   // tombol < > di tata letak Minecraft

    // status unduhan
    const int st = __atomic_load_n(&g_rx.state, __ATOMIC_ACQUIRE);
    if (loading && st == WRX_DONE) { load_page(); fin_wait = 1; t_fin = t0; }
    else if (loading && st == WRX_ERR) { load_error(); fin_wait = 1; t_fin = t0; }
    else if (loading && st == WRX_RECV && !opt_nospi && g_rx.got == 0 && t0 - t_req > 30.0) {   // WEB_S3_V1: unduhan HTTPS di S3 bisa lebih dari 15 dtk
       loading = 0; __atomic_store_n(&g_rx.state, WRX_IDLE, __ATOMIC_SEQ_CST); set_msg("S3 tidak menjawab (firmware belum mendukung web?)", 1); }

    if (fin_wait && (g_final_acks >= 3 || t0 - t_fin > 1.0)) { fin_wait = 0; __atomic_store_n(&g_rx.state, WRX_IDLE, __ATOMIC_SEQ_CST); }   // S3 sudah tahu halaman selesai

    img_poll(t0);

    if (!loading) {
      const int step = (b & BTN_RUN) ? 6 : 1;
      if (opt_nospi ? (rise & BTN_UP) : nav_rep((b & BTN_UP) != 0, t0, &nx_u)) { top -= step; clamp_top(); }
      if (opt_nospi ? (rise & BTN_DOWN) : nav_rep((b & BTN_DOWN) != 0, t0, &nx_d)) { top += step; clamp_top(); }
      if (rise & BTN_FIRE) { top += WD_ROWS - 2; clamp_top(); }
      if (rise & BTN_MENU) { top -= WD_ROWS - 2; clamp_top(); }
      if ((rise & (BTN_SRIGHT | BTN_RIGHT)) || (wrise & 2)) move_link(1);
      if ((rise & (BTN_SLEFT | BTN_LEFT)) || (wrise & 1)) move_link(-1);
      if (rise & BTN_OK) follow();
      if (rise & BTN_USE) go_back();
      const int dy = __atomic_exchange_n(&vtx_mouse_y_acc, 0, __ATOMIC_RELAXED); (void)__atomic_exchange_n(&vtx_mouse_acc, 0, __ATOMIC_RELAXED);
      drag_acc += dy * opt_dragsign;                     // geser jari ke bawah = isi halaman turun (gulir alami)
      while (drag_acc >= WD_LH) { top--; drag_acc -= WD_LH; }
      while (drag_acc <= -WD_LH) { top++; drag_acc += WD_LH; }
      clamp_top();
    } else { (void)__atomic_exchange_n(&vtx_mouse_y_acc, 0, __ATOMIC_RELAXED); (void)__atomic_exchange_n(&vtx_mouse_acc, 0, __ATOMIC_RELAXED); }

    // bilah status
    char left[160], right[16] = "";
    int err = 0;
    if (loading) { snprintf(left, sizeof left, "Memuat %.100s  %u KB", g_url, (unsigned)(g_rx.got / 1024)); }
    else if (msg[0] && t0 - t_msg < 4.0) { snprintf(left, sizeof left, "%s", msg); err = msg_err; }
    else if (have_page && sel >= 1 && sel <= PG.nlinks) { char o[WT_URLMAX]; snprintf(left, sizeof left, "%.150s", wt_resolve(cur_url, PG.href[sel], o, sizeof o) ? o : PG.href[sel]); }
    else snprintf(left, sizeof left, "%.150s", have_page && PG.title[0] ? PG.title : cur_url);
    if (have_page && PG.nlines) snprintf(right, sizeof right, "%d%%", (top + WD_ROWS >= PG.nlines) ? 100 : (top + WD_ROWS) * 100 / PG.nlines);
    wd_draw(fb, have_page ? &PG : &EMPTY_PG, top, sel, left, right, err);
    if (opt_nospi) {
      if (opt_dump && opt_keys && getenv("WV_DUMP_EACH")) { char p[512]; snprintf(p, sizeof p, "%s.%03d.ppm", opt_dump, frame_n); dump_ppm(p, fb, slot_pal[0]); }
      if (getenv("WV_TRACE")) printf("f%d top=%d sel=%d nhist=%d loading=%d lines=%d url=%s msg=%s\n", frame_n, top, sel, nhist, loading, have_page ? PG.nlines : 0, cur_url, msg);
      frame_n++; continue;
    }
    pthread_mutex_lock(&mu);
    const int w = sending == 0 ? 1 : (sending == 1 ? 0 : (last_slot == 0 ? 1 : 0));   // jangan menimpa slot yang sedang dikirim
    memcpy(slot_pix[w], fb, sizeof fb); memcpy(slot_pal[w], img_pal, sizeof img_pal); ready = w; last_slot = w;
    pthread_cond_signal(&cv); pthread_mutex_unlock(&mu);
    usleep((useconds_t)(1000000 / opt_fps));
  }
}
