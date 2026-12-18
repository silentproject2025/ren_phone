#!/usr/bin/env python3
# apply_mc_lookres.py (MC_LOOK_LOWRES_V1): saat kamera sedang digeser (dan 0,25 dtk sesudahnya) render turun ke -scale 2, lalu tajam lagi.
# Dasarnya log profil: render -scale 1 butuh ~27 ms dari jatah 33 ms (30 fps); saat geser naik ke ~32 ms, frame mulai lewat jatah
# (render 21 fps, S3 tampil 16 fps) -> "delay mulus". Dengan render ringan saat geser, frame tetap di bawah jatah.
# Tidak mengubah apa pun kalau Detail sudah ringan (-scale 2). Matikan dengan file .savegame/nolookres atau opsi -nolookres.
# Jalankan dari root repo:  python3 apply_mc_lookres.py   (mengubah firmware/spi_link/accretion_mc/luckfox/mc.c; lalu Update > Luckfox)
import sys, os
P = "firmware/spi_link/accretion_mc/luckfox/mc.c"
if not os.path.isfile(P):
    sys.exit("file tidak ada: %s (jalankan dari root repo)" % P)
s = open(P, encoding="utf-8").read()
if "MC_LOOK_LOWRES_V1" in s:
    print("lewati (sudah dipatch)"); sys.exit(0)
OLD = "    if (do_render) {\n    t_rend = t0;\n"
NEW = """    // MC_LOOK_LOWRES_V1: selama kamera digeser render ringan (scale 2), diam 0,25 dtk -> tajam lagi
    { static double t_look = -1.0;
      if (dx || dyy || (b & (BTN_LEFT | BTN_RIGHT))) t_look = t0;
      if (rs == 1 && opt_lookres && t_look >= 0 && t0 - t_look < 0.25) rs = 2; }
"""
if s.count(OLD) != 1:
    sys.exit("gagal: titik tidak ditemukan tepat satu kali (%d); file tidak diubah" % s.count(OLD))
s = s.replace(OLD, NEW + OLD)
OPT = "static int opt_adapt = 0;"
if s.count(OPT) != 1:
    sys.exit("gagal: titik opsi tidak ditemukan tepat satu kali (%d); file tidak diubah" % s.count(OPT))
s = s.replace(OPT, "static int opt_lookres = 1;                          // MC_LOOK_LOWRES_V1: -nolookres / .savegame/nolookres mematikan\n" + OPT)
OFF = "  if (opt_fps < 5) opt_fps = 5;"
if s.count(OFF) != 1:
    sys.exit("gagal: titik argumen tidak ditemukan tepat satu kali (%d); file tidak diubah" % s.count(OFF))
s = s.replace(OFF, "  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], \"-nolookres\")) opt_lookres = 0;   // MC_LOOK_LOWRES_V1\n  if (access(\".savegame/nolookres\", F_OK) == 0) opt_lookres = 0;   // MC_LOOK_LOWRES_V1\n" + OFF)
open(P, "w", encoding="utf-8").write(s)
print("selesai: MC_LOOK_LOWRES_V1 diterapkan ke", P)
