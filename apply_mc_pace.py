#!/usr/bin/env python3
# apply_mc_pace.py (MC_PACE_DEFAULT_V1): menyalakan -pace (MC_PACE_V1) sebagai bawaan di mc Luckfox.
# Tujuan: render dimulai ketika pengirim hampir selesai, jadi input dibaca tepat sebelum render dan frame yang dikirim paling baru
# (tidak lagi menunggu 1-2 periode di antrean, dan render tidak merebut satu core CPU dari pengirim).
# Mematikan tanpa build ulang: buat file kosong `.savegame/nopace` di folder data (mis. touch /mnt/sdcard/accretion/.savegame/nopace),
# atau jalankan mc dengan -nopace. Hapus file itu untuk menyalakan lagi.
# Jalankan dari root repo:  python3 apply_mc_pace.py   (mengubah firmware/spi_link/accretion_mc/luckfox/mc.c; lalu Update > Luckfox)
import sys, os
P = "firmware/spi_link/accretion_mc/luckfox/mc.c"
if not os.path.isfile(P):
    sys.exit("file tidak ada: %s (jalankan dari root repo)" % P)
s = open(P, encoding="utf-8").read()
if "MC_PACE_DEFAULT_V1" in s:
    print("lewati (sudah dipatch)"); sys.exit(0)
REPL = [
 ("static int opt_pace = 0;", ""),
 ('if (!strcmp(argv[i], "-pace")) opt_pace = 1;',
  'if (!strcmp(argv[i], "-pace")) opt_pace = 1;\n  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-nopace")) opt_pace = 0;   // MC_PACE_DEFAULT_V1\n  if (access(".savegame/nopace", F_OK) == 0) opt_pace = 0;   // MC_PACE_DEFAULT_V1: pintu keluar tanpa build ulang\n  //'),
]
REPL[0] = ("static int opt_pace = 0;", "static int opt_pace = 1;   // MC_PACE_DEFAULT_V1: bawaan nyala; -nopace atau file .savegame/nopace mematikan\n//")
for old, new in REPL:
    if s.count(old) != 1:
        sys.exit("gagal: titik tidak ditemukan tepat satu kali (%d): %s\n(file tidak diubah)" % (s.count(old), old))
for old, new in REPL:
    s = s.replace(old, new)
open(P, "w", encoding="utf-8").write(s)
print("selesai: MC_PACE_DEFAULT_V1 diterapkan ke", P)
