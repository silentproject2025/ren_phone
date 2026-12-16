#!/usr/bin/env python3
# apply_gba_smallbuf.py -- GBA_SMALLBUF_V1
# Luckfox cuma punya ~33 MB RAM (available ~15 MB, tanpa swap). gpSP bawaan malloc 32 blok x 1 MB
# untuk buffer ROM dan cache JIT ROM 10 MB, jadi ROM 32 MB bikin proses kena OOM dan HP stuck "Memuat...".
# Patch ini: buffer ROM dibatasi 6 MB (sisanya dibaca dari file per blok 32 KB, mode swap bawaan gpSP)
# dan cache JIT dikecilkan (SMALL_TRANSLATION_CACHE). Jalankan dari akar repo:  python3 apply_gba_smallbuf.py
import sys, pathlib
p = pathlib.Path("firmware/spi_link/emu/Makefile")
if not p.exists():
    sys.exit("tidak ketemu %s -- jalankan dari akar repo ren_phone" % p)
s = p.read_text()
if "GBA_SMALLBUF_V1" in s:
    print("sudah terpasang"); sys.exit(0)
old_var = "GPSP_REV = 6d362f608b1ea758062c8a0720f921946229ecf6\n"
new_var = old_var + "GPSP_MEM = -DROM_BUFFER_SIZE=6 -DSMALL_TRANSLATION_CACHE   # GBA_SMALLBUF_V1: RAM Luckfox sempit (lihat apply_gba_smallbuf.py)\n"
old_mk = 'CC="$(CC) $(ARCH)" CXX="$(CXX) $(ARCH)" AR=$(AR)\n\tcp gpsp/gpsp_libretro.so $@'
new_mk = 'CC="$(CC) $(ARCH) $(GPSP_MEM)" CXX="$(CXX) $(ARCH) $(GPSP_MEM)" AR=$(AR)\n\tcp gpsp/gpsp_libretro.so $@'
if old_var not in s or old_mk not in s:
    sys.exit("isi Makefile beda dari yang diharapkan, patch dibatalkan")
s = s.replace(old_var, new_var).replace(old_mk, new_mk)
p.write_text(s)
print("ok: Makefile emu diperbarui. Commit + push, tunggu workflow release-luckfox, lalu Update Luckfox di HP.")
