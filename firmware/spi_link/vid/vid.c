// vid.c -- pemutar video (mp4/mkv/avi, H.264) untuk Luckfox, layar di ESP32-S3 lewat SPI.   // VID_LFX_V1
//   ./vid -f /path/video.mp4 [-ff /path/ffmpeg] [-fps 15] [-ss 0] [-hs 54] [-spihz 40000000]
// Decode dilakukan program `ffmpeg` terpisah (build kecil, H.264 saja) lewat pipa: tidak ada pustaka yang di-link,
// jadi mudah diganti/diupdate. Suara: lihat vaud.h (VID_AUDIO_V1). Tombol dari HP (vframe.h): OK = jeda, kiri/kanan = mundur/maju 10 dtk, atas = putar 90, QUIT = keluar.
// Palet tetap (kubus 6x7x6 + dither Bayer) supaya palet tidak berubah antar-frame dan mode frame jarang tetap hemat.
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64   // VID_LFS_V1: tanpa ini file cache mentok di 2 GB (~39 menit)
#include <string.h>
#include <signal.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/statvfs.h>   // VID_EXTRA_V1
#include <dirent.h>
#include <utime.h>
#include "vtx.h"
#include <math.h>
#include "vaud.h"   // VID_AUDIO_V1
// VID_CACHE_V2: rumus "3 komet" disalin dari firmware/phone/boot_loader_core.h (itu C++, ini C)
#define BL_PI     3.14159265f
#define BL_PERIOD (2.0f * BL_PI / 3.0f)
#define BL_EXT    24
typedef struct { float R, hw, L, head; } BlParams;
static inline float blSmooth(float x) { return x <= 0.0f ? 0.0f : (x >= 1.0f ? 1.0f : x * x * (3.0f - 2.0f * x)); }
static inline void blParams(float t, BlParams* p) {
  const float ph = 2.0f * BL_PI * t / 1.6f, br = 0.5f - 0.5f * cosf(ph);
  p->R = 12.6f + 2.4f * br; p->hw = 3.4f; p->L = (40.0f + 48.0f * br) * BL_PI / 180.0f;
  p->head = 2.0f * BL_PI * 0.87f * t + 0.55f * sinf(ph);
}
static inline float blPixel(float dx, float dy, const BlParams* p, float* mix) {
  *mix = 0.0f;
  const float r = sqrtf(dx * dx + dy * dy), rd = r - p->R, lim = p->hw + 1.5f;
  if (rd > lim || rd < -lim) return 0.0f;
  float d = p->head - atan2f(dy, dx);
  d = fmodf(d, BL_PERIOD); if (d < 0.0f) d += BL_PERIOD;
  float a = 0.0f, m = 0.0f;
  if (d <= p->L) {
    const float s = 1.0f - d / p->L, w = p->hw * s * sqrtf(sqrtf(s));
    float cov = 0.5f - (fabsf(rd) - w); cov = cov < 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
    const float u = d / p->L;
    a = cov * (1.0f - 0.80f * u * sqrtf(u));
    m = blSmooth(u * 1.25f);
  }
  const float ah = (BL_PERIOD - d) * p->R;
  if (ah < p->hw + 1.5f) {
    float cov = 0.5f - (sqrtf(rd * rd + ah * ah) - p->hw); cov = cov < 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
    if (cov > a) { a = cov; m = 0.0f; }
  }
  *mix = m;
  return a;
}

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

static int rgb565;   // VID_RGB565_V1: 1 = kirim frame 16-bit (-rgb565 1); cache-nya terpisah (.565.vc)

// ---- pengirim SPI di thread sendiri (frame lama ditimpa kalau masih sibuk) ----
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static uint8_t  q_pix[VF_W * VF_H], s_pix[VF_W * VF_H];
static uint16_t q_pal[256], s_pal[256];   // VID_BUF_V1
static int pending;
static volatile uint32_t st_pos, st_dur;   // VID_PANEL_V2 (ms)
static volatile uint16_t st_pref, st_real, st_eff;   // VID_FPS_PICK_V1: pilihan, fps nyata x10, target x10
static void send_status(void) {            // hanya dari tx_thread
  static uint8_t tx[SL_FRAME], rx[SL_FRAME];
  sl_put32(tx + SL_HDR, st_pos); sl_put32(tx + SL_HDR + 4, st_dur);
  sl_put16(tx + SL_HDR + 8, st_pref); sl_put16(tx + SL_HDR + 10, st_real); sl_put16(tx + SL_HDR + 12, st_eff);
  sl_seal(tx, 'S', 0, ++vtx_seq, 0, 8);   // VID_NOFPSPICK_V1
  if (hs_wait(200) != 0) return;
  struct spi_ioc_transfer tr; memset(&tr, 0, sizeof tr);
  tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx;
  tr.len = SL_FRAME; tr.speed_hz = vtx_hz; tr.bits_per_word = 8;
  if (ioctl(vtx_fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) return;
}
static void send_audio(void) {             // VID_AUDIO_V1: hanya dari tx_thread
  static uint8_t tx[SL_FRAME], rx[SL_FRAME];
  for (int k = 0; k < 2 && vtx_aud_out; k++) {
    unsigned gen;
    const long clk = vtx_aud_gen == va_gen ? (long)vtx_aud_clock : 0;
    if (hs_wait(200) != 0) return;
    const int len = va_fill(tx + SL_HDR, clk, &gen);
    sl_seal(tx, SL_T_AUDIO, (uint8_t)gen, ++vtx_seq, 0, (uint16_t)len);
    struct spi_ioc_transfer tr; memset(&tr, 0, sizeof tr);
    tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx;
    tr.len = SL_FRAME; tr.speed_hz = vtx_hz; tr.bits_per_word = 8;
    if (ioctl(vtx_fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) return;
    sl_hdr_t h;
    if (sl_open(rx, &h) == SL_OK && h.type == SL_T_INPUT && h.len >= 20) {
      vtx_buttons = sl_get16(rx + SL_HDR); vtx_s3_fps = sl_get16(rx + SL_HDR + 2);
      vtx_aud_clock = sl_get32(rx + SL_HDR + 12); vtx_aud_gen = rx[SL_HDR + 16]; vtx_aud_out = rx[SL_HDR + 17];
    }
    if (len <= 2) return;
  }
}
static volatile double t_ok; static volatile int ever_ok;
static volatile unsigned sent;
static volatile unsigned tx_fail, tx_slow;   // VID_LINKDIAG_V1: gagal kirim; yang >= 0,4 dtk = S3 tidak siap (HS)
// VID_RGB565_V1: buffer hanya dialokasikan saat mode ini aktif
#define RGB_FPS 12               // 34 paket/frame; 12 fps = ~410 paket/dtk, masih di bawah batas link
#define F565_BYTES ((size_t)VF_W * VF_H * 2)
static uint16_t *q565, *s565, *held565;
static uint8_t* ring565;
static int vtx_send565(const uint16_t* pix) {   // hanya dari tx_thread
  static uint8_t tx[SL_FRAME], rx[SL_FRAME];
  vtx_no++;
  for (int i = 0; i < VF565_PKTS; i++) {
    const int y = i * VF565_LINES, n = VF_H - y < VF565_LINES ? VF_H - y : VF565_LINES;
    uint8_t* p = tx + SL_HDR;
    sl_put16(p, vtx_no); p[2] = (uint8_t)i; p[3] = VF565_PKTS; sl_put16(p + 4, (uint16_t)y); sl_put16(p + 6, (uint16_t)n);
    memcpy(p + VF_HDR, pix + y * VF_W, (size_t)n * VF_W * 2);   // little-endian, sama dengan urutan splink
    sl_seal(tx, SL_T_VIDEO565, VTX_FLAG_MOUSE | rec_flags(), ++vtx_seq, 0, (uint16_t)(VF_HDR + n * VF_W * 2));
    if (hs_wait(500) != 0) return -1;
    struct spi_ioc_transfer tr; memset(&tr, 0, sizeof tr);
    tr.tx_buf = (unsigned long)tx; tr.rx_buf = (unsigned long)rx;
    tr.len = SL_FRAME; tr.speed_hz = vtx_hz; tr.bits_per_word = 8;
    if (ioctl(vtx_fd, SPI_IOC_MESSAGE(1), &tr) != SL_FRAME) return -1;
    sl_hdr_t h;
    if (sl_open(rx, &h) == SL_OK && h.type == SL_T_INPUT && h.len >= 20) {
      vtx_buttons = sl_get16(rx + SL_HDR); vtx_s3_fps = sl_get16(rx + SL_HDR + 2); vtx_caps = sl_get16(rx + SL_HDR + 10);
      vtx_aud_clock = sl_get32(rx + SL_HDR + 12); vtx_aud_gen = rx[SL_HDR + 16]; vtx_aud_out = rx[SL_HDR + 17];
    }
  }
  return 0;
}
static void* tx_thread(void* a) {
  (void)a;
  for (;;) {
    pthread_mutex_lock(&mu);
    while (!pending) pthread_cond_wait(&cv, &mu);
    const int kind = pending; pending = 0;
    if (kind == 2) memcpy(s565, q565, F565_BYTES);
    else { memcpy(s_pix, q_pix, sizeof s_pix); memcpy(s_pal, q_pal, sizeof s_pal); }
    pthread_mutex_unlock(&mu);
    const double ts = now_s();
    if ((kind == 2 ? vtx_send565(s565) : vtx_send(s_pix, s_pal)) == 0) { t_ok = now_s(); ever_ok = 1; sent++; tx_fail = tx_slow = 0; if (sent % 7 == 1) send_status(); send_audio(); }
    else { tx_fail++; if (now_s() - ts >= 0.4) tx_slow++; }
  }
  return NULL;
}
static void queue_frame(const uint8_t* px, const uint16_t* pl) {
  pthread_mutex_lock(&mu);
  memcpy(q_pix, px, sizeof q_pix); memcpy(q_pal, pl, sizeof q_pal); pending = 1;
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mu);
}
static void queue565(const uint16_t* px) {   // VID_RGB565_V1
  pthread_mutex_lock(&mu);
  memcpy(q565, px, F565_BYTES); pending = 2;
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mu);
}

