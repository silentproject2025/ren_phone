#!/usr/bin/env python3
# VID_LOWMEM_V1: pemutar video Luckfox hemat RAM (cegah ffmpeg dibunuh OOM killer).
# Jalankan dari root repo ren_phone:  python3 apply_vid_lowmem.py
# Semua edit diperiksa dulu; kalau ada yang tidak cocok, tidak ada file yang diubah.
import sys, os
F = "firmware/spi_link/vid/vid.c"
if not os.path.isfile(F):
    sys.exit("Jalankan dari root repo ren_phone.")
s = open(F, encoding="utf-8", newline="").read()
if "VID_LOWMEM_V1" in s:
    sys.exit("Patch sudah terpasang.")
nl = "\r\n" if "\r\n" in s else "\n"

def rep(old, new):
    global s
    old, new = old.replace("\n", nl), new.replace("\n", nl)
    if s.count(old) != 1:
        sys.exit("Tidak cocok (ditemukan %d kali):\n%s" % (s.count(old), old[:200]))
    s = s.replace(old, new)

# 1) probe ffmpeg: jangan baca banyak data hanya untuk menganalisis file
rep('''snprintf(cmd, sizeof cmd, "%s -hide_banner -nostdin -i '%s' 2>&1", ff, file);''',
    '''snprintf(cmd, sizeof cmd, "%s -hide_banner -nostdin -probesize 262144 -analyzeduration 0 -i '%s' 2>&1", ff, file);   // VID_LOWMEM_V1''')

# 2) simpan ukuran video + cek RAM bebas setelah probe
rep('''static int heavy;          // video''',
    '''static int vid_w, vid_h;   // VID_LOWMEM_V1: ukuran video dari probe
static long mem_avail_kb(void) {
  FILE* f = fopen("/proc/meminfo", "r"); if (!f) return -1;
  char l[128]; long kb = -1;
  while (fgets(l, sizeof l, f)) if (sscanf(l, "MemAvailable: %ld kB", &kb) == 1) break;
  fclose(f); return kb;
}
static int heavy;          // video''')
rep('''  heavy = w * h >= 1280 * 720 || f > 35;''',
    '''  heavy = w * h >= 1280 * 720 || f > 35;
  vid_w = w; vid_h = h;''')

# 3) ffmpeg: 1 thread (tiap thread decoder menambah buffer frame sendiri)
rep('''"%s -v error -nostdin -skip_loop_filter all''',
    '''"%s -v error -nostdin -threads 1 -probesize 262144 -analyzeduration 0 -skip_loop_filter all''')

# 4) tolak video kalau perkiraan RAM yang dibutuhkan > RAM tersedia (daripada ffmpeg dibunuh kernel)
rep('''  probe(ff, file);
  FILE* dec = open_decoder(ff, file, ss, fps);''',
    '''  probe(ff, file);
  {   // VID_LOWMEM_V1: perkiraan kasar: ~6 frame YUV420 (referensi + keluaran) + 6 MB program/buffer
    const long need_kb = (long)vid_w * vid_h * 3 / 2 * 6 / 1024 + 6144, have_kb = mem_avail_kb();
    printf("RAM bebas %ld kB, perkiraan butuh %ld kB\\n", have_kb, need_kb);
    if (have_kb > 0 && need_kb > have_kb) {
      printf("playerr: RAM tidak cukup untuk video %dx%d; kecilkan video (<=480p) atau tutup program lain\\n", vid_w, vid_h);
      return 2;
    }
  }
  FILE* dec = open_decoder(ff, file, ss, fps);''')

open(F, "w", encoding="utf-8", newline="").write(s)
print("OK: %s diubah (VID_LOWMEM_V1)." % F)
