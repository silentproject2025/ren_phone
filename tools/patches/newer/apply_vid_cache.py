#!/usr/bin/env python3
# VID_CACHE_V1: video di-decode sekali ke file cache di SD, lalu diputar dari cache (tanpa decode saat nonton).
# Jalankan dari root repo ren_phone:  python3 apply_vid_cache.py
# Semua edit diperiksa dulu; kalau ada yang tidak cocok, tidak ada file yang diubah.
import os, sys

F = "firmware/spi_link/vid/vid.c"
C = "CHANGELOG.md"
for p in (F, C):
    if not os.path.isfile(p):
        sys.exit("Jalankan dari root repo ren_phone (file tidak ada: %s)." % p)
s = open(F, encoding="utf-8", newline="").read()
if "VID_CACHE_V1" in s:
    sys.exit("Patch sudah terpasang.")
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")

def sub(old, new):
    global s
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor ketemu %dx: %r\nTidak ada file yang diubah." % (n, old[:70]))
    s = s.replace(old, new)

sub('#include <pthread.h>\n', '#include <pthread.h>\n#include <sys/stat.h>\n')

# variabel cache
sub("static void* dec_thread(void* a) {\n",
r'''// VID_CACHE_V1: frame jadi (vslot_t berurutan) disimpan di <video>.r<rot>.f<fps>.vc
#define VC_FPS 14.0
static int use_cache;
static char vc_path[1200];

static void* dec_thread(void* a) {
''')

# thread: baca dari cache
sub('''  static uint8_t buf[SRC_BYTES], turned[SRC_BYTES];
  (void)a;
''', '''  static uint8_t buf[SRC_BYTES], turned[SRC_BYTES];
  static vslot_t cs;
  FILE* cf = NULL;   // VID_CACHE_V1
  (void)a;
''')
sub('''    req_seek = 0;
    pthread_mutex_unlock(&rmu);
    if (stp) break;
    if (sk) {
''', '''    req_seek = 0;
    const int uc = use_cache;
    pthread_mutex_unlock(&rmu);
    if (stp) break;
    if (uc) {   // VID_CACHE_V1
      if (sk) {
        if (cf) fclose(cf);
        cf = fopen(vc_path, "rb");
        if (cf) fseeko(cf, (off_t)(sp * g_fps) * (off_t)sizeof cs, SEEK_SET);
      }
      const int ok = cf && fread(&cs, sizeof cs, 1, cf) == 1;
      pthread_mutex_lock(&rmu);
      if (g == ring_gen) {
        if (!ok) p_eof = 1;
        else if (r_cnt < ring_n) { ring[(r_head + r_cnt) % ring_n] = cs; r_cnt++; p_made++; }
      }
      pthread_mutex_unlock(&rmu);
      continue;
    }
    if (sk) {
''')

# konversi
sub("int main(int argc, char** argv) {\n",
r'''// VID_CACHE_V1: layar "menyiapkan video": garis putih bergerak (penuh = selesai)
static void vc_progress(double frac) {
  static uint8_t px[VF_W * VF_H];
  static const uint16_t pl[256] = { 0x0000, 0xFFFF, 0x4208 };
  const int w = frac < 0 ? 0 : frac > 1 ? 240 : (int)(frac * 240);
  memset(px, 0, sizeof px);
  for (int y = VF_H / 2 - 4; y < VF_H / 2 + 4; y++)
    for (int x = 0; x < 240; x++) px[y * VF_W + (VF_W - 240) / 2 + x] = x < w ? 1 : 2;
  queue_frame(px, pl);
}
// 0 = cache siap, -1 = gagal atau dibatalkan (pemutar kembali ke mode lama)
static int vc_build(const char* ff, const char* file, double fps, double dur, int dump) {
  struct stat sv, sc;
  char tmp[1220];
  snprintf(vc_path, sizeof vc_path, "%s.r%d.f%d.vc", file, rot, (int)(fps * 1000 + 0.5));
  if (stat(file, &sv) == 0 && stat(vc_path, &sc) == 0 && sc.st_mtime >= sv.st_mtime
      && sc.st_size > 0 && sc.st_size % (off_t)sizeof(vslot_t) == 0) { printf("cache siap\n"); fflush(stdout); return 0; }
  snprintf(tmp, sizeof tmp, "%s.tmp", vc_path);
  FILE* out = fopen(tmp, "wb");
  if (!out) { perror("cache"); return -1; }
  FILE* in = open_decoder(ff, file, 0, fps);
  if (!in) { fclose(out); remove(tmp); return -1; }
  static uint8_t buf[SRC_BYTES], turned[SRC_BYTES];
  static vslot_t sl;
  unsigned n = 0; int bad = 0;
  double tl = 0, tp = now_s();
  printf("menyiapkan cache (sekali saja)\n"); fflush(stdout);
  npal = 0;
  while (!stop && fread(buf, 1, SRC_BYTES, in) == SRC_BYTES) {
    rotate_frame((const uint16_t*)buf, (uint16_t*)turned);
    convert(turned);
    memcpy(sl.pix, out_pix, sizeof sl.pix); memcpy(sl.pal, pal, sizeof sl.pal);
    if (fwrite(&sl, sizeof sl, 1, out) != 1) { printf("cache: SD penuh atau gagal tulis\n"); bad = 1; break; }
    n++;
    const double t = now_s();
    if (!dump) {
      if (vtx_buttons & BTN_QUIT) { stop = 1; break; }
      if (t - tl >= 0.5) { vc_progress(dur > 0 ? n / (dur * fps) : 0); tl = t; t_ok = t; }
    }
    if (t - tp >= 5.0) { printf("cache %u frame (%.0f dtk video)\n", n, n / fps); fflush(stdout); tp = t; }
  }
  const int st = pclose(in);
  if (fclose(out) != 0) bad = 1;
  npal = 0;
  if (stop || bad || st != 0 || !n || rename(tmp, vc_path) != 0) { remove(tmp); return -1; }
  sync();
  return 0;
}

int main(int argc, char** argv) {
''')

