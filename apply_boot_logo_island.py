#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_boot_logo_island.py  (marker BOOT_LOGO_ISLAND)

Transisi boot -> lock screen versi "pulau": wordmark "accretion" DIAM di tempat dan memudar, sedangkan titik oranye
(ikon api di build high-performance) melayang ke atas, mengecil, dan jadi "pulau" kecil di tengah atas. Lock screen lalu
membuka dari pulau itu (jendela yg tumbuh, seperti sebelumnya, tapi mulai dari pil 28x14 di posisi titik).
Menggantikan efek lama: logo ikut naik ke status bar sambil memudar.

Butuh BOOT_LOGO_PERF terpasang (kalau belum, apply_boot_logo_perf.py dijalankan dulu; file itu harus ada di folder yg sama).
Jalankan dari akar repo:  python3 apply_boot_logo_island.py     (idempoten)
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
PH = os.path.join(ROOT, "firmware", "phone", "phone.ino")
CL = os.path.join(ROOT, "CHANGELOG.md")
MARK = "BOOT_LOGO_ISLAND"

if not os.path.isfile(PH):
    sys.exit("Jalankan dari akar repo (butuh firmware/phone/phone.ino).")

with open(PH, "r", encoding="utf-8", newline="") as f:
    src = f.read()

if MARK in src:
    print("Sudah terpasang (BOOT_LOGO_ISLAND). Tidak ada perubahan.")
    sys.exit(0)

if "BOOT_LOGO_PERF" not in src:
    pp = os.path.join(HERE, "apply_boot_logo_perf.py")
    if not os.path.isfile(pp):
        sys.exit("BOOT_LOGO_PERF belum terpasang dan apply_boot_logo_perf.py tidak ada di folder script ini.")
    print("BOOT_LOGO_PERF belum ada -> memasangnya dulu...")
    if subprocess.run([sys.executable, pp, ROOT]).returncode != 0:
        sys.exit("apply_boot_logo_perf.py gagal; patch dihentikan.")
    with open(PH, "r", encoding="utf-8", newline="") as f:
        src = f.read()

nl = "\r\n" if "\r\n" in src else "\n"
s = src.replace("\r\n", "\n")


def once(text, old, new, what):
    n = text.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor '%s' ditemukan %d kali (harus 1). phone.ino sudah beda dari versi yg dipakai patch ini." % (what, n))
    return text.replace(old, new, 1)


BLOCK = r'''    {   // BOOT_LOGO_ISLAND: wordmark diam & memudar; titik (api di build perf) melayang ke atas jadi "pulau" tempat lock screen membuka
      const BootLogo* LG=bootLogoPick(SCR_W);
      const int my0=cy-2; int fx,fy; bootLogoDotPos(LG,cx,my0,fx,fy);
      float wa=1.0f-e*1.35f; if(wa<0.0f) wa=0.0f;
      bootDrawLogoMark(transShot,cx,my0,SCR_W,wa);
      int px=fx+(int)((float)(cx-fx)*e), py=fy+(int)((float)(yEnd-fy)*e);
      float gl=sinf(3.14159f*u);
#if RP_LIBS_PROFILE == 2
      int pr=(LG->dr+3)-(int)((float)(LG->dr+3-6)*e+0.5f);   // ikon api mengecil ke 6
      bootDrawFlame(transShot,px,py,pr,1.0f,1.0f,gl);
#else
      int pr=LG->dr-(int)((float)(LG->dr-4)*e+0.5f);          // titik mengecil ke 4
      bootDrawDot(transShot,px,py,pr,1.0f,gl);
#endif
    }
    (void)sz; (void)a; (void)nm; (void)yc;
'''

s = once(s,
    "    bootDrawLogoFinal(transShot,cx,yc,SCR_W,1.0f-0.85f*e);   // BOOT_LOGO / BOOT_LOGO_PERF\n    (void)sz; (void)a; (void)nm;\n",
    BLOCK, "gambar logo di transisi")
s = once(s, "  const int ox=cx-27, oy=yEnd-9, ow=54, oh=18;",
    "  const int ox=cx-14, oy=yEnd-7, ow=28, oh=14;   // BOOT_LOGO_ISLAND: jendela mulai dari pil kecil di posisi titik",
    "rect awal jendela")

with open(PH, "w", encoding="utf-8", newline="") as f:
    f.write(s.replace("\n", nl))

if os.path.isfile(CL):
    with open(CL, "r", encoding="utf-8", newline="") as f:
        cl = f.read()
    cnl = "\r\n" if "\r\n" in cl else "\n"
    entry = ("## Unreleased" + cnl +
             "- Changed: boot to lock screen transition (BOOT_LOGO_ISLAND). The *accretion* wordmark stays in place and fades out while the orange dot (the fire icon on high-performance builds) floats up, "
             "shrinks and becomes a small island at the top centre; the lock screen then opens from that island (a 28x14 pill) instead of from a small text spot. Before, the whole logo rode up to the status bar. "
             "Not yet built or tested on a device. Script: `apply_boot_logo_island.py`" + cnl)
    if "## Unreleased" in cl and MARK not in cl:
        cl = cl.replace("## Unreleased" + cnl, entry, 1)
        with open(CL, "w", encoding="utf-8", newline="") as f:
            f.write(cl)

print("OK: BOOT_LOGO_ISLAND terpasang.")
