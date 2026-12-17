#!/usr/bin/env python3
# VID_CACHE_V2: cache video dibuat diangsur di thread sendiri (putar mulai sebelum selesai) + loading "3 komet" seperti boot.
# Perlu VID_CACHE_V1. Jalankan dari root repo ren_phone:  python3 apply_vid_cache2.py
import os, sys

F = "firmware/spi_link/vid/vid.c"
C = "CHANGELOG.md"
for p in (F, C):
    if not os.path.isfile(p):
        sys.exit("Jalankan dari root repo ren_phone (file tidak ada: %s)." % p)
s = open(F, encoding="utf-8", newline="").read()
if "VID_CACHE_V2" in s:
    sys.exit("Patch sudah terpasang.")
if "VID_CACHE_V1" not in s:
    sys.exit("Pasang apply_vid_cache.py (V1) dulu.")
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")

def sub(old, new):
    global s
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor ketemu %dx: %r\nTidak ada file yang diubah." % (n, old[:70]))
    s = s.replace(old, new)

sub('#include "vtx.h"\n', r'''#include "vtx.h"
#include <math.h>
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
''')

sub("static char vc_path[1200];\n", r'''static char vc_path[1200], vc_tmp[1220];
// VID_CACHE_V2: keadaan pembuat cache (dilindungi rmu)
static unsigned vc_built;
static int vc_done, vc_fail, vc_stop, vc_running;
static double vc_t0;
''')

# pembaca: ikuti pembuat cache
sub("  FILE* cf = NULL;   // VID_CACHE_V1\n", "  FILE* cf = NULL;   // VID_CACHE_V1\n  unsigned ci = 0;\n")
a = s.index("    if (uc) {   // VID_CACHE_V1\n")
b = s.index("    if (sk) {\n", s.index("      continue;\n    }\n", a))
s = s[:a] + r'''    if (uc) {   // VID_CACHE_V1 / V2
      if (sk) { if (cf) fclose(cf); cf = NULL; ci = (unsigned)(sp * g_fps); }
      pthread_mutex_lock(&rmu);
      const unsigned built = vc_built; const int done = vc_done;
      if (!cf && ci < built) {   // dibuka di bawah kunci: nama file tidak berganti di tengah
        cf = fopen(done ? vc_path : vc_tmp, "rb");
        if (cf) fseeko(cf, (off_t)ci * (off_t)sizeof cs, SEEK_SET);
      }
      pthread_mutex_unlock(&rmu);
      if (ci >= built && !done) { usleep(20000); continue; }   // belum jadi: tunggu
      const int ok = ci < built && cf && fread(&cs, sizeof cs, 1, cf) == 1;
      pthread_mutex_lock(&rmu);
      if (g == ring_gen) {
        if (!ok) p_eof = 1;
        else if (r_cnt < ring_n) { ring[(r_head + r_cnt) % ring_n] = cs; r_cnt++; p_made++; ci++; }
      }
      pthread_mutex_unlock(&rmu);
      continue;
    }
''' + s[b:]

