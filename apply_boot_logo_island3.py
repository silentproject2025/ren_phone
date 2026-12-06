#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_boot_logo_island3.py  (marker BOOT_LOGO_ISLAND3)

Lanjutan apply_boot_logo_island2.py, hasil lihat video di perangkat:
  1. Layar hampir kosong ~0,2 dtk antara wordmark hilang dan jendela membuka -> wordmark kini memudar lebih lambat
     (hilang pas titik tiba di atas, bukan jauh sebelumnya), jadi tidak ada jeda gelap.
  2. Jendela lock screen membesar terlalu cepat di awal ("pop") -> kurva ease-out cubic diganti ease-out kuadrat:
     gerak awal lebih pelan, mendarat tetap halus. Sudut bulat, titik diserap, dan brightness ikut kurva yg sama.

Butuh BOOT_LOGO_ISLAND2 terpasang (kalau belum, apply_boot_logo_island2.py dijalankan dulu; harus ada di folder yg sama).
Jalankan dari akar repo:  python3 apply_boot_logo_island3.py     (idempoten)
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
PH = os.path.join(ROOT, "firmware", "phone", "phone.ino")
CL = os.path.join(ROOT, "CHANGELOG.md")
MARK = "BOOT_LOGO_ISLAND3"

if not os.path.isfile(PH):
    sys.exit("Jalankan dari akar repo (butuh firmware/phone/phone.ino).")

with open(PH, "r", encoding="utf-8", newline="") as f:
    src = f.read()

if MARK in src:
    print("Sudah terpasang (BOOT_LOGO_ISLAND3). Tidak ada perubahan.")
    sys.exit(0)

if "BOOT_LOGO_ISLAND2" not in src:
    pp = os.path.join(HERE, "apply_boot_logo_island2.py")
    if not os.path.isfile(pp):
        sys.exit("BOOT_LOGO_ISLAND2 belum terpasang dan apply_boot_logo_island2.py tidak ada di folder script ini.")
    print("BOOT_LOGO_ISLAND2 belum ada -> memasangnya dulu...")
    if subprocess.run([sys.executable, pp, ROOT]).returncode != 0:
        sys.exit("apply_boot_logo_island2.py gagal; patch dihentikan.")
    with open(PH, "r", encoding="utf-8", newline="") as f:
        src = f.read()

nl = "\r\n" if "\r\n" in src else "\n"
s = src.replace("\r\n", "\n")


def once(text, old, new, what):
    n = text.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor '%s' ditemukan %d kali (harus 1). phone.ino sudah beda dari versi yg dipakai patch ini." % (what, n))
    return text.replace(old, new, 1)


# 1) wordmark memudar lebih lambat (hilang pas titik tiba, bukan di ~74% perjalanan)
s = once(s,
    "      float wa=1.0f-e*1.35f; if(wa<0.0f) wa=0.0f;\n",
    "      float wa=1.0f-e*1.08f; if(wa<0.0f) wa=0.0f;   // BOOT_LOGO_ISLAND3: dulu 1.35 -> ada jeda gelap sebelum jendela membuka\n",
    "fade wordmark")

# 2) kurva jendela: ease-out cubic -> ease-out kuadrat
s = once(s,
    "    float u=(float)(millis()-t0)/P2; if(u>1.0f) u=1.0f;\n    float inv=1.0f-u; float ez=1.0f-inv*inv*inv;\n",
    "    float u=(float)(millis()-t0)/P2; if(u>1.0f) u=1.0f;\n    float inv=1.0f-u; float ez=1.0f-inv*inv;   // BOOT_LOGO_ISLAND3: ease-out kuadrat (dulu kubik: 'pop' di awal)\n",
    "kurva jendela")

with open(PH, "w", encoding="utf-8", newline="") as f:
    f.write(s.replace("\n", nl))

if os.path.isfile(CL):
    with open(CL, "r", encoding="utf-8", newline="") as f:
        cl = f.read()
    cnl = "\r\n" if "\r\n" in cl else "\n"
    entry = ("## Unreleased" + cnl +
             "- Changed: boot to lock screen island transition, second polish (BOOT_LOGO_ISLAND3), from a video of the device. The *accretion* wordmark now fades out more slowly, so there is no dark gap before the window opens, "
             "and the opening window uses an ease-out quadratic curve instead of cubic, so it no longer pops open in the first few frames. "
             "Not yet built or tested on a device. Script: `apply_boot_logo_island3.py`" + cnl)
    if "## Unreleased" in cl and MARK not in cl:
        cl = cl.replace("## Unreleased" + cnl, entry, 1)
        with open(CL, "w", encoding="utf-8", newline="") as f:
            f.write(cl)

print("OK: BOOT_LOGO_ISLAND3 terpasang.")
