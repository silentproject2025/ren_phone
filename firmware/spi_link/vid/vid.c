// vid.c -- pemutar video (mp4/mkv/avi, H.264) untuk Luckfox, layar di ESP32-S3 lewat SPI.   // VID_LFX_V1
//   ./vid -f /path/video.mp4 [-ff /path/ffmpeg] [-fps 15] [-ss 0] [-hs 54] [-spihz 40000000]
// Decode dilakukan program `ffmpeg` terpisah (build kecil, H.264 saja) lewat pipa: tidak ada pustaka yang di-link,
// jadi mudah diganti/diupdate. Tanpa suara. Tombol dari HP (vframe.h): OK = jeda, kiri/kanan = mundur/maju 10 dtk, atas = putar 90, QUIT = keluar.
// Palet tetap (kubus 6x7x6 + dither Bayer) supaya palet tidak berubah antar-frame dan mode frame jarang tetap hemat.
#define _GNU_SOURCE
#include <string.h>
#include <signal.h>
#include <fcntl.h>
#include <pthread.h>
#include "vtx.h"

#define SRC_W VF_W
#define SRC_H VF_H
#define SRC_BYTES (SRC_W * SRC_H * 2)

static uint16_t pal[256];
static uint8_t  out_pix[VF_W * VF_H];
static volatile sig_atomic_t stop;

// VID_HALUS_V1: palet 256 warna mengikuti isi video (median cut), diganti hanya saat adegan berubah.
static const uint8_t bayer[4][4] = { {0,8,2,10}, {12,4,14,6}, {3,11,1,9}, {15,7,13,5} };
static int16_t  lut[32768];              // warna RGB555 -> indeks palet (-1 = belum dicari)
static uint32_t hist[32768];
static uint16_t keys[32768];
static uint8_t  pr[256], pg[256], pb[256];
static int      npal, sort_ch, since_pal;
typedef struct { int lo, n; uint32_t pix; int range, ch; } box_t;

static int chan(uint16_t k, int c) { return (k >> (10 - 5 * c)) & 31; }
static int cmp_key(const void* a, const void* b) { return chan(*(const uint16_t*)a, sort_ch) - chan(*(const uint16_t*)b, sort_ch); }
static void box_stat(box_t* b) {
  int mn[3] = {31, 31, 31}, mx[3] = {0, 0, 0}; b->pix = 0;
  for (int i = b->lo; i < b->lo + b->n; i++) {
    b->pix += hist[keys[i]];
    for (int c = 0; c < 3; c++) { const int v = chan(keys[i], c); if (v < mn[c]) mn[c] = v; if (v > mx[c]) mx[c] = v; }
  }
  b->range = 0; b->ch = 0;
  for (int c = 0; c < 3; c++) if (mx[c] - mn[c] > b->range) { b->range = mx[c] - mn[c]; b->ch = c; }
}
static int key_of(uint16_t c) { return ((c >> 11) << 10) | (((c >> 6) & 31) << 5) | (c & 31); }