sub('double ss = 0, fps = 0, fillmax = VB_FILL_S; int adapt = 1;', 'double ss = 0, fps = 0, fillmax = VB_FILL_S; int adapt = 1, cache = 1;')
sub('    else if (!strcmp(argv[i], "-adapt")) adapt = atoi(argv[i + 1]);\n',
    '    else if (!strcmp(argv[i], "-adapt")) adapt = atoi(argv[i + 1]);\n'
    '    else if (!strcmp(argv[i], "-cache")) cache = atoi(argv[i + 1]);       // VID_CACHE_V1: 0 = matikan\n')
sub('  if (fps > 30) fps = 30;\n', '  if (fps > 30) fps = 30;\n  if (cache && fps > VC_FPS) fps = VC_FPS;   // VID_CACHE_V1\n')

# bangun cache sebelum thread decode mulai
sub('  g_ff = ff; g_file = file; g_fps = fps; req_seek = 1; req_pos = ss;\n',
    '''  g_ff = ff; g_file = file; g_fps = fps; req_seek = 1; req_pos = ss;
  const int adapt_live = adapt;   // VID_CACHE_V1
  if (cache) { use_cache = vc_build(ff, file, fps, src_dur, dump != NULL) == 0; if (use_cache) adapt = 0; t_ok = now_s(); }
''')

# putar 90 derajat: perlu cache untuk arah baru
sub('    if (seek) {                                         // buang ring, thread decode membuka ulang di posisi baru\n',
    '''    if (cache && (rise & BTN_UP)) {   // VID_CACHE_V1
      const int ok = vc_build(ff, file, fps, src_dur, dump != NULL) == 0;
      pthread_mutex_lock(&rmu); use_cache = ok; pthread_mutex_unlock(&rmu);
      adapt = ok ? 0 : adapt_live; wstep = step; t_ok = now_s();
      if (stop) break;
    }
    if (seek) {                                         // buang ring, thread decode membuka ulang di posisi baru
''')

# durasi untuk garis progres
sub('static double src_fps;', 'static double src_dur;      // VID_CACHE_V1: detik\nstatic double src_fps;')
sub('    const char* m = strstr(line, "rotation of ");\n',
    '''    const char* du = strstr(line, "Duration: ");
    int dh_, dm_; double ds_;
    if (du && sscanf(du + 10, "%d:%d:%lf", &dh_, &dm_, &ds_) == 3) src_dur = dh_ * 3600 + dm_ * 60 + ds_;
    const char* m = strstr(line, "rotation of ");
''')

c = open(C, encoding="utf-8", newline="").read()
cn = "\r\n" if "\r\n" in c else "\n"
c = c.replace("\r\n", "\n")
a = "## Unreleased\n\n"
if "VID_CACHE_V1" not in c and c.count(a) == 1:
    c = c.replace(a, a + "- Changed: Luckfox video player decodes each video once into a cache file next to it (`<video>.r<rot>.f<fps>.vc`, about 54 MB per minute) and plays from that at up to 14 fps (VID_CACHE_V1). `-cache 0` turns it off. Not yet tested on a device.\n", 1)
    open(C, "w", encoding="utf-8", newline="").write(c.replace("\n", cn))
open(F, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
print("OK: VID_CACHE_V1 terpasang.")
