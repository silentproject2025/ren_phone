#!/usr/bin/env python3
# VID_NOFPSPICK_V1: hapus pilihan fps manual (selalu Auto). Jalankan dari akar repo ren_phone.
import sys

P = "firmware/spi_link/vid/vid.c"
s = open(P, encoding="utf-8").read()
if "VID_NOFPSPICK_V1" in s:
    sys.exit("sudah terpasang")

def sub(old, new):
    global s
    if s.count(old) != 1:
        sys.exit("gagal, bagian ini tidak cocok (tidak ada yang diubah): " + old[:60])
    s = s.replace(old, new)

# pilihan lama yang tersimpan diabaikan
sub("int fps_user = fpsp_load(file);", "(void)fpsp_load;\n  int fps_user = 0;   // VID_NOFPSPICK_V1: selalu Auto")
# status 8 byte saja -> HP menyembunyikan tombol fps
sub("sl_seal(tx, 'S', 0, ++vtx_seq, 0, 14);", "sl_seal(tx, 'S', 0, ++vtx_seq, 0, 8);   // VID_NOFPSPICK_V1")

open(P, "w", encoding="utf-8").write(s)
print("OK:", P)