static void build_palette(const uint16_t* src) {
  int nk = 0, nb = 1; box_t box[256];
  memset(hist, 0, sizeof hist);
  for (int i = 0; i < SRC_W * SRC_H; i++) if (!hist[key_of(src[i])]++) keys[nk++] = (uint16_t)key_of(src[i]);
  box[0].lo = 0; box[0].n = nk; box_stat(&box[0]);
  while (nb < 256) {
    int best = -1; double score = 0;
    for (int i = 0; i < nb; i++) { const double s = (double)box[i].range * box[i].pix; if (box[i].n > 1 && s > score) { score = s; best = i; } }
    if (best < 0) break;
    box_t* b = &box[best];
    sort_ch = b->ch; qsort(keys + b->lo, (size_t)b->n, 2, cmp_key);
    uint32_t acc = 0; int cut = 1;
    for (; cut < b->n - 1; cut++) { acc += hist[keys[b->lo + cut - 1]]; if (acc >= b->pix / 2) break; }
    box[nb].lo = b->lo + cut; box[nb].n = b->n - cut; b->n = cut;
    box_stat(b); box_stat(&box[nb]); nb++;
  }
  memset(pal, 0, sizeof pal);
  for (int i = 0; i < nb; i++) {
    uint64_t s[3] = {0, 0, 0}, n = 0;
    for (int j = box[i].lo; j < box[i].lo + box[i].n; j++) {
      const uint32_t h = hist[keys[j]]; n += h;
      for (int c = 0; c < 3; c++) s[c] += (uint64_t)h * chan(keys[j], c);
    }
    if (!n) n = 1;
    pr[i] = (uint8_t)((s[0] * 255 + n * 31 / 2) / (n * 31));
    pg[i] = (uint8_t)((s[1] * 255 + n * 31 / 2) / (n * 31));
    pb[i] = (uint8_t)((s[2] * 255 + n * 31 / 2) / (n * 31));
    pal[i] = (uint16_t)((pr[i] >> 3) << 11 | (pg[i] >> 2) << 5 | (pb[i] >> 3));
  }
  npal = nb; since_pal = 0; memset(lut, -1, sizeof lut);
}
static int nearest(int r, int g, int b) {
  const int k = (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3);
  if (lut[k] < 0) {
    int best = 0, bd = 1 << 30;
    for (int i = 0; i < npal; i++) {
      const int dr = r - pr[i], dg = g - pg[i], db = b - pb[i], d = 2 * dr * dr + 4 * dg * dg + db * db;
      if (d < bd) { bd = d; best = i; }
    }
    lut[k] = (int16_t)best;
  }
  return lut[k];
}
// rata-rata selisih warna sampel terhadap palet sekarang (besar = adegan sudah berubah)
static int pal_error(const uint16_t* src) {
  long sum = 0; int n = 0;
  for (int i = 0; i < SRC_W * SRC_H; i += 37, n++) {
    const uint16_t c = src[i];
    const int r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31, p = nearest(r, g, b);
    sum += abs(r - pr[p]) + abs(g - pg[p]) + abs(b - pb[p]);
  }
  return (int)(sum / n);
}
static void convert(const uint8_t* src8) {
  const uint16_t* src = (const uint16_t*)src8;
  since_pal++;
  if (!npal || (since_pal > 8 && pal_error(src) > 20) || (since_pal > 90 && pal_error(src) > 14)) build_palette(src);
  for (int y = 0; y < SRC_H; y++) {
    const uint16_t* s = src + y * SRC_W; uint8_t* d = out_pix + y * VF_W;
    for (int x = 0; x < SRC_W; x++) {
      const uint16_t c = s[x];
      const int dd = (bayer[y & 3][x & 3] - 7) / 2;          // dither tipis supaya gradasi kulit tidak berpita
      int r = (c >> 11) * 255 / 31 + dd, g = ((c >> 5) & 63) * 255 / 63 + dd, b = (c & 31) * 255 / 31 + dd;
      r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
      d[x] = (uint8_t)nearest(r, g, b);
    }
  }
}

// ---- pengirim SPI di thread sendiri (frame lama ditimpa kalau masih sibuk) ----
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static uint8_t  q_pix[VF_W * VF_H], s_pix[VF_W * VF_H];
static int pending;
static volatile double t_ok; static volatile int ever_ok;
static volatile unsigned sent;
static void* tx_thread(void* a) {
  (void)a;
  for (;;) {
    pthread_mutex_lock(&mu);
    while (!pending) pthread_cond_wait(&cv, &mu);
    pending = 0; memcpy(s_pix, q_pix, sizeof s_pix);
    pthread_mutex_unlock(&mu);
    if (vtx_send(s_pix, pal) == 0) { t_ok = now_s(); ever_ok = 1; sent++; }
  }
  return NULL;
}
static void queue_frame(void) {
  pthread_mutex_lock(&mu);
  memcpy(q_pix, out_pix, sizeof q_pix); pending = 1;
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mu);
}

static void on_signal(int s) { (void)s; stop = 1; }

