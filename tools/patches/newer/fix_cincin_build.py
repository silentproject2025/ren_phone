#!/usr/bin/env python3
"""Perbaikan UPD_RING_V1: hapus 2 deklarasi yang mematikan prototipe otomatis Arduino. Jalankan dari root repo."""
import pathlib, sys
p = pathlib.Path("firmware/phone/phone.ino")
s = p.read_bytes()
for line in (b"uint16_t bootRGB(uint8_t r,uint8_t g,uint8_t b);", b"uint16_t lerpColor565(uint16_t c1, uint16_t c2, float t);"):
    if s.count(line) != 1:
        sys.exit("GAGAL: baris tidak ketemu (patch cincin belum terpasang / sudah diperbaiki). Tidak ada yang diubah.")
    i = s.index(line); j = s.index(b"\n", i) + 1
    s = s[:i] + s[j:]
p.write_bytes(s)
print("OK")
