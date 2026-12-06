#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_boot_logo_noline.py  (marker BOOT_LOGO_NOLINE)

Hapus garis putih tipis di awal animasi boot logo "accretion" (bootStageLogo). Sebelumnya: titik oranye -> garis memanjang
-> jendela membuka dari garis & wordmark fade-in. Sekarang: titik oranye muncul di tengah, wordmark fade-in sambil naik
halus (6 px) di tempatnya, titik meluncur ke posisi akhir seperti biasa. Lebih ringan juga (tanpa clip rect & garis).

Tidak tergantung patch BOOT_LOGO_ISLAND*. Jalankan dari akar repo:  python3 apply_boot_logo_noline.py     (idempoten)
"""
import os
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
PH = os.path.join(ROOT, "firmware", "phone", "phone.ino")
CL = os.path.join(ROOT, "CHANGELOG.md")
MARK = "BOOT_LOGO_NOLINE"

if not os.path.isfile(PH):
    sys.exit("Jalankan dari akar repo (butuh firmware/phone/phone.ino).")

with open(PH, "r", encoding="utf-8", newline="") as f:
    src = f.read()

if MARK in src:
    print("Sudah terpasang (BOOT_LOGO_NOLINE). Tidak ada perubahan.")
    sys.exit(0)

nl = "\r\n" if "\r\n" in src else "\n"
s = src.replace("\r\n", "\n")


def once(text, old, new, what):
    n = text.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor '%s' ditemukan %d kali (harus 1). phone.ino sudah beda dari versi yg dipakai patch ini." % (what, n))
    return text.replace(old, new, 1)


OLD = '''    // 2) garis putih tipis memanjang dari titik, memudar saat jendela membuka
    if(lp<0.78f){
      float lineP=bootExpoOut(bootSeg(lp,0.12f,0.40f));
      float lineA=(1.0f-bootSeg(lp,0.50f,0.72f))*dotA;
      int half=2+(int)((float)(L->tw/2)*lineP);
      uint16_t c=lerpColor565(0x0000,0xFFFF,0.85f*lineA);
      uint16_t c2=lerpColor565(0x0000,0xFFFF,0.20f*lineA);
      canvas.drawFastHLine(cx-half,my,2*half+1,c);
      canvas.drawFastHLine(cx-half/2,my-1,half+1,c2);
      canvas.drawFastHLine(cx-half/2,my+1,half+1,c2);
    }

    // 3) jendela membuka dari garis, wordmark fade-in di dalamnya
    float openP=bootExpoOut(bootSeg(lp,0.34f,0.80f));
    if(openP>0.01f){
      int hw=1+(int)((float)hh*openP);
      canvas.setClipRect(0,my-hw,w,hw*2);
      bootDrawLogoMark(canvas,cx,my,w,bootSeg(lp,0.34f,0.62f));
      canvas.clearClipRect();
    }
'''

NEW = '''    // BOOT_LOGO_NOLINE: garis dihapus. Wordmark fade-in sambil naik halus (6 px) di tempatnya.
    (void)hh;
    {
      float wp=bootExpoOut(bootSeg(lp,0.30f,0.72f));
      if(wp>0.01f) bootDrawLogoMark(canvas,cx,my+(int)((1.0f-wp)*6.0f+0.5f),w,wp);
    }
'''

s = once(s, OLD, NEW, "garis + jendela membuka di bootStageLogo")

with open(PH, "w", encoding="utf-8", newline="") as f:
    f.write(s.replace("\n", nl))

if os.path.isfile(CL):
    with open(CL, "r", encoding="utf-8", newline="") as f:
        cl = f.read()
    cnl = "\r\n" if "\r\n" in cl else "\n"
    entry = ("## Unreleased" + cnl +
             "- Changed: removed the thin white line at the start of the boot animation (BOOT_LOGO_NOLINE). The orange dot still appears in the centre and slides to its place, "
             "and the *accretion* wordmark now fades in while rising 6 px instead of opening out of the line. "
             "Not yet built or tested on a device. Script: `apply_boot_logo_noline.py`" + cnl)
    if "## Unreleased" in cl and MARK not in cl:
        cl = cl.replace("## Unreleased" + cnl, entry, 1)
        with open(CL, "w", encoding="utf-8", newline="") as f:
            f.write(cl)

print("OK: BOOT_LOGO_NOLINE terpasang.")
