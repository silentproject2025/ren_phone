#!/usr/bin/env python3
# VID_EXTRA_V1: lanjut nonton, pesan error di layar, cache bisa dilanjutkan, hapus cache lama kalau SD hampir penuh.
# Perlu VID_CACHE_V2. Jalankan dari root repo ren_phone:  python3 apply_vid_extra.py
import os, sys

F = "firmware/spi_link/vid/vid.c"
C = "CHANGELOG.md"
if not os.path.isfile(F):
    sys.exit("Jalankan dari root repo ren_phone.")
s = open(F, encoding="utf-8", newline="").read()
if "VID_EXTRA_V1" in s:
    sys.exit("Patch sudah terpasang.")
if "VID_CACHE_V2" not in s:
    sys.exit("Pasang apply_vid_cache2.py dulu.")
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")

def sub(old, new):
    global s
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor ketemu %dx: %r\nTidak ada file yang diubah." % (n, old[:70]))
    s = s.replace(old, new)

sub('#include <sys/stat.h>\n', '#include <sys/stat.h>\n#include <sys/statvfs.h>   // VID_EXTRA_V1\n#include <dirent.h>\n#include <utime.h>\n')
sub("static int vc_done, vc_fail, vc_stop, vc_running;\n", "static int vc_done, vc_fail, vc_stop, vc_running;\nstatic unsigned vc_base;   // VID_EXTRA_V1: frame dari sesi sebelumnya\n")

# pembuat cache: bisa melanjutkan .tmp
a = s.index("static void* vc_thread(void* a) {\n")
b = s.index("static void vc_cancel(void) {\n")
s = s[:a] + r'''static void* vc_thread(void* a) {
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
    pthread_mutex_lock(&rmu); quit = quit || vc_stop || stop; pthread_mutex_unlock(&rmu);
    if (base && n == base && st != 0 && !quit && !bad) {   // lompat tidak didukung video ini: ulang dari awal
      pthread_mutex_lock(&rmu); vc_built = vc_base = base = 0; pthread_mutex_unlock(&rmu);
      continue;
    }
    break;
  }
  npal = 0;
  pthread_mutex_lock(&rmu);
  if (!quit && !bad && st == 0 && n && rename(vc_tmp, vc_path) == 0) vc_done = 1;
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
''' + s[b:]

sub('  if (ready) { printf("cache siap\\n"); fflush(stdout); return 0; }\n',
    r'''  if (ready) { utime(vc_path, NULL); printf("cache siap\n"); fflush(stdout); return 0; }
  // VID_EXTRA_V1: lanjutkan konversi yang belum selesai
  unsigned have = 0;
  if (stat(file, &sv) == 0 && stat(vc_tmp, &sc) == 0 && sc.st_mtime >= sv.st_mtime) {
    have = (unsigned)(sc.st_size / (off_t)sizeof(vslot_t));
    if (truncate(vc_tmp, (off_t)have * (off_t)sizeof(vslot_t)) != 0) have = 0;
  }
  pthread_mutex_lock(&rmu); vc_built = vc_base = have; pthread_mutex_unlock(&rmu);
  if (have) printf("melanjutkan cache dari %u frame\n", have);
  {
    const double todo = src_dur * fps - have;
    vc_room(file, (todo > 0 ? todo : 0) * sizeof(vslot_t) + 100e6);
  }
''')
sub("const double rate = n / el, left", "const double rate = (n - vc_base) / el, left")

# pesan error dan posisi terakhir
sub("int main(int argc, char** argv) {\n", r'''// VID_EXTRA_V1: tulisan besar di layar (hanya huruf yang dipakai), tampil 4 detik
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

int main(int argc, char** argv) {
''')
sub('tutup program lain\\n", vid_w, vid_h);\n      return 2;\n', 'tutup program lain\\n", vid_w, vid_h);\n      ui_error(dump != NULL, "RAM KURANG");\n      return 2;\n')
sub('if (!ring) { printf("playerr: RAM habis untuk buffer video\\n"); return 2; }', 'if (!ring) { printf("playerr: RAM habis untuk buffer video\\n"); ui_error(dump != NULL, "RAM KURANG"); return 2; }')
sub("  g_ff = ff; g_file = file; g_fps = fps; req_seek = 1; req_pos = ss;\n",
    '''  if (ss <= 0 && !dump) ss = pos_load(file, src_dur);   // VID_EXTRA_V1: lanjut nonton
  g_ff = ff; g_file = file; g_fps = fps; req_seek = 1; req_pos = ss;
''')

# layar hitam: ring kosong dan sudah habis
sub("    ring_stat(&cnt, &pe);\n    if (!paused", '''    ring_stat(&cnt, &pe);
    if (pe && cnt == 0 && buffering) {   // VID_EXTRA_V1: tidak ada frame untuk diputar
      if (!got) { ui_error(dump != NULL, "VIDEO GAGAL"); break; }
      buffering = 0; eof = 1; t_eof = t; continue;
    }
    if (!paused''')
sub("    got = 1; frames++; pos += step; next += wstep;\n",
    '''    got = 1; frames++; pos += step; next += wstep;
    if (!dump && frames % 100 == 0) pos_save(file, pos, src_dur);   // VID_EXTRA_V1
''')
sub("  vc_cancel();   // VID_CACHE_V2", '''  if (frames && !dump) { if (eof) pos_save(file, 0, 0); else pos_save(file, pos, src_dur); }   // VID_EXTRA_V1
  vc_cancel();   // VID_CACHE_V2''')

open(F, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
if os.path.isfile(C):
    c = open(C, encoding="utf-8", newline="").read()
    h = "## Unreleased" + ("\r\n\r\n" if "\r\n" in c else "\n\n")
    if c.count(h) == 1:
        c = c.replace(h, h + "- New (Luckfox video): resume where you left off, on-screen error messages, an unfinished cache is continued next time, and the oldest caches in the same folder are removed when the SD card is nearly full (VID_EXTRA_V1). Not yet tested on a device.\n", 1)
        open(C, "w", encoding="utf-8", newline="").write(c)
print("OK: VID_EXTRA_V1 terpasang.")
