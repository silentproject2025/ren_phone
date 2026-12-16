#!/usr/bin/env python3
"""LOADER_TETAP_V1: jari-jari komet tetap (tidak berdenyut). Jalankan dari root repo."""
import pathlib, sys
p = pathlib.Path("firmware/phone/boot_loader_core.h")
s = p.read_bytes()
old = b"p.R    = 12.6f + 2.4f * br;"
if s.count(old) != 1:
    sys.exit("GAGAL: baris tidak ketemu (atau patch sudah terpasang). Tidak ada yang diubah.")
p.write_bytes(s.replace(old, b"p.R    = 14.0f;                  // LOADER_TETAP_V1"))
print("OK")
