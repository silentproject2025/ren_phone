#!/usr/bin/env python3
# apply_mc_overlap.py (MC_OVERLAP_V1): di jalur Minecraft (mcFull) S3 tidak lagi menunggu DMA layar SEBELUM menyusun piksel paket berikutnya.
# Dasarnya log profil: tunggu-HS + ioctl = ~3,65 ms per paket 12 baris saat geser (seluruh layar berubah), artinya S3 butuh ~3,6 ms per paket.
# Itu sama dengan (susun piksel ~1,2 ms) + (DMA ke panel ~2,4 ms) yang berjalan BERURUTAN karena display.waitDMA() dipanggil sebelum mcBlit.
# mcBlit sudah double-buffer (dmab[c], c ^= 1) dan memanggil waitDMA() sendiri tepat sebelum pushImageDMA, jadi menyusun piksel sambil
# DMA sebelumnya berjalan aman. Hasil: per paket ~ max(susun, DMA) bukan jumlahnya -> frame penuh (geser) jauh lebih cepat.
# Mode lain (Doom, emulator, video) tidak berubah. Jalankan dari root repo:  python3 apply_mc_overlap.py   (mengubah firmware/phone/doom_renphone.ino; lalu build S3)
import sys, os
P = "firmware/phone/doom_renphone.ino"
if not os.path.isfile(P):
    sys.exit("file tidak ada: %s (jalankan dari root repo)" % P)
s = open(P, encoding="utf-8").read()
if "MC_OVERLAP_V1" in s:
    print("lewati (sudah dipatch)"); sys.exit(0)
OLD = "      display.waitDMA();\n      DLP_T(const uint32_t tw = micros(); dlp.dma += tw - tq;)\n      uint16_t* d = dmab[c];\n"
NEW = "      if(!mcFull()) display.waitDMA();   // MC_OVERLAP_V1: mcBlit menunggu sendiri tepat sebelum push; susun piksel berjalan tumpang tindih dengan DMA sebelumnya\n      DLP_T(const uint32_t tw = micros(); dlp.dma += tw - tq;)\n      uint16_t* d = dmab[c];\n"
if s.count(OLD) != 1:
    sys.exit("gagal: titik tidak ditemukan tepat satu kali (%d); file tidak diubah" % s.count(OLD))
open(P, "w", encoding="utf-8").write(s.replace(OLD, NEW))
print("selesai: MC_OVERLAP_V1 diterapkan ke", P)