// nama file hanya karakter aman (dipakai di perintah shell)
static int safe_path(const char* p) {
  if (!*p || strstr(p, "..")) return 0;
  for (; *p; p++) if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || strchr("._-/", *p))) return 0;
  return 1;
}

// VID_ROT_V1: rotasi dikerjakan di sini, jadi ffmpeg kecil tidak perlu filter transpose.
static int rot;            // searah jarum jam: 0/90/180/270
static int vid_w, vid_h;   // VID_LOWMEM_V1: ukuran video dari probe
static long mem_avail_kb(void) {
  FILE* f = fopen("/proc/meminfo", "r"); if (!f) return -1;
  char l[128]; long kb = -1;
  while (fgets(l, sizeof l, f)) if (sscanf(l, "MemAvailable: %ld kB", &kb) == 1) break;
  fclose(f); return kb;
}
// VID_POLISH_V1: rotasi akhir (setelah tombol atas) diingat di <video>.rot
static void rot_path(char* out, size_t n, const char* file) { snprintf(out, n, "%s.rot", file); }
static void rot_load(const char* file) {
  char p[1100]; rot_path(p, sizeof p, file);
  FILE* f = fopen(p, "r"); if (!f) return;
  int r = -1; if (fscanf(f, "%d", &r) == 1 && (r == 0 || r == 90 || r == 180 || r == 270)) rot = r;
  fclose(f);
}
static void rot_save(const char* file) {
  char p[1100]; rot_path(p, sizeof p, file);
  FILE* f = fopen(p, "w"); if (!f) return;
  fprintf(f, "%d\n", rot); fclose(f);
}
static double src_fps;      // VID_FPS_SRC_V1: fps asli dari probe
static int heavy;          // video >= 720p atau > 35 fps: lewati frame non-referensi supaya decode lebih ringan
static void probe(const char* ff, const char* file) {
  char cmd[1024], line[512];
  snprintf(cmd, sizeof cmd, "%s -hide_banner -nostdin -probesize 262144 -analyzeduration 0 -i '%s' 2>&1", ff, file);   // VID_LOWMEM_V1
  FILE* p = popen(cmd, "r"); if (!p) return;
  int w = 0, h = 0, meta = 0; double f = 0, r;
  while (fgets(line, sizeof line, p)) {
    const char* m = strstr(line, "rotation of ");
    if (m && sscanf(m + 12, "%lf", &r) == 1) meta = ((int)(360.5 - r)) % 360;
    if (!w && strstr(line, "Video:")) {
      for (const char* q = line; (q = strchr(q, ',')) != NULL; q++) {
        int a, b; if (sscanf(q + 1, " %dx%d", &a, &b) == 2 && a > 0 && b > 0) { w = a; h = b; break; }
      }
      const char* e = strstr(line, " fps");
      if (e) { while (e > line && e[-1] != ' ') e--; f = atof(e); }
    }
  }
  pclose(p);
  meta = (meta + 45) / 90 * 90 % 360;
  const int side = meta == 90 || meta == 270, dw = side ? h : w, dh = side ? w : h;
  rot = (meta + (dh > dw ? 270 : 0)) % 360;      // video potret diputar supaya memenuhi layar landscape
  heavy = w * h >= 1280 * 720 || f > 35;
  vid_w = w; vid_h = h; src_fps = f;
  printf("video %dx%d %.0f fps, putar %d%s\n", w, h, f, rot, heavy ? ", mode ringan" : "");
}
// src berukuran sesuai keluaran ffmpeg; dst selalu SRC_W x SRC_H (RGB565)
static void rotate_frame(const uint16_t* src, uint16_t* dst) {
  const int w = (rot % 180) ? SRC_H : SRC_W, h = (rot % 180) ? SRC_W : SRC_H;
  for (int y = 0; y < SRC_H; y++) for (int x = 0; x < SRC_W; x++)
    dst[y * SRC_W + x] = rot == 90  ? src[(h - 1 - x) * w + y]
                       : rot == 180 ? src[(h - 1 - y) * w + (w - 1 - x)]
                       : rot == 270 ? src[x * w + (w - 1 - y)]
                       : src[y * w + x];
}

