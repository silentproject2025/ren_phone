#!/usr/bin/env python3
# apply_mc_prof.py (MC_PROF_V1): mencetak profil pengiriman per paket ke /tmp/splfsd.log (sama seperti yang sudah ada di doom).
# Isinya: susun, tunggu-HS (Luckfox menunggu S3 siap), ioctl (waktu transaksi SPI), kabel (batas teoritis), dan % HS sudah siap.
# Dari angka itu kelihatan penghambatnya: S3 lambat menyiapkan diri (tunggu-HS besar) atau transaksi SPI sendiri (ioctl jauh di atas kabel).
# Hanya menambah satu baris log tiap 2 detik; perilaku game tidak berubah.
# Jalankan dari root repo:  python3 apply_mc_prof.py   (mengubah firmware/spi_link/accretion_mc/luckfox/mc.c; lalu Update > Luckfox)
import sys, os
P = "firmware/spi_link/accretion_mc/luckfox/mc.c"
if not os.path.isfile(P):
    sys.exit("file tidak ada: %s (jalankan dari root repo)" % P)
s = open(P, encoding="utf-8").read()
if "MC_PROF_V1" in s:
    print("lewati (sudah dipatch)"); sys.exit(0)
OLD = "fflush(stdout); t_stat = t1; render_acc = 0;"
NEW = "{ char pl[300]; if (vtx_prof_line(pl, sizeof pl)) printf(\"%s\\n\", pl); }   // MC_PROF_V1\n      " + OLD
if s.count(OLD) != 1:
    sys.exit("gagal: titik tidak ditemukan tepat satu kali (%d); file tidak diubah" % s.count(OLD))
open(P, "w", encoding="utf-8").write(s.replace(OLD, NEW))
print("selesai: MC_PROF_V1 diterapkan ke", P)
