#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_boot_logo_fade.py  (marker BOOT_LOGO_FADE)

Ganti animasi "jendela lock screen membuka dari pulau" (bootToLockReveal fase 2) dengan fade-through:
  titik/api naik ke atas (fase 1, tidak berubah) -> layar meredup cepat (titik ikut meredup) -> lock screen langsung
  penuh (dipush saat backlight 0) -> backlight naik halus ke kecerahan pengguna. Tidak ada jendela yg tumbuh, tanpa
  clip rect, tanpa gambar ulang per frame = jauh lebih ringan di layar SPI.
Kode jendela lama TIDAK dihapus; kembalikan dgn -DBOOT_ISLAND_FADE=0 (atau ubah #define di bawah ke 0).

Butuh BOOT_LOGO_ISLAND terpasang (kalau belum, apply_boot_logo_island.py dijalankan dulu; harus di folder yg sama).
Patch island2/island3 tidak wajib (kalau terpasang, kodenya jadi tidak dipakai selama BOOT_ISLAND_FADE=1).
Jalankan dari akar repo:  python3 apply_boot_logo_fade.py     (idempoten)
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
PH = os.path.join(ROOT, "firmware", "phone", "phone.ino")
CL = os.path.join(ROOT, "CHANGELOG.md")
MARK = "BOOT_LOGO_FADE"

if not os.path.isfile(PH):
    sys.exit("Jalankan dari akar repo (butuh firmware/phone/phone.ino).")

with open(PH, "r", encoding="utf-8", newline="") as f:
    src = f.read()

if MARK in src:
    print("Sudah terpasang (BOOT_LOGO_FADE). Tidak ada perubahan.")
    sys.exit(0)

if "BOOT_LOGO_ISLAND" not in src:
    pp = os.path.join(HERE, "apply_boot_logo_island.py")
    if not os.path.isfile(pp):
        sys.exit("BOOT_LOGO_ISLAND belum terpasang dan apply_boot_logo_island.py tidak ada di folder script ini.")
    print("BOOT_LOGO_ISLAND belum ada -> memasangnya dulu...")
    if subprocess.run([sys.executable, pp, ROOT]).returncode != 0:
        sys.exit("apply_boot_logo_island.py gagal; patch dihentikan.")
    with open(PH, "r", encoding="utf-8", newline="") as f:
        src = f.read()

nl = "\r\n" if "\r\n" in src else "\n"
s = src.replace("\r\n", "\n")


def once(text, old, new, what):
    n = text.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor '%s' ditemukan %d kali (harus 1). phone.ino sudah beda dari versi yg dipakai patch ini." % (what, n))
    return text.replace(old, new, 1)


ANCH = "  const int ox=cx-14, oy=yEnd-7, ow=28, oh=14;   // BOOT_LOGO_ISLAND: jendela mulai dari pil kecil di posisi titik\n"

BLOCK = r'''  // BOOT_LOGO_FADE: fade-through menggantikan jendela yg membuka. Titik/api sudah di posisi akhir (= posisi ikon gembok).
#ifndef BOOT_ISLAND_FADE
#define BOOT_ISLAND_FADE 1
#endif
#if BOOT_ISLAND_FADE
  {
    const unsigned long D1=bootSkipReq?60UL:110UL, D2=bootSkipReq?160UL:300UL;   // redup, lalu naik
    unsigned long f0=millis();
    for(;;){                                   // 1) redupkan layar (titik terakhir ikut meredup)
      float k=(float)(millis()-f0)/(float)D1; if(k>1.0f) k=1.0f;
      display.setBrightness((uint8_t)(255.0f*(1.0f-k)+0.5f));
      if(k>=1.0f) break;
      yield();
    }
    display.setBrightness(0);
    push();                                    // 2) lock screen penuh, dipush saat backlight 0 (tidak terlihat)
    f0=millis();
    for(;;){                                   // 3) backlight naik halus (ease-out kuadrat) ke kecerahan pengguna
      float k=(float)(millis()-f0)/(float)D2; if(k>1.0f) k=1.0f;
      float inv=1.0f-k; float ez=1.0f-inv*inv;
      int b=(int)((float)brightness*ez+0.5f); if(b<0) b=0; if(b>255) b=255;
      display.setBrightness((uint8_t)b);
      if(k>=1.0f) break;
      yield();
    }
    display.setBrightness((uint8_t)brightness);
    return;
  }
#endif
'''

s = once(s, ANCH, BLOCK + ANCH, "awal fase 2 (jendela membuka)")

with open(PH, "w", encoding="utf-8", newline="") as f:
    f.write(s.replace("\n", nl))

if os.path.isfile(CL):
    with open(CL, "r", encoding="utf-8", newline="") as f:
        cl = f.read()
    cnl = "\r\n" if "\r\n" in cl else "\n"
    entry = ("## Unreleased" + cnl +
             "- Changed: boot to lock screen no longer opens a growing window (BOOT_LOGO_FADE). After the dot floats up to the top, the screen dims quickly, the lock screen is pushed in full while the backlight is off, "
             "and the backlight eases back up to the user's brightness. The dot ends where the lock icon is, so it reads as the dot turning into the lock. Lighter on the SPI display (no per-frame window redraw). "
             "The old window code is kept; build with `-DBOOT_ISLAND_FADE=0` to bring it back. Not yet built or tested on a device. Script: `apply_boot_logo_fade.py`" + cnl)
    if "## Unreleased" in cl and MARK not in cl:
        cl = cl.replace("## Unreleased" + cnl, entry, 1)
        with open(CL, "w", encoding="utf-8", newline="") as f:
            f.write(cl)

print("OK: BOOT_LOGO_FADE terpasang.")