static FILE* open_decoder(const char* ff, const char* file, double ss, double fps) {
  const int w = (rot % 180) ? SRC_H : SRC_W, h = (rot % 180) ? SRC_W : SRC_H;
  char cmd[1024];
  snprintf(cmd, sizeof cmd,
    "%s -v error -nostdin -threads 1 -probesize 262144 -analyzeduration 0 %s -noautorotate -ss %.2f -i '%s' -an -sn "
    "-vf 'fps=%.3f,scale=%d:%d:force_original_aspect_ratio=decrease:flags=bilinear,pad=%d:%d:(ow-iw)/2:(oh-ih)/2' "
    "-f rawvideo -pix_fmt rgb565le -", ff, heavy ? "-skip_loop_filter all -flags2 fast -skip_frame noref" : "", ss, file, fps, w, h, w, h);
  return popen(cmd, "r");
}

// VID_PIPE_V1: antrean pipa diperbesar supaya ffmpeg bisa decode beberapa frame lebih dulu.
static void pipe_besar(FILE* f) {
  const int fd = fileno(f);
  for (int n = 1 << 20; n >= 1 << 17; n >>= 1)
    if (fcntl(fd, F_SETPIPE_SZ, n) >= 0) { printf("antrean decode %d KB\n", n >> 10); return; }
}

