#!/usr/bin/env python3
# BRW_NOHWS_V1: Browser tidak lagi memakai scroll hardware. Jalankan dari akar repo.
import pathlib, sys
p = pathlib.Path("firmware/phone/hwscroll_renphone.ino")
s = p.read_bytes().decode()
old = "case SCR_WIKI: case SCR_BROWSER:"
if s.count(old) != 1: sys.exit("Gagal: baris tidak ketemu (mungkin sudah dipatch). Tidak ada yang diubah.")
p.write_bytes(s.replace(old, "case SCR_WIKI:   /* BRW_NOHWS_V1 */").encode())
print("BRW_NOHWS_V1 terpasang")
