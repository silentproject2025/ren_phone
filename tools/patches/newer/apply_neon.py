#!/usr/bin/env python3
# LFX_NEON_V1: flag Cortex-A7 + NEON untuk program Luckfox. Jalankan dari root repo ren_phone.
import re, pathlib
NEON = "-mcpu=cortex-a7 -mfpu=neon-vfpv4"
def edit(path, fn):
    p = pathlib.Path(path); s = p.read_text()
    if "LFX_NEON_V1" in s: print("lewati (sudah):", path); return
    n = fn(s)
    assert n != s, "tidak ada yang cocok: " + path
    p.write_text(n); print("OK:", path)
def mk(s):
    s = re.sub(r"(?m)^(\t\$\(CC\)) ", r"\1 $(NEON) ", s)
    s = re.sub(r"(?m)^(CFLAGS\s*\??=.*?)-O2\b", r"\1-O3", s)
    s = s.replace("\t$(CC) $(NEON) -O2 ", "\t$(CC) $(NEON) -O3 ")
    # flag ARM hanya saat cross-compile, supaya tes di PC tetap jalan
    return "# LFX_NEON_V1\nNEON = $(if $(findstring arm,$(CC)),%s)\n" % NEON + s
for d in ["accretion_doom/luckfox", "accretion_mc/luckfox", "vid", "webview", "luckfox", "unzip", "mapsrender", "recmux"]:
    edit("firmware/spi_link/%s/Makefile" % d, mk)
XC = '-DTOFU -DTOFU_CJK -DFZ_ENABLE_JS=0'
def yml(s):
    s = s.replace('XCFLAGS="%s"' % XC, 'XCFLAGS="%s %s"' % (XC, NEON))
    s = s.replace('F="-O2 -static -Wno-format-truncation', 'F="-O3 %s -static -Wno-format-truncation' % NEON)
    s = s.replace('-DWITH_TURBOJPEG=0 -DWITH_SIMD=0', '-DWITH_TURBOJPEG=0 -DWITH_SIMD=1 -DCMAKE_C_FLAGS="%s"' % NEON)
    return "# LFX_NEON_V1\n" + s
for f in ["release-luckfox.yml", "build-mutool.yml"]:
    edit(".github/workflows/" + f, yml)