# pembuat cache + loader
a = s.index('// VID_CACHE_V1: layar "menyiapkan video"')
b = s.index("int main(int argc, char** argv) {\n")
s = s[:a] + r'''// VID_CACHE_V2: loading "3 komet" (sama dengan boot) + garis progres tipis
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
  FILE* out = fopen(vc_tmp, "wb");
  FILE* in = out ? open_decoder(vc_job.ff, vc_job.file, 0, vc_job.fps) : NULL;
  unsigned n = 0; int bad = !out || !in, st = 0, quit = 0;
  npal = 0;
  while (!bad && fread(buf, 1, SRC_BYTES, in) == SRC_BYTES) {
    rotate_frame((const uint16_t*)buf, (uint16_t*)turned);
    convert(turned);
    memcpy(sl.pix, out_pix, sizeof sl.pix); memcpy(sl.pal, pal, sizeof sl.pal);
    if (fwrite(&sl, sizeof sl, 1, out) != 1 || fflush(out) != 0) { printf("cache: SD penuh atau gagal tulis\n"); bad = 1; break; }
    pthread_mutex_lock(&rmu); vc_built = ++n; quit = vc_stop || stop; pthread_mutex_unlock(&rmu);
    if (quit) break;
  }
  if (in) st = pclose(in);
  if (out && fclose(out) != 0) bad = 1;
  npal = 0;
  pthread_mutex_lock(&rmu);
  if (!quit && !bad && st == 0 && n && rename(vc_tmp, vc_path) == 0) vc_done = 1;
  else { remove(vc_tmp); if (!quit) vc_fail = 1; }
  pthread_mutex_unlock(&rmu);
  if (vc_done) { sync(); printf("cache selesai: %u frame\n", n); fflush(stdout); }
  return NULL;
}
static void vc_cancel(void) {
  if (!vc_running) return;
  pthread_mutex_lock(&rmu); vc_stop = 1; pthread_mutex_unlock(&rmu);
  pthread_join(vc_th, NULL);
  vc_running = 0;
}
// 0 = cache siap atau sedang dibuat, -1 = tidak bisa
static int vc_start(const char* ff, const char* file, double fps) {
  struct stat sv, sc;
  vc_cancel();
  pthread_mutex_lock(&rmu);
  vc_built = 0; vc_done = vc_fail = vc_stop = 0; vc_t0 = now_s();
  snprintf(vc_path, sizeof vc_path, "%s.r%d.f%d.vc", file, rot, (int)(fps * 1000 + 0.5));
  snprintf(vc_tmp, sizeof vc_tmp, "%s.tmp", vc_path);
  if (stat(file, &sv) == 0 && stat(vc_path, &sc) == 0 && sc.st_mtime >= sv.st_mtime
      && sc.st_size > 0 && sc.st_size % (off_t)sizeof(vslot_t) == 0) {
    vc_built = (unsigned)(sc.st_size / (off_t)sizeof(vslot_t)); vc_done = 1;
  }
  const int ready = vc_done;
  pthread_mutex_unlock(&rmu);
  if (ready) { printf("cache siap\n"); fflush(stdout); return 0; }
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
  if (el < 3 || !n || n < f + 2 * fps) { *frac = n / (f + 8 * fps); return 0; }
  if (dur <= 0) return n >= f + 8 * fps;
  const double rate = n / el, left = total > n ? total - n : 0;
  const double need = total - 0.75 * rate * (total - f) / fps;   // frame minimal yang harus sudah jadi
  *frac = need > 0 ? n / need : 1;
  return left / rate <= 0.75 * (total - f) / fps;
}

''' + s[b:]

sub('  if (cache) { use_cache = vc_build(ff, file, fps, src_dur, dump != NULL) == 0; if (use_cache) adapt = 0; t_ok = now_s(); }\n',
    '  if (cache) { use_cache = vc_start(ff, file, fps) == 0; if (use_cache) adapt = 0; else cache = 0; }\n')

a = s.index("    if (cache && (rise & BTN_UP)) {   // VID_CACHE_V1\n")
b = s.index("    if (seek) {                                         // buang ring", a)
s = s[:a] + '''    if (cache) {   // VID_CACHE_V2
      pthread_mutex_lock(&rmu); const int failed = vc_fail; pthread_mutex_unlock(&rmu);
      if ((rise & BTN_UP) && vc_start(ff, file, fps) != 0) vc_fail = 1;   // arah baru (tombol sudah memutar rot)
      else if (failed) {   // konversi gagal: kembali decode langsung dari posisi sekarang
        printf("cache gagal, decode langsung\\n"); fflush(stdout);
        vc_cancel(); cache = 0; adapt = adapt_live; wstep = step; seek = 1;
        pthread_mutex_lock(&rmu); use_cache = 0; pthread_mutex_unlock(&rmu);
      }
    }
''' + s[b:]

sub('    if (buffering) {\n', '''    if (buffering) {
      double frac;   // VID_CACHE_V2: tunggu pembuat cache, tampilkan loading
      if (cache && !vc_ready(pos, fps, src_dur, &frac)) {
        vc_loader(frac);
        usleep(100000); tbuf = now_s(); continue;
      }
''')
sub("  pthread_mutex_lock(&rmu); p_stop = 1; pthread_cond_signal(&r_space);",
    "  vc_cancel();   // VID_CACHE_V2: konversi yang belum selesai dibuang\n  pthread_mutex_lock(&rmu); p_stop = 1; pthread_cond_signal(&r_space);")

c = open(C, encoding="utf-8", newline="").read()
cn = "\r\n" if "\r\n" in c else "\n"
c = c.replace("\r\n", "\n")
h = "## Unreleased\n\n"
if "VID_CACHE_V2" not in c and c.count(h) == 1:
    c = c.replace(h, h + "- Changed: the video cache is now built in the background and playback starts as soon as the rest can finish in time; while waiting the player shows the boot loader comets (VID_CACHE_V2). Not yet tested on a device.\n", 1)
    open(C, "w", encoding="utf-8", newline="").write(c.replace("\n", cn))
open(F, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
print("OK: VID_CACHE_V2 terpasang.")