static void on_signal(int s) { (void)s; stop = 1; }

// nama file hanya karakter aman (dipakai di perintah shell)
static int safe_path(const char* p) {
  if (!*p || strstr(p, "..")) return 0;
  for (; *p; p++) if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || strchr("._-/ ()", *p))) return 0;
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
// VID_SWAPMEM_V1: swap kosong (kB). Decoder boleh meminjam swap, asal RAM asli masih >= 8 MB.
static long swap_free_kb(void) {
  FILE* f = fopen("/proc/meminfo", "r"); if (!f) return 0;
  char l[128]; long kb = 0;
  while (fgets(l, sizeof l, f)) if (sscanf(l, "SwapFree: %ld kB", &kb) == 1) break;
  fclose(f); return kb;
}
static int mem_ok(long need_kb) {
  const long a = mem_avail_kb();
  return a <= 0 || a >= need_kb;   // FFMPEG_NAND_V1: tanpa pinjam swap, link ke S3 sempat putus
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
static double src_dur;      // VID_CACHE_V1: detik
static double src_fps;      // VID_FPS_SRC_V1: fps asli dari probe
static int heavy;          // video >= 720p atau > 35 fps: lewati frame non-referensi supaya decode lebih ringan
static void probe(const char* ff, const char* file) {
  char cmd[1024], line[512];
  snprintf(cmd, sizeof cmd, "%s -hide_banner -nostdin -probesize 262144 -analyzeduration 0 -i '%s' 2>&1", ff, file);   // VID_LOWMEM_V1
  FILE* p = popen(cmd, "r"); if (!p) return;
  int w = 0, h = 0, meta = 0; double f = 0, r;
  while (fgets(line, sizeof line, p)) {
    const char* du = strstr(line, "Duration: ");
    int dh_, dm_; double ds_;
    if (du && sscanf(du + 10, "%d:%d:%lf", &dh_, &dm_, &ds_) == 3) src_dur = dh_ * 3600 + dm_ * 60 + ds_;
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

static int use_rga;   // VID_RGA_V1: 1 = ffmpeg hanya decode (YUV420p ukuran asli), sisanya RGA
#ifdef VID_RGA
#include "vrga.h"
static void yuv_cpu(const uint8_t* yuv, uint16_t* dst) {   // cadangan bila RGA gagal di tengah video
  const int sw = vid_w, sh = vid_h;
  const uint8_t *pu = yuv + (size_t)sw * sh, *pv = pu + (size_t)(sw / 2) * (sh / 2);
  const vrect_t r = vrga_fit(sw, sh, rot, SRC_W, SRC_H);
  memset(dst, 0, SRC_BYTES);
  for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) {
    const int sx = rot == 90 ? y * sw / r.h : rot == 180 ? sw - 1 - x * sw / r.w : rot == 270 ? sw - 1 - y * sw / r.h : x * sw / r.w;
    const int sy = rot == 90 ? sh - 1 - x * sh / r.w : rot == 180 ? sh - 1 - y * sh / r.h : rot == 270 ? x * sh / r.w : y * sh / r.h;
    const int c = 298 * (yuv[sy * sw + sx] - 16), d = pu[sy / 2 * (sw / 2) + sx / 2] - 128, e = pv[sy / 2 * (sw / 2) + sx / 2] - 128;
    int R = (c + 409 * e + 128) >> 8, G = (c - 100 * d - 208 * e + 128) >> 8, B = (c + 516 * d + 128) >> 8;
    R = R < 0 ? 0 : R > 255 ? 255 : R; G = G < 0 ? 0 : G > 255 ? 255 : G; B = B < 0 ? 0 : B > 255 ? 255 : B;
    dst[(r.y + y) * SRC_W + r.x + x] = (uint16_t)((R >> 3) << 11 | (G >> 2) << 5 | (B >> 3));
  }
}
#endif

static FILE* open_decoder(const char* ff, const char* file, double ss, double fps) {
  const int w = (rot % 180) ? SRC_H : SRC_W, h = (rot % 180) ? SRC_W : SRC_H;
  char cmd[1024], ssarg[32] = "";   // VID_CODEC_V1
  if (ss > 0.01) snprintf(ssarg, sizeof ssarg, "-ss %.2f", ss);
  snprintf(cmd, sizeof cmd,
    "%s -v error -nostdin -threads 1 -probesize 262144 -analyzeduration 0 %s -noautorotate %s -i '%s' -an -sn "
    "-vf 'fps=%.3f,scale=%d:%d:force_original_aspect_ratio=decrease:flags=bilinear,pad=%d:%d:(ow-iw)/2:(oh-ih)/2' "
    "-f rawvideo -pix_fmt rgb565le -", ff, heavy ? "-skip_loop_filter all -flags2 fast -skip_frame noref" : "", ssarg, file, fps, w, h, w, h);
  if (use_rga)
    snprintf(cmd, sizeof cmd,
      "%s -v error -nostdin -threads 1 -probesize 262144 -analyzeduration 0 %s -noautorotate %s -i '%s' -an -sn "
      "-vf 'fps=%.3f' -f rawvideo -pix_fmt yuv420p -", ff, heavy ? "-skip_loop_filter all -flags2 fast -skip_frame noref" : "", ssarg, file, fps);
  return popen(cmd, "r");
}

// Satu frame dari ffmpeg -> turned (RGB565 SRC_W x SRC_H, sudah diputar). 0 = aliran habis.
static int read_frame(FILE* f, uint8_t** yuv, uint8_t* buf, uint8_t* turned) {
  static double sum_all, sum_proc; static unsigned n;
  const double t0 = now_s(); double t1;
#ifdef VID_RGA
  if (use_rga) {
    const size_t len = (size_t)vid_w * vid_h * 3 / 2;
    if (!*yuv && !(*yuv = (uint8_t*)malloc(len))) return 0;
    if (fread(*yuv, 1, len, f) != len) return 0;
    t1 = now_s();
    if (!vrga_frame(*yuv, vid_w, vid_h, rot, (uint16_t*)turned, SRC_W, SRC_H)) yuv_cpu(*yuv, (uint16_t*)turned);
  } else
#endif
  {
    (void)yuv;
    if (fread(buf, 1, SRC_BYTES, f) != SRC_BYTES) return 0;
    t1 = now_s();
    rotate_frame((const uint16_t*)buf, (uint16_t*)turned);
  }
  const double t2 = now_s();
  sum_all += t2 - t0; sum_proc += t2 - t1;
  if (++n >= 150) {
    printf("vid prof: jalur=%s  baca+olah=%.1f ms/frame  olah=%.1f ms\n", use_rga ? "RGA" : "ffmpeg", sum_all * 1000 / n, sum_proc * 1000 / n);
    fflush(stdout); sum_all = sum_proc = 0; n = 0;
  }
  return 1;
}

// VID_BUF_V1: buffer besar di RAM. Thread decode membaca ffmpeg, mengubah ke 256 warna, dan menaruh frame di ring;
// pemutar menunggu ring cukup terisi, lalu mengambil satu frame per langkah waktu dan mengirimnya.
// Kalau ring kosong saat main (decode kalah cepat), pemutar berhenti, mengisi ulang, lalu lanjut (bukan melompat).
#define VB_MB_DEF  24     // batas ring (MB), dikecilkan otomatis sesuai RAM bebas; ubah dengan -bufmb
#define VB_FILL_S  20.0   // paling lama menunggu ring terisi sebelum mulai putar; ubah dengan -fill
typedef struct { uint8_t pix[VF_W * VF_H]; uint16_t pal[256]; } vslot_t;
static vslot_t* ring;
static int ring_n, r_head, r_cnt, ring_gen, req_seek, p_eof, p_stop;
static double req_pos;
static volatile unsigned p_made, p_done;   // VID_ADAPT_V1: p_done = frame selesai diproses, p_busy = detik kerja decode
static volatile double p_busy;
static pthread_mutex_t rmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  r_space = PTHREAD_COND_INITIALIZER;
static FILE* dec;
static const char *g_ff, *g_file;
static double g_fps;
static uint8_t held_pix[VF_W * VF_H];
static uint16_t held_pal[256];

// VID_CACHE_V1: frame jadi (vslot_t berurutan) disimpan di <video>.r<rot>.f<fps>.vc
#define VC_FPS 15   // VID_FPS15_V1
static int use_cache;
static char vc_path[1200], vc_tmp[1220];
// VID_CACHE_V2: keadaan pembuat cache (dilindungi rmu)
static unsigned vc_built;
static int vc_done, vc_fail, vc_stop, vc_running;
static unsigned vc_base;   // VID_EXTRA_V1: frame dari sesi sebelumnya
static double vc_t0;

// VID_RGB565_CACHE_V1: satu slot cache = 1 frame; RGB565 disimpan di berkas sendiri (.565.vc), cache 256 warna tidak disentuh
static size_t vc_slot(void) { return rgb565 ? F565_BYTES : sizeof(vslot_t); }
static void vc_name(char* out, size_t n, const char* file, double fps) {
  snprintf(out, n, "%s.r%d.f%d%s.vc", file, rot, (int)(fps * 1000 + 0.5), rgb565 ? ".565" : "");
}

static void* dec_thread(void* a) {
  static uint8_t buf[SRC_BYTES], turned[SRC_BYTES];
  static vslot_t cs;
  FILE* cf = NULL;   // VID_CACHE_V1
  unsigned ci = 0;
  (void)a;
  for (;;) {
    pthread_mutex_lock(&rmu);
    while (!p_stop && !req_seek && (p_eof || r_cnt >= ring_n)) pthread_cond_wait(&r_space, &rmu);
    const int sk = req_seek, g = ring_gen, stp = p_stop;
    const double sp = req_pos;
    req_seek = 0;
    const int uc = use_cache;
    pthread_mutex_unlock(&rmu);
    if (stp) break;
    if (uc) {   // VID_CACHE_V1 / V2
      if (sk) { if (cf) fclose(cf); cf = NULL; ci = (unsigned)(sp * g_fps); }
      pthread_mutex_lock(&rmu);
      const unsigned built = vc_built; const int done = vc_done;
      if (!cf && ci < built) {   // dibuka di bawah kunci: nama file tidak berganti di tengah
        cf = fopen(done ? vc_path : vc_tmp, "rb");
        if (cf) fseeko(cf, (off_t)ci * (off_t)vc_slot(), SEEK_SET);
      }
      pthread_mutex_unlock(&rmu);
      if (ci >= built && !done) { usleep(20000); continue; }   // belum jadi: tunggu
      const int ok = ci < built && cf && fread(rgb565 ? (void*)turned : (void*)&cs, vc_slot(), 1, cf) == 1;
      pthread_mutex_lock(&rmu);
      if (g == ring_gen) {
        if (!ok) p_eof = 1;
        else if (r_cnt < ring_n) {
          const int at = (r_head + r_cnt) % ring_n;
          if (rgb565) memcpy(ring565 + (size_t)at * F565_BYTES, turned, F565_BYTES); else ring[at] = cs;
          r_cnt++; p_made++; ci++;
        }
      }
      pthread_mutex_unlock(&rmu);
      continue;
    }
    if (sk) {
      if (dec) pclose(dec);
      dec = open_decoder(g_ff, g_file, sp, g_fps);
      if (!dec) { perror("ffmpeg"); pthread_mutex_lock(&rmu); if (g == ring_gen) p_eof = 1; pthread_mutex_unlock(&rmu); }
      continue;
    }
    const double tb = now_s();
    static uint8_t* yuv;
    if (!dec || !read_frame(dec, &yuv, buf, turned)) {
      pthread_mutex_lock(&rmu); if (g == ring_gen) p_eof = 1; pthread_mutex_unlock(&rmu);
      continue;
    }
    if (!rgb565) convert(turned);
    p_busy += now_s() - tb; p_done++;
    pthread_mutex_lock(&rmu);
    if (g == ring_gen && r_cnt < ring_n) {          // g berubah = ada seek/putar saat frame ini dikerjakan: buang
      const int at = (r_head + r_cnt) % ring_n;
      if (rgb565) memcpy(ring565 + (size_t)at * F565_BYTES, turned, F565_BYTES);
      else { memcpy(ring[at].pix, out_pix, sizeof ring[at].pix); memcpy(ring[at].pal, pal, sizeof ring[at].pal); }
      r_cnt++; p_made++;
    }
    pthread_mutex_unlock(&rmu);
  }
  return NULL;
}
static void show_held(void) {   // VID_RGB565_V1
  if (rgb565) queue565(held565); else queue_frame(held_pix, held_pal);
}
static void ring_stat(int* cnt, int* eofp) {
  pthread_mutex_lock(&rmu); *cnt = r_cnt; *eofp = p_eof; pthread_mutex_unlock(&rmu);
}

// VID_CACHE_V2: loading "3 komet" (sama dengan boot) + garis progres tipis
static void vc_loader(double frac) {
  static uint8_t px[VF_W * VF_H];
  static uint16_t pl[256];   // 0 = hitam, 1..248 = 8 campuran warna x 31 tingkat terang, 249 = abu-abu
  if (!pl[249]) {
    for (int m = 0; m < 8; m++) for (int a = 1; a <= 31; a++) {
      const double u = m / 7.0, k = a / 31.0;
      const int r = (int)((250 + 5 * u) * k), g = (int)((62 + 143 * u) * k), bl = (int)((4 + 181 * u) * k);
      pl[1 + m * 31 + a - 1] = (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | (bl >> 3));
    }
    pl[249] = 0x4208;
  }
  BlParams p; blParams((float)(now_s() - vc_t0), &p);
  memset(px, 0, sizeof px);
  for (int y = -BL_EXT; y <= BL_EXT; y++) for (int x = -BL_EXT; x <= BL_EXT; x++) {
    float m; const int a = (int)(blPixel((float)x, (float)y, &p, &m) * 31 + 0.5f);
    if (a > 0) px[(VF_H / 2 - 10 + y) * VF_W + VF_W / 2 + x] = (uint8_t)(1 + (int)(m * 7 + 0.5f) * 31 + (a > 31 ? 31 : a) - 1);
  }
  const int w = frac < 0 ? 0 : frac > 1 ? 120 : (int)(frac * 120);
  for (int y = VF_H / 2 + 30; y < VF_H / 2 + 33; y++)
    for (int x = 0; x < 120; x++) px[y * VF_W + (VF_W - 120) / 2 + x] = x < w ? 1 + 30 : 249;
  queue_frame(px, pl);
}

typedef struct { const char* ff; const char* file; double fps; } vc_job_t;
static vc_job_t vc_job;
static pthread_t vc_th;

static void* vc_thread(void* a) {
  static uint8_t buf[SRC_BYTES], turned[SRC_BYTES];
  static vslot_t sl;
  (void)a;
  if (nice(5) == -1) { /* biarkan pemutar lebih diutamakan */ }
  unsigned base = vc_base, n;
  int bad, st, quit;
  for (;;) {
    FILE* out = fopen(vc_tmp, base ? "ab" : "wb");
    FILE* in = out ? open_decoder(vc_job.ff, vc_job.file, base / vc_job.fps, vc_job.fps) : NULL;
    n = base; bad = !out || !in; st = 0; quit = 0; npal = 0;
    static uint8_t* yuv;
    while (!bad && read_frame(in, &yuv, buf, turned)) {
      if (!rgb565) { convert(turned); memcpy(sl.pix, out_pix, sizeof sl.pix); memcpy(sl.pal, pal, sizeof sl.pal); }
      if (fwrite(rgb565 ? (const void*)turned : (const void*)&sl, vc_slot(), 1, out) != 1 || fflush(out) != 0) { printf("cache: SD penuh atau gagal tulis\n"); bad = 1; break; }
      pthread_mutex_lock(&rmu); vc_built = ++n; quit = vc_stop || stop; pthread_mutex_unlock(&rmu);
      if (quit) break;
    }
    if (in) st = pclose(in);
    if (out && fclose(out) != 0) bad = 1;
    pthread_mutex_lock(&rmu); quit = quit || vc_stop || stop; pthread_mutex_unlock(&rmu);
    if (base && n == base && st != 0 && !quit && !bad) {   // lompat tidak didukung video ini: ulang dari awal
      pthread_mutex_lock(&rmu); vc_built = vc_base = base = 0; pthread_mutex_unlock(&rmu);
      continue;
    }
    break;
  }
  npal = 0;
  pthread_mutex_lock(&rmu);
  if (!quit && !bad && st == 0 && n && rename(vc_tmp, vc_path) == 0) { vc_done = 1; src_mark(vc_path, vc_job.file); }
  else if (!quit) { remove(vc_tmp); vc_fail = 1; }   // keluar di tengah: .tmp disimpan untuk dilanjutkan
  pthread_mutex_unlock(&rmu);
  if (vc_done) { sync(); printf("cache selesai: %u frame\n", n); fflush(stdout); }
  return NULL;
}
// VID_EXTRA_V1: hapus cache paling lama (di folder yang sama) sampai ruang cukup. Hanya *.vc dan *.vc.tmp.
static void vc_room(const char* file, double need) {
  char dir[1024];
  snprintf(dir, sizeof dir, "%s", file);
  char* sl = strrchr(dir, '/');
  if (sl) *sl = 0; else strcpy(dir, ".");
  for (int k = 0; k < 64; k++) {
    struct statvfs v;
    if (statvfs(dir, &v) != 0 || (double)v.f_bavail * v.f_frsize >= need) return;
    DIR* d = opendir(dir); if (!d) return;
    char old[1400] = ""; time_t t = 0; struct dirent* e;
    while ((e = readdir(d))) {
      const size_t n = strlen(e->d_name);
      if (!((n > 3 && !strcmp(e->d_name + n - 3, ".vc")) || (n > 7 && !strcmp(e->d_name + n - 7, ".vc.tmp")))) continue;
      if (rgb565 && !strstr(e->d_name, ".565.vc")) continue;   // VID_RGB565_CACHE_V1: cache 256 warna jangan dihapus
      char p[1400]; struct stat st;
      snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
      const char* me = strrchr(vc_path, '/'); me = me ? me + 1 : vc_path;
      if (!strncmp(e->d_name, me, strlen(me))) continue;
      if (stat(p, &st) == 0 && (!old[0] || st.st_mtime < t)) { t = st.st_mtime; snprintf(old, sizeof old, "%s", p); }
    }
    closedir(d);
    if (!old[0] || remove(old) != 0) return;
    printf("SD hampir penuh, cache lama dihapus: %s\n", old);
  }
}
static void vc_cancel(void) {
  if (!vc_running) return;
  pthread_mutex_lock(&rmu); vc_stop = 1; pthread_mutex_unlock(&rmu);
  pthread_join(vc_th, NULL);
  vc_running = 0;
}
// VID_SWAPMEM_V1
static int vc_full(const char* file, double fps) {
  char p[1200]; struct stat sv, sc;
  vc_name(p, sizeof p, file, fps);
  return stat(file, &sv) == 0 && stat(p, &sc) == 0 && src_ok(p, &sv, &sc)
      && sc.st_size > 0 && sc.st_size % (off_t)vc_slot() == 0;
}
// 0 = cache siap atau sedang dibuat, -1 = tidak bisa
static int vc_start(const char* ff, const char* file, double fps) {
  struct stat sv, sc;
  vc_cancel();
  pthread_mutex_lock(&rmu);
  vc_built = 0; vc_done = vc_fail = vc_stop = 0; vc_t0 = now_s();
  vc_name(vc_path, sizeof vc_path, file, fps);
  snprintf(vc_tmp, sizeof vc_tmp, "%s.tmp", vc_path);
  if (stat(file, &sv) == 0 && stat(vc_path, &sc) == 0 && src_ok(vc_path, &sv, &sc)
      && sc.st_size > 0 && sc.st_size % (off_t)vc_slot() == 0) {
    vc_built = (unsigned)(sc.st_size / (off_t)vc_slot()); vc_done = 1;
  }
  const int ready = vc_done;
  pthread_mutex_unlock(&rmu);
  if (ready) { utime(vc_path, NULL); printf("cache siap\n"); fflush(stdout); return 0; }
  // VID_EXTRA_V1: lanjutkan konversi yang belum selesai
  unsigned have = 0;
  if (stat(file, &sv) == 0 && stat(vc_tmp, &sc) == 0 && src_ok(vc_tmp, &sv, &sc)) {
    have = (unsigned)(sc.st_size / (off_t)vc_slot());
    if (truncate(vc_tmp, (off_t)have * (off_t)vc_slot()) != 0) have = 0;
  }
  pthread_mutex_lock(&rmu); vc_built = vc_base = have; pthread_mutex_unlock(&rmu);
  if (have) printf("melanjutkan cache dari %u frame\n", have);
  {
    const double todo = src_dur * fps - have;
    const double need = (todo > 0 ? todo : 0) * (double)vc_slot() + 100e6;
    vc_room(file, need);
    struct statvfs fv;   // VID_RGB565_CACHE_V1: jangan memenuhi SD; kalau tidak muat, decode langsung
    char vd[1200]; snprintf(vd, sizeof vd, "%s", file);
    char* cut = strrchr(vd, '/'); if (cut) *cut = 0; else strcpy(vd, ".");
    if (rgb565 && statvfs(vd, &fv) == 0 && (double)fv.f_bavail * fv.f_frsize < need) {
      printf("cache RGB565 dilewati: SD kurang (butuh %.0f MB)\n", need / 1e6); return -1;
    }
  }
  src_mark(vc_tmp, file);
  vc_job.ff = ff; vc_job.file = file; vc_job.fps = fps;
  printf("menyiapkan cache sambil putar\n"); fflush(stdout);
  if (pthread_create(&vc_th, NULL, vc_thread, NULL) != 0) return -1;
  vc_running = 1;
  return 0;
}
// boleh mulai dari detik `pos`? Ya kalau sisa konversi (+ cadangan 25%) selesai sebelum pemutar menyusul.
static int vc_ready(double pos, double fps, double dur, double* frac) {
  pthread_mutex_lock(&rmu);
  const unsigned n = vc_built; const int done = vc_done || vc_fail;
  pthread_mutex_unlock(&rmu);
  const double el = now_s() - vc_t0, f = pos * fps, total = dur * fps;
  *frac = 0;
  if (done) return 1;
  if (el < 1 || !n || n < f + 3 * fps) { *frac = n / (f + 8 * fps); return 0; }
  (void)total; (void)dur;
  return 1;   // VID_YT_V1: cukup 3 dtk di depan
}

// VID_EXTRA_V1: tulisan besar di layar (hanya huruf yang dipakai), tampil 4 detik
static void ui_error(int dump, const char* msg) {
  static const char* ch = "ADEGIKLMNORUV";
  static const uint8_t font[13][7] = {
    {14,17,17,31,17,17,17}, {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {14,17,16,23,17,17,15},
    {14,4,4,4,4,4,14}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31}, {17,27,21,21,17,17,17},
    {17,25,21,19,17,17,17}, {14,17,17,17,17,17,14}, {30,17,17,30,20,18,17}, {17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4} };
  static uint8_t px[VF_W * VF_H];
  static const uint16_t pl[256] = { 0x0000, 0xFBE0 };
  const int len = (int)strlen(msg), x0 = (VF_W - len * 18) / 2;
  memset(px, 0, sizeof px);
  for (int i = 0; i < len; i++) {
    const char* p = strchr(ch, msg[i]); if (!p || !*p) continue;
    for (int y = 0; y < 21; y++) for (int x = 0; x < 15; x++)
      if (font[p - ch][y / 3] & (16 >> (x / 3))) px[(VF_H / 2 - 10 + y) * VF_W + x0 + i * 18 + x] = 1;
  }
  printf("pesan: %s\n", msg); fflush(stdout);
  if (dump) return;
  for (int i = 0; i < 40 && !stop; i++) { queue_frame(px, pl); usleep(100000); }
}
static void pos_save(const char* file, double pos, double dur) {
  char p[1100]; snprintf(p, sizeof p, "%s.pos", file);
  if (pos < 10 || (dur > 0 && pos > dur - 10)) { remove(p); return; }
  FILE* f = fopen(p, "w"); if (!f) return;
  fprintf(f, "%.1f\n", pos); fclose(f);
}
static double pos_load(const char* file, double dur) {
  char p[1100]; snprintf(p, sizeof p, "%s.pos", file);
  FILE* f = fopen(p, "r"); if (!f) return 0;
  double v = 0; if (fscanf(f, "%lf", &v) != 1 || !(v > 0) || (dur > 0 && v > dur - 10)) v = 0;
  fclose(f); return v;
}

// VID_FPS_PICK_V1: pilihan disimpan di <folder video>/.vid_fps (0 = Auto)
static void fpsp_path(char* out, size_t n, const char* file) {
  const char* c = strrchr(file, '/');
  snprintf(out, n, "%.*s.vid_fps", c ? (int)(c - file + 1) : 0, file);
}
static int fpsp_load(const char* file) {
  char p[1100]; fpsp_path(p, sizeof p, file);
  FILE* f = fopen(p, "r"); if (!f) return 0;
  int v = 0; if (fscanf(f, "%d", &v) != 1 || v < 5 || v > 30) v = 0;
  fclose(f); return v;
}
static void fpsp_save(const char* file, int v) {
  char p[1100]; fpsp_path(p, sizeof p, file);
  FILE* f = fopen(p, "w"); if (!f) return;
  fprintf(f, "%d\n", v); fclose(f);
}
static double fps_pick(double arg, int user, int cache) {
  double f = arg > 0 ? arg : src_fps > 0 ? src_fps : 24;
  if (arg <= 0) while (f > 30.5) f /= 2;
  if (user > 0 && user < f) f = user;              // tidak pernah melebihi fps asli video
  if (f < 5) f = 5;
  if (f > 30) f = 30;
  if (rgb565 && f > RGB_FPS) f = RGB_FPS;   // VID_RGB565_V1
  if (!user && cache && f > VC_FPS) f = VC_FPS;    // Auto = perilaku lama
  return f;
}

int main(int argc, char** argv) {
  const char *file = NULL, *ff = "ffmpeg", *dev = "/dev/spidev0.0", *dump = NULL;
  uint32_t hz = 40000000; int hs = 54, limit = 0, bufmb = VB_MB_DEF; double ss = 0, fps = 0, fillmax = VB_FILL_S; int adapt = 1, cache = 1, cacheonly = 0; const char* prog = NULL;   // VID_ADAPT_V1   // fps 0 = ikut video
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!strcmp(argv[i], "-f")) file = argv[i + 1];
    else if (!strcmp(argv[i], "-ff")) ff = argv[i + 1];
    else if (!strcmp(argv[i], "-fps")) fps = atof(argv[i + 1]);
    else if (!strcmp(argv[i], "-ss")) ss = atof(argv[i + 1]);
    else if (!strcmp(argv[i], "-hs")) hs = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-spihz")) hz = (uint32_t)strtoul(argv[i + 1], NULL, 0);
    else if (!strcmp(argv[i], "-spidev")) dev = argv[i + 1];
    else if (!strcmp(argv[i], "-bufmb")) bufmb = atoi(argv[i + 1]);       // VID_BUF_V1
    else if (!strcmp(argv[i], "-fill")) fillmax = atof(argv[i + 1]);
    else if (!strcmp(argv[i], "-adapt")) adapt = atoi(argv[i + 1]);
    else if (!strcmp(argv[i], "-cache")) cache = atoi(argv[i + 1]);       // VID_CACHE_V1: 0 = matikan
    else if (!strcmp(argv[i], "-cacheonly")) cacheonly = atoi(argv[i + 1]);   // VIDBG_V1
    else if (!strcmp(argv[i], "-rgb565")) rgb565 = atoi(argv[i + 1]) != 0;   // VID_RGB565_V1
    else if (!strcmp(argv[i], "-prog")) prog = argv[i + 1];   // VIDBG_V2: berkas progres
    else if (!strcmp(argv[i], "-dump")) { dump = argv[i + 1]; limit = 45; }   // tes tanpa SPI: tulis frame terakhir sebagai PPM
  }
  if (!file || !safe_path(file) || !safe_path(ff)) { fprintf(stderr, "pakai: %s -f FILE (karakter: A-Z a-z 0-9 spasi ( ) . _ - /)\n", argv[0]); return 1; }
  signal(SIGTERM, on_signal); signal(SIGINT, on_signal); signal(SIGPIPE, SIG_IGN);
  pthread_t th;
  if (!dump && !cacheonly) {   // VIDBG_V1: cache-only tidak menyentuh SPI
    if (vtx_open(dev, hz, hs) < 0) { fprintf(stderr, "link SPI gagal dibuka\n"); return 1; }
    pthread_create(&th, NULL, tx_thread, NULL);
  }
  probe(ff, file);
#ifdef VID_RGA
  {   // RGA untuk sumber sampai 720p (lebih besar: pipa YUV terlalu berat). Matikan: buat berkas .update/norga
    const char* root = getenv("REC_ROOT"); char off[512] = "";
    if (root) snprintf(off, sizeof off, "%s/.update/norga", root);
    if (!(off[0] && access(off, F_OK) == 0) && vid_w >= 64 && vid_h >= 64 && !(vid_w & 1) && !(vid_h & 1) && vid_w * vid_h <= 1280 * 720)
      use_rga = vrga_init(vid_w, vid_h, SRC_W, SRC_H);
    printf("vid: RGA %s\n", use_rga ? "dipakai" : "tidak dipakai"); fflush(stdout);
  }
#endif
  if (rgb565) {
    if (!dump && !cacheonly) {   // tanya dulu HP-nya (balasan pertama membawa kemampuan), sambil menampilkan loading
      vc_t0 = now_s();
      for (int i = 0; i < 100 && !vtx_caps && !stop; i++) { vc_loader(0); usleep(50000); }
    }
    q565 = (uint16_t*)malloc(F565_BYTES); s565 = (uint16_t*)malloc(F565_BYTES); held565 = (uint16_t*)calloc(1, F565_BYTES);
    if ((!dump && !cacheonly && !(vtx_caps & VTX_CAP_RGB565)) || !q565 || !s565 || !held565) {
      printf("rgb565 tidak bisa (firmware HP lama atau RAM kurang), pakai 256 warna\n");
      rgb565 = 0;
    } else printf("mode RGB565 (maks %d fps)\n", RGB_FPS);
  }
  const double fps_arg = fps;
  (void)fpsp_load;
  int fps_user = 0;   // VID_NOFPSPICK_V1: selalu Auto                       // VID_FPS_PICK_V1
  fps = fps_pick(fps_arg, fps_user, cache);
  printf("target %.3f fps\n", fps);
  rot_load(file);
  if (cacheonly) {   // VIDBG_V1: buat cache saja di latar belakang, tanpa SPI dan tanpa ring
    const long need_kb = (long)vid_w * vid_h * 3 / 2 * 6 / 1024 + 6144, have_kb = mem_avail_kb();
    if (!mem_ok(need_kb)) { printf("VIDBG_V2: RAM kurang (%ld kB, swap %ld kB), cache dilewati\n", have_kb, swap_free_kb()); return 2; }
    if (!fps_user && fps > VC_FPS) fps = VC_FPS;
    if (vc_start(ff, file, fps) != 0) return 3;
    for (int last = -1, t = 0; vc_running; t++) {   // VIDBG_V2: tulis "run <persen> <file>" tiap ~2 dtk
      pthread_mutex_lock(&rmu); const unsigned n = vc_built; const int end = vc_done || vc_fail; pthread_mutex_unlock(&rmu);
      if (end || stop) break;
      int pct = src_dur > 0 ? (int)(n * 90.0 / (src_dur * fps)) : 0;   // VIDBG_PCT_V1
      if (pct > 90) pct = 90;
      if (prog && pct != last && t % 10 == 0) {
        char tmp[1100]; snprintf(tmp, sizeof tmp, "%s.tmp", prog);
        FILE* f = fopen(tmp, "w");
        if (f) { fprintf(f, "run %d %s\n", pct, file); fclose(f); if (rename(tmp, prog) == 0) last = pct; }
      }
      usleep(200000);
    }
    if (vc_running) pthread_join(vc_th, NULL);
    if (vc_done && !stop) {   // VIDBG_AUDIO_V1: suara ikut disiapkan, supaya saat diputar tidak menunggu lagi
      va_start(ff, file);
      for (int last = -1, t = 0; va_pid > 0 && !stop; t++) {   // VIDBG_PCT_V1: suara = 90..99
        struct stat sa;
        if (prog && t % 10 == 0) {
          int pct = 90;
          if (src_dur > 0 && stat(va_tmp, &sa) == 0) pct += (int)(sa.st_size * 9.0 / (src_dur * 1000.0 * VA_BPMS));
          if (pct > 99) pct = 99;
          char tmp[1100]; snprintf(tmp, sizeof tmp, "%s.tmp", prog);
          FILE* f = pct != last ? fopen(tmp, "w") : NULL;
          if (f) { fprintf(f, "run %d %s\n", pct, file); fclose(f); if (rename(tmp, prog) == 0) last = pct; }
        }
        va_poll(); usleep(200000);
      }
      va_stop();   // dihentikan di tengah: .tmp dibuang, diulang saat cache latar dilanjutkan
    }
    return vc_done && !stop ? 0 : 3;   // VIDBG_DONE_V1: 0 hanya kalau benar-benar tuntas
  }
  {   // VID_LOWMEM_V1: perkiraan kasar: ~6 frame YUV420 (referensi + keluaran) + 6 MB program/buffer
    const long need_kb = (long)vid_w * vid_h * 3 / 2 * 6 / 1024 + 6144, have_kb = mem_avail_kb();
    printf("RAM bebas %ld kB, perkiraan butuh %ld kB\n", have_kb, need_kb);
    if (!(cache && vc_full(file, fps)) && !mem_ok(need_kb)) {
      printf("playerr: RAM tidak cukup untuk video %dx%d; kecilkan video (<=480p) atau tutup program lain\n", vid_w, vid_h);
      ui_error(dump != NULL, "RAM KURANG");
      return 2;
    }
  }
  // VID_BUF_V1: ring di RAM
  {
    const long need_kb = (long)vid_w * vid_h * 3 / 2 * 6 / 1024 + 6144, have_kb = mem_avail_kb();
    long bud_kb = have_kb > 0 ? have_kb - need_kb - 4096 : 8192;   // sisakan RAM untuk ffmpeg
    if (bufmb < 1) bufmb = 1;
    if (bud_kb > (long)bufmb * 1024) bud_kb = (long)bufmb * 1024;
    const size_t slot = rgb565 ? F565_BYTES : sizeof(vslot_t);   // VID_RGB565_V1
    ring_n = (int)(bud_kb * 1024 / (long)slot);
    if (ring_n < 8) ring_n = 8;
    void* mem = NULL;
    while (!(mem = malloc((size_t)ring_n * slot)) && ring_n > 4) ring_n /= 2;
    if (rgb565) ring565 = (uint8_t*)mem; else ring = (vslot_t*)mem;
    if (!mem) { printf("playerr: RAM habis untuk buffer video\n"); ui_error(dump != NULL, "RAM KURANG"); return 2; }
    printf("buffer %d frame (%.1f MB, %.1f dtk)\n", ring_n, ring_n * (double)slot / 1048576.0, ring_n / fps);
  }
  if (ss <= 0 && !dump) ss = pos_load(file, src_dur);   // VID_EXTRA_V1: lanjut nonton
  g_ff = ff; g_file = file; g_fps = fps; req_seek = 1; req_pos = ss;
  const int adapt_live = adapt;   // VID_CACHE_V1
  if (cache) { use_cache = vc_start(ff, file, fps) == 0; if (use_cache) adapt = 0; else cache = 0; }
  pthread_t pth;
  pthread_create(&pth, NULL, dec_thread, NULL);
  double step = 1.0 / fps;                       // selang waktu VIDEO per frame
  double wstep = step, dr = fps, twin = 0, pb0 = 0;    // VID_ADAPT_V1: selang waktu NYATA per frame; dr = laju decode terukur
  unsigned pd0 = 0; int dr_ok = 0;
  double pos = ss, t0 = now_s(), next = t0, tlog = t0, tprog = t0, tbuf = t0, t_pause = 0, t_eof = 0;
  t_ok = t0;
  unsigned frames = 0, f0 = 0, s0 = 0, m0 = 0, prevb = 0, rebufs = 0;
  int paused = 0, eof = 0, got = 0, buffering = 1, initial = 1;
  double spd = 1.0;
  double mt = t0; unsigned mf = 0;   // VID_FPS_PICK_V1: pengukur fps nyata
  // VID_AUDIO_V1
  double a_start = ss, a_wait = 0; int a_off_gen = 0, a_resync = 0; long a_ofs = -1;
  if (!dump) {
    va_start(ff, file); va_seek(ss);
    char p[1100]; snprintf(p, sizeof p, "%s", file);
    char* c = strrchr(p, '/'); snprintf(c ? c + 1 : p, 16, ".vid_aoff");   // opsional: koreksi jeda (ms)
    FILE* f = fopen(p, "r"); if (f) { if (fscanf(f, "%ld", &a_ofs) != 1) a_ofs = -1; fclose(f); }
  }
  vtx_use_sparse = 0;   // VID_PANEL_V2: frame penuh, supaya area bekas panel langsung tergambar lagi
  while (!stop) {
    st_pos = (uint32_t)(pos * 1000); st_dur = (uint32_t)(src_dur * 1000);
    const unsigned b = dump ? 0 : vtx_buttons, rise = b & ~prevb; prevb = b;
    const double t = now_s();
    if (b & BTN_QUIT) break;
    static double t_loop, gap_max;   // VID_LINKDIAG_V1
    if (t_loop > 0 && t - t_loop > gap_max) gap_max = t - t_loop;
    t_loop = t;
    if (!dump && t - t_ok > (ever_ok ? 12.0 : 25.0)) {
      printf("link ke S3 putus: %.1f dtk, gagal=%u (S3 tak siap=%u), loop terlama=%.1f dtk, RAM %ld kB, swap %ld kB\n",
             t - t_ok, tx_fail, tx_slow, gap_max, mem_avail_kb(), swap_free_kb());
      break;
    }
    if (rise & BTN_OK) { paused = !paused; if (paused) t_pause = t; else next += t - t_pause; }
    int seek = 0;
    if (rise & BTN_LEFT)  { pos = pos > 10 ? pos - 10 : 0; seek = 1; }
    if (rise & BTN_RIGHT) { pos += 10; seek = 1; }
    if (rise & BTN_QSAVE) { pos = src_dur * vtx_s3_fps / 1000.0; seek = 1; }   // VID_LFX_MEWAH: geser progres
    if (rise & BTN_QLOAD && vtx_s3_fps >= 25 && vtx_s3_fps <= 200) { const double o = spd; spd = vtx_s3_fps / 100.0; if (o != 1.0 && spd == 1.0) a_resync = 1; }
    if (rise & BTN_UP)    { rot = (rot + 90) % 360; rot_save(file); seek = 1; }   // VID_ROT_V1: putar manual
    if (cache) {   // VID_CACHE_V2
      pthread_mutex_lock(&rmu); const int failed = vc_fail; pthread_mutex_unlock(&rmu);
      if (rise & BTN_UP) { if (vc_start(ff, file, fps) != 0) vc_fail = 1; t_ok = now_s(); }   // VID_FPSLINK_V1   // arah baru (tombol sudah memutar rot)
      else if (failed) {   // konversi gagal: kembali decode langsung dari posisi sekarang
        printf("cache gagal, decode langsung\n"); fflush(stdout);
        vc_cancel(); cache = 0; adapt = adapt_live; wstep = step; seek = 1;
        pthread_mutex_lock(&rmu); use_cache = 0; pthread_mutex_unlock(&rmu);
      }
    }
    if ((rise & BTN_QLOAD) && vtx_s3_fps >= 1000 && vtx_s3_fps <= 1030) {   // VID_FPS_PICK_V1: 1000 = Auto
      fps_user = vtx_s3_fps - 1000; fpsp_save(file, fps_user);
      const double nf = fps_pick(fps_arg, fps_user, cache);
      if (nf != fps) {
        pthread_mutex_lock(&rmu); fps = g_fps = nf; pthread_mutex_unlock(&rmu);
        step = wstep = 1.0 / fps; dr_ok = 0; seek = 1;
        if (cache && vc_start(ff, file, fps) != 0) vc_fail = 1;
        t_ok = now_s();   // VID_FPSLINK_V1
        printf("target %.3f fps\n", fps); fflush(stdout);
      }
    }
    if (paused || buffering || eof || seek) { mt = t; mf = frames; st_real = 0; }
    else if (t - mt >= 1.5) { st_real = (uint16_t)((frames - mf) * 10 / (t - mt) + 0.5); mt = t; mf = frames; }
    st_pref = (uint16_t)fps_user; st_eff = (uint16_t)(fps * 10 + 0.5);
    va_poll();
    if (seek || a_resync) { va_pause = 1; va_seek(pos); a_start = pos; a_wait = 0; a_resync = 0; }
    va_pause = paused || eof || buffering || spd != 1.0;
    if (seek) {                                         // buang ring, thread decode membuka ulang di posisi baru
      pthread_mutex_lock(&rmu);
      r_head = 0; r_cnt = 0; p_eof = 0; ring_gen++; req_seek = 1; req_pos = pos;
      pthread_cond_signal(&r_space);
      pthread_mutex_unlock(&rmu);
      eof = 0; t_eof = 0; paused = 0; next = now_s(); buffering = 1; tbuf = next; initial = 0;
    }
    int cnt, pe;
    ring_stat(&cnt, &pe);
    if (pe && cnt == 0 && buffering) {   // VID_EXTRA_V1: tidak ada frame untuk diputar
      if (!got) { ui_error(dump != NULL, "VIDEO GAGAL"); break; }
      buffering = 0; eof = 1; t_eof = t; continue;
    }
    if (!paused && !eof && !buffering && cnt == 0) {
      if (pe) { eof = 1; t_eof = t; printf("selesai\n"); if (dump) break; }
      else { buffering = 1; tbuf = t; rebufs++; printf("buffer habis, mengisi ulang (%u)\n", rebufs); fflush(stdout); }
    }
    if (paused || eof) {                               // tahan frame terakhir; kirim ulang supaya tombol tetap terbaca
      if (got) show_held();
      if (eof && !paused && (b & (BTN_FIRE | BTN_USE))) break;
      if (eof && !paused && t_eof > 0 && t - t_eof > 2.0) break;   // VID_POLISH_V1: keluar otomatis
      usleep(100000); continue;
    }
    if (buffering) {
      double frac = 1, af = 1;   // VID_CACHE_V2: tunggu pembuat cache, tampilkan loading
      const int vok = !cache || vc_ready(pos, fps, src_dur, &frac);
      // VID_AUDLOAD_V1: audio (ffmpeg di latar belakang) juga ditunggu di loading yang sama, bukan di frame beku
      const int aok = dump || !vtx_aud_out || spd != 1.0 || va_ready_enough(&af);
      if (!vok || !aok) {
        vc_loader(vok ? af : (aok ? frac : (frac < af ? frac : af)));
        usleep(100000); tbuf = now_s(); continue;
      }
      const double el = t - tbuf, rate = el > 0.3 ? cnt / el : 0;
      const int rb = (int)(fps * 8), need = initial || rb > ring_n ? ring_n : rb;   // isi ulang cukup ~8 dtk
      if (cnt >= need || (cache && cnt >= (int)(fps * 2)) || pe || (dump && cnt > 0) || (cnt >= (int)(fps * 2) && rate >= fps * 1.3) || (el >= fillmax && cnt >= (int)fps)) {
        buffering = 0; initial = 0; next = now_s();
        if (p_busy > 0.2 && p_done > 0) { dr = p_done / p_busy; dr_ok = 1; }                // VID_ADAPT_V1
        pb0 = p_busy; pd0 = p_done; twin = next;
        printf("mulai putar, buffer %d frame, decode %.1f fps\n", cnt, rate); fflush(stdout);
      } else {
        if (got) show_held(); else { t_ok = t; if (rgb565 && !dump) vc_loader((double)cnt / (need > 0 ? need : 1)); }   // sebelum frame pertama: jangan dianggap link putus
        if (t - tprog >= 2.0) { printf("mengisi buffer %d/%d (decode %.1f fps)\n", cnt, need, rate); fflush(stdout); tprog = t; }
        usleep(100000); continue;
      }
    }
    // VID_AUDIO_V1: jam audio HP = patokan. Video menunggu kalau mendahului, frame dibuang kalau tertinggal.
    int sync = 0;
    if (!dump && got && vtx_aud_out && !va_fail && spd == 1.0 && a_off_gen != (int)va_gen) {
      const long clk = vtx_aud_gen == va_gen ? (long)vtx_aud_clock : 0;
      const long lag = a_ofs >= 0 ? a_ofs : (vtx_aud_out == 1 ? 180 : 0);
      if (va_eof && clk >= va_sent_ms() - 300) a_off_gen = (int)va_gen;       // audio lebih pendek dari video
      else if (!clk) {
        if (a_wait == 0) a_wait = t;
        if (va_ready && t - a_wait > 5.0) { a_off_gen = (int)va_gen; printf("audio tidak mulai, lanjut tanpa sinkron\n"); }
        else { if (got) show_held(); usleep(40000); next = now_s(); continue; }
      } else {
        const double ahead = pos - (a_start + (clk - lag) / 1000.0);
        if (ahead > step) { usleep(10000); if (got && t - t_ok > 0.2) show_held(); next = now_s(); continue; }
        if (ahead < -2 * step && cnt > 1) {                                   // tertinggal: lewati satu frame
          pthread_mutex_lock(&rmu); r_head = (r_head + 1) % ring_n; r_cnt--; pthread_cond_signal(&r_space); pthread_mutex_unlock(&rmu);
          pos += step; continue;
        }
        sync = 1;
      }
    }
    pthread_mutex_lock(&rmu);                           // ambil satu frame dari ring
    if (rgb565) memcpy(held565, ring565 + (size_t)r_head * F565_BYTES, F565_BYTES);
    else { memcpy(held_pix, ring[r_head].pix, sizeof held_pix); memcpy(held_pal, ring[r_head].pal, sizeof held_pal); }
    r_head = (r_head + 1) % ring_n; r_cnt--;
    pthread_cond_signal(&r_space);
    pthread_mutex_unlock(&rmu);
    if (adapt && !sync) {                               // VID_ADAPT_V1: laju putar mengikuti laju decode
      if (t - twin >= 1.0) {                            // laju decode = frame jadi / waktu KERJA thread decode (bukan waktu menunggu ring)
        const double db = p_busy - pb0; const unsigned dn = p_done - pd0;
        if (db > 0.25 && dn > 0) { const double m = dn / db; dr = dr_ok ? 0.6 * dr + 0.4 * m : m; dr_ok = 1; pb0 = p_busy; pd0 = p_done; twin = t; }
      }
      double cur = dr * (0.8 + 0.4 * (double)cnt / ring_n);   // ring hampir kosong: lebih pelan; hampir penuh: lebih cepat
      if (cur > fps) cur = fps;
      if (cur < fps * 0.2) cur = fps * 0.2;
      wstep = 1.0 / cur;
    }
    got = 1; frames++; pos += step; { double w = wstep / spd;   // VID_YT_V1: kalau hampir menyusul cache, pelankan (jangan berhenti)
      if (cache) {
        pthread_mutex_lock(&rmu); const unsigned n = vc_built; const int done = vc_done; pthread_mutex_unlock(&rmu);
        const double el = now_s() - vc_t0, rate = el > 1 ? (n - vc_base) / el : 0;
        if (!sync && !done && rate > 0 && n - pos * fps < 6 * fps) { double m = 1.0 / (rate * 0.95); if (m > 2.5 / fps) m = 2.5 / fps; if (m > w) w = m; }
      }
      next += w; }
    if (!dump && frames % 100 == 0) pos_save(file, pos, src_dur);   // VID_EXTRA_V1
    if (!dump) show_held();
    if (dump && (int)frames >= limit) break;
    const double tn = now_s();
    if (!dump && tn - tlog >= 5.0) {
      int c2, e2; ring_stat(&c2, &e2);
      printf("%.0f dtk  putar=%.1f fps  kirim=%.1f fps  decode=%.1f fps  buffer=%d/%d  isi_ulang=%u  laju=%.1f  dual=%d\n", pos,
             (frames - f0) / (tn - tlog), (sent - s0) / (tn - tlog), (p_made - m0) / (tn - tlog), c2, ring_n, rebufs, 1.0 / wstep, (vtx_caps & VTX_CAP_DUAL) != 0); fflush(stdout);
      f0 = frames; s0 = sent; m0 = p_made; tlog = tn;
    }
    const double tw = now_s();
    if (sync) { usleep(5000); next = now_s(); }
    else if (next > tw) usleep((useconds_t)((next - tw) * 1e6)); else if (tw - next > 0.5) next = tw;
  }
  if (frames && !dump) { if (eof) pos_save(file, 0, 0); else pos_save(file, pos, src_dur); }   // VID_EXTRA_V1
  va_stop();
  vc_cancel();   // VID_CACHE_V2: konversi yang belum selesai dibuang
  pthread_mutex_lock(&rmu); p_stop = 1; pthread_cond_signal(&r_space); pthread_mutex_unlock(&rmu);
  pthread_join(pth, NULL);
  { const int st = dec ? pclose(dec) : 0;
    if (eof && st != 0) printf("peringatan: ffmpeg berhenti tidak normal (status %d), kemungkinan RAM habis\n", st); }
  free(ring); free(ring565);
  if (dump) {
    FILE* f = fopen(dump, "wb");
    if (f) {
      fprintf(f, "P6\n%d %d\n255\n", VF_W, VF_H);
      for (int i = 0; i < VF_W * VF_H; i++) { const uint16_t c = rgb565 ? held565[i] : held_pal[held_pix[i]];
        const uint8_t rgb[3] = { (uint8_t)((c >> 11) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31) };
        fwrite(rgb, 1, 3, f); }
      fclose(f);
    }
    printf("frames=%u\n", frames);
  }
  return 0;
}