int main(int argc, char** argv) {
  const char *file = NULL, *ff = "ffmpeg", *dev = "/dev/spidev0.0", *dump = NULL;
  uint32_t hz = 40000000; int hs = 54, limit = 0; double ss = 0, fps = 0;   // fps 0 = ikut video
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!strcmp(argv[i], "-f")) file = argv[i + 1];
    else if (!strcmp(argv[i], "-ff")) ff = argv[i + 1];
    else if (!strcmp(argv[i], "-fps")) fps = atof(argv[i + 1]);
    else if (!strcmp(argv[i], "-ss")) ss = atof(argv[i + 1]);
    else if (!strcmp(argv[i], "-hs")) hs = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-spihz")) hz = (uint32_t)strtoul(argv[i + 1], NULL, 0);
    else if (!strcmp(argv[i], "-spidev")) dev = argv[i + 1];
    else if (!strcmp(argv[i], "-dump")) { dump = argv[i + 1]; limit = 45; }   // tes tanpa SPI: tulis frame terakhir sebagai PPM
  }
  if (!file || !safe_path(file) || !safe_path(ff)) { fprintf(stderr, "pakai: %s -f FILE (karakter: A-Z a-z 0-9 . _ - /)\n", argv[0]); return 1; }
  signal(SIGTERM, on_signal); signal(SIGINT, on_signal); signal(SIGPIPE, SIG_IGN);
  pthread_t th;
  if (!dump) {
    if (vtx_open(dev, hz, hs) < 0) { fprintf(stderr, "link SPI gagal dibuka\n"); return 1; }
    pthread_create(&th, NULL, tx_thread, NULL);
  }
  static uint8_t buf[SRC_BYTES], turned[SRC_BYTES];
  probe(ff, file);
  if (fps <= 0) {                                       // VID_FPS_SRC_V1
    fps = src_fps > 0 ? src_fps : 24;
    while (fps > 30.5) fps /= 2;                        // 60 -> 30, 50 -> 25: jarak frame tetap rata
  }
  if (fps < 5) fps = 5;
  if (fps > 30) fps = 30;
  printf("target %.3f fps\n", fps);
  rot_load(file);
  {   // VID_LOWMEM_V1: perkiraan kasar: ~6 frame YUV420 (referensi + keluaran) + 6 MB program/buffer
    const long need_kb = (long)vid_w * vid_h * 3 / 2 * 6 / 1024 + 6144, have_kb = mem_avail_kb();
    printf("RAM bebas %ld kB, perkiraan butuh %ld kB\n", have_kb, need_kb);
    if (have_kb > 0 && need_kb > have_kb) {
      printf("playerr: RAM tidak cukup untuk video %dx%d; kecilkan video (<=480p) atau tutup program lain\n", vid_w, vid_h);
      return 2;
    }
  }
  FILE* dec = open_decoder(ff, file, ss, fps);
  if (dec) pipe_besar(dec);
  if (!dec) { perror("ffmpeg"); return 1; }
  const double step = 1.0 / fps;
  double pos = ss, t0 = now_s(), next = t0, tlog = t0, t_pause = 0, t_eof = 0;
  t_ok = t0; unsigned frames = 0, f0 = 0, s0 = 0, prevb = 0, skip = 0, dropped = 0; int paused = 0, eof = 0, got = 0;
  while (!stop) {
    const unsigned b = dump ? 0 : vtx_buttons, rise = b & ~prevb; prevb = b;
    const double t = now_s();
    if (b & BTN_QUIT) break;
    if (!dump && t - t_ok > (ever_ok ? 4.0 : 25.0)) { printf("link ke S3 putus\n"); break; }
    if (rise & BTN_OK) { paused = !paused; if (paused) t_pause = t; else next += t - t_pause; }
    int seek = 0;
    if (rise & BTN_LEFT)  { pos = pos > 10 ? pos - 10 : 0; seek = 1; }
    if (rise & BTN_RIGHT) { pos += 10; seek = 1; }
    if (rise & BTN_UP)    { rot = (rot + 90) % 360; rot_save(file); seek = 1; }   // VID_ROT_V1: putar manual
    if (seek) {
      pclose(dec); dec = open_decoder(ff, file, pos, fps);
      if (dec) pipe_besar(dec);
      if (!dec) { perror("ffmpeg"); break; }
      eof = 0; t_eof = 0; paused = 0; next = now_s();
    }
    if (paused || eof) {                               // tahan frame terakhir; kirim ulang supaya tombol tetap terbaca
      if (got) queue_frame();
      if (eof && !paused && (b & (BTN_FIRE | BTN_USE))) break;
      if (eof && !paused && t_eof > 0 && t - t_eof > 2.0) break;   // VID_POLISH_V1: keluar otomatis
      usleep(100000); continue;
    }
    if (fread(buf, 1, SRC_BYTES, dec) != SRC_BYTES) { eof = 1; t_eof = now_s(); printf("selesai\n"); if (dump) break; continue; }
    frames++; pos += step;
    const double tn = now_s();
    next += step;
    // VID_FPS_SRC_V1: telat lebih dari 1 frame -> lewati konversi & kirim (maks 3 berturut-turut)
    if (!dump && got && tn > next + step && skip < 3) { skip++; dropped++; }
    else {
      skip = 0;
      rotate_frame((const uint16_t*)buf, (uint16_t*)turned); convert(turned); got = 1;
      if (!dump) queue_frame();
    }
    if (dump && (int)frames >= limit) break;
    if (!dump && tn - tlog >= 5.0) {
      printf("%.0f dtk  baca=%.1f fps  kirim=%.1f fps  lewat=%u\n", pos, (frames - f0) / (tn - tlog), (sent - s0) / (tn - tlog), dropped); fflush(stdout);
      f0 = frames; s0 = sent; tlog = tn;
    }
    const double tw = now_s();
    if (next > tw) usleep((useconds_t)((next - tw) * 1e6)); else if (tw - next > 0.5) next = tw;
  }
  { const int st = pclose(dec);
    if (eof && st != 0) printf("peringatan: ffmpeg berhenti tidak normal (status %d), kemungkinan RAM habis\n", st); }
  if (dump) {
    FILE* f = fopen(dump, "wb");
    if (f) {
      fprintf(f, "P6\n%d %d\n255\n", VF_W, VF_H);
      for (int i = 0; i < VF_W * VF_H; i++) { const uint16_t c = pal[out_pix[i]];
        const uint8_t rgb[3] = { (uint8_t)((c >> 11) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31) };
        fwrite(rgb, 1, 3, f); }
      fclose(f);
    }
    printf("frames=%u\n", frames);
  }
  return 0;
}
