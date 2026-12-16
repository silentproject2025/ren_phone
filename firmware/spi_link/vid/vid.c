// vid.c -- pemutar video (mp4/mkv/avi, H.264) untuk Luckfox, layar di ESP32-S3 lewat SPI.   // VID_LFX_V1
//   ./vid -f /path/video.mp4 [-ff /path/ffmpeg] [-fps 15] [-ss 0] [-hs 54] [-spihz 40000000]
// Decode dilakukan program `ffmpeg` terpisah (build kecil, H.264 saja) lewat pipa: tidak ada pustaka yang di-link,
// jadi mudah diganti/diupdate. Tanpa suara. Tombol dari HP (vframe.h): OK = jeda, kiri/kanan = mundur/maju 10 dtk, atas = putar 90, QUIT = keluar.
// Palet tetap (kubus 6x7x6 + dither Bayer) supaya palet tidak berubah antar-frame dan mode frame jarang tetap hemat.
#define _GNU_SOURCE
#include <string.h>
#include <signal.h>
#include <pthread.h>
#include "vtx.h"

#define SRC_W VF_W
#define SRC_H VF_H
#define SRC_BYTES (SRC_W * SRC_H * 2)

static uint16_t pal[256];
static uint8_t  out_pix[VF_W * VF_H];
static volatile sig_atomic_t stop;

static void pal_cube(void) {
  memset(pal, 0, sizeof pal);
  for (int r = 0; r < 6; r++) for (int g = 0; g < 7; g++) for (int b = 0; b < 6; b++)
    pal[r * 42 + g * 6 + b] = (uint16_t)((r * 31 / 5) << 11 | (g * 63 / 6) << 5 | (b * 31 / 5));
}
static const uint8_t bayer[4][4] = { {0,8,2,10}, {12,4,14,6}, {3,11,1,9}, {15,7,13,5} };
// RGB565 little-endian dari ffmpeg -> indeks kubus (dengan dither)
static void convert(const uint8_t* src) {
  for (int y = 0; y < SRC_H; y++) {
    const uint8_t* s = src + y * SRC_W * 2; uint8_t* d = out_pix + y * VF_W;
    for (int x = 0; x < SRC_W; x++) {
      const uint16_t c = (uint16_t)(s[x * 2] | s[x * 2 + 1] << 8);
      const int dd = bayer[y & 3][x & 3];
      const int r = ((c >> 11) * 5 * 16 / 31 + dd) >> 4, g = (((c >> 5) & 63) * 6 * 16 / 63 + dd) >> 4, b = ((c & 31) * 5 * 16 / 31 + dd) >> 4;
      d[x] = (uint8_t)(r * 42 + g * 6 + b);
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
  vid_w = w; vid_h = h;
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

static FILE* open_decoder(const char* ff, const char* file, double ss, int fps) {
  const int w = (rot % 180) ? SRC_H : SRC_W, h = (rot % 180) ? SRC_W : SRC_H;
  char cmd[1024];
  snprintf(cmd, sizeof cmd,
    "%s -v error -nostdin -threads 1 -probesize 262144 -analyzeduration 0 -skip_loop_filter all %s -flags2 fast -noautorotate -ss %.2f -i '%s' -an -sn "
    "-vf 'fps=%d,scale=%d:%d:force_original_aspect_ratio=decrease:flags=fast_bilinear,pad=%d:%d:(ow-iw)/2:(oh-ih)/2' "
    "-f rawvideo -pix_fmt rgb565le -", ff, heavy ? "-skip_frame noref" : "", ss, file, fps, w, h, w, h);
  return popen(cmd, "r");
}

int main(int argc, char** argv) {
  const char *file = NULL, *ff = "ffmpeg", *dev = "/dev/spidev0.0", *dump = NULL;
  uint32_t hz = 40000000; int hs = 54, fps = 15, limit = 0; double ss = 0;
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!strcmp(argv[i], "-f")) file = argv[i + 1];
    else if (!strcmp(argv[i], "-ff")) ff = argv[i + 1];
    else if (!strcmp(argv[i], "-fps")) fps = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-ss")) ss = atof(argv[i + 1]);
    else if (!strcmp(argv[i], "-hs")) hs = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-spihz")) hz = (uint32_t)strtoul(argv[i + 1], NULL, 0);
    else if (!strcmp(argv[i], "-spidev")) dev = argv[i + 1];
    else if (!strcmp(argv[i], "-dump")) { dump = argv[i + 1]; limit = 45; }   // tes tanpa SPI: tulis frame terakhir sebagai PPM
  }
  if (!file || !safe_path(file) || !safe_path(ff)) { fprintf(stderr, "pakai: %s -f FILE (karakter: A-Z a-z 0-9 . _ - /)\n", argv[0]); return 1; }
  if (fps < 5) fps = 5;
  if (fps > 30) fps = 30;
  signal(SIGTERM, on_signal); signal(SIGINT, on_signal); signal(SIGPIPE, SIG_IGN);
  pal_cube();
  pthread_t th;
  if (!dump) {
    if (vtx_open(dev, hz, hs) < 0) { fprintf(stderr, "link SPI gagal dibuka\n"); return 1; }
    pthread_create(&th, NULL, tx_thread, NULL);
  }
  static uint8_t buf[SRC_BYTES], turned[SRC_BYTES];
  probe(ff, file);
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
  if (!dec) { perror("ffmpeg"); return 1; }
  const double step = 1.0 / fps;
  double pos = ss, t0 = now_s(), next = t0, tlog = t0, t_pause = 0, t_eof = 0;
  t_ok = t0; unsigned frames = 0, f0 = 0, s0 = 0, prevb = 0; int paused = 0, eof = 0, got = 0;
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
    rotate_frame((const uint16_t*)buf, (uint16_t*)turned); convert(turned); got = 1;
    if (!dump) queue_frame();
    if (dump && (int)frames >= limit) break;
    if (!dump && tn - tlog >= 5.0) {
      printf("%.0f dtk  baca=%.1f fps  kirim=%.1f fps\n", pos, (frames - f0) / (tn - tlog), (sent - s0) / (tn - tlog)); fflush(stdout);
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
