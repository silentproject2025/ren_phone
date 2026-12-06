#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_boot_logo_perf.py  (marker BOOT_LOGO_PERF)

Build HIGH PERFORMANCE (RP_LIBS_PROFILE==2) ikut memakai boot logo "accretion". Bedanya dgn build biasa:
titik oranye yg meluncur ke pojok kanan atas huruf "n" BERUBAH JADI IKON API setelah mendarat
(lingkaran mengecil, ikon api membesar mantul, warna oranye-api -> amber). Ikon = RP_PERF_SYM dari Icon Pack aktif.

  - boot gaming lama (bootStageGame: garis kecepatan, braket HUD, glitch RGB, baris HIGH PERFORMANCE) tidak dipanggil lagi
    (fungsinya tetap ada di file); tagline tidak dipakai lagi di build perf (ikut flag BOOT_FS_TAG seperti build biasa)
  - cold boot 1,4 dtk + jeda 0,3 dtk; restart cepat 0,8 dtk
  - frame skip dan transisi ke lock screen di build perf = logo + ikon api

Butuh BOOT_LOGO terpasang (kalau belum, apply_boot_logo.py dijalankan dulu; file itu harus ada di folder yg sama).
Jalankan dari akar repo:  python3 apply_boot_logo_perf.py     (idempoten)
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
PH = os.path.join(ROOT, "firmware", "phone", "phone.ino")
CL = os.path.join(ROOT, "CHANGELOG.md")
MARK = "BOOT_LOGO_PERF"

if not os.path.isfile(PH):
    sys.exit("Jalankan dari akar repo (butuh firmware/phone/phone.ino).")

with open(PH, "r", encoding="utf-8", newline="") as f:
    src = f.read()

if MARK in src:
    print("Sudah terpasang (BOOT_LOGO_PERF). Tidak ada perubahan.")
    sys.exit(0)

if "BOOT_LOGO" not in src:
    bl = os.path.join(HERE, "apply_boot_logo.py")
    if not os.path.isfile(bl):
        sys.exit("BOOT_LOGO belum terpasang dan apply_boot_logo.py tidak ada di folder script ini.")
    print("BOOT_LOGO belum ada -> memasangnya dulu...")
    if subprocess.run([sys.executable, bl, ROOT]).returncode != 0:
        sys.exit("apply_boot_logo.py gagal; patch dihentikan.")
    with open(PH, "r", encoding="utf-8", newline="") as f:
        src = f.read()

nl = "\r\n" if "\r\n" in src else "\n"
s = src.replace("\r\n", "\n")


def once(text, old, new, what):
    n = text.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor '%s' ditemukan %d kali (harus 1). phone.ino sudah beda dari versi yg dipakai patch ini." % (what, n))
    return text.replace(old, new, 1)


# 1. tagline: tidak lagi dipaksa nyala di build perf
s = once(s,
    "#if RP_LIBS_PROFILE == 2\n#define BOOT_TAG_ON 1\n#else\n#define BOOT_TAG_ON BOOT_FS_TAG\n#endif\n",
    "#define BOOT_TAG_ON BOOT_FS_TAG   // BOOT_LOGO_PERF: build perf juga tanpa tagline\n",
    "makro BOOT_TAG_ON")

# 2. helper logo: parameter jadi LGFX_Sprite& (nyxIconDraw butuh LGFX_Sprite&)
for fn in ("bootDrawLogoMark", "bootDrawDot", "bootDrawLogoFinal"):
    s = once(s, "static void %s(lgfx::LGFXBase& g," % fn, "static void %s(LGFX_Sprite& g," % fn, "signature " + fn)

# 3. fungsi ikon api + frame akhir
FLAME = r'''#if RP_LIBS_PROFILE == 2
// BOOT_LOGO_PERF: titik oranye berubah jadi ikon api (Icon Pack aktif). m = campuran warna oranye-api -> amber.
static void bootDrawFlame(LGFX_Sprite& g,int x,int y,int r,float a,float m,float glow){
  if(a<=0.01f || r<1) return;
  if(glow>0.02f) nyxAaCircle(g,x,y,r+4,lerpColor565(0x0000,RP_PERF_COL,0.16f*glow*a));
  uint16_t c=lerpColor565(RP_PERF_COL,lerpColor565(RP_PERF_COL2,0xFFFF,0.20f),m);
  nyxIconDraw(g,RP_PERF_SYM,x,y,r,lerpColor565(0x0000,c,a));
}
#endif
'''
s = once(s, "// frame akhir boot (juga frame skip dan awal transisi ke lock screen)\n",
         FLAME + "// frame akhir boot (juga frame skip dan awal transisi ke lock screen)\n", "komentar frame akhir")
s = once(s, "  bootDrawDot(g,fx,fy,L->dr,a,0.0f);\n}",
    "#if RP_LIBS_PROFILE == 2\n  bootDrawFlame(g,fx,fy,L->dr+3,a,1.0f,0.0f);   // BOOT_LOGO_PERF\n#else\n  bootDrawDot(g,fx,fy,L->dr,a,0.0f);\n#endif\n}",
    "titik akhir")

# 4. animasi: terbang lebih cepat di build perf, lalu berubah jadi api
s = once(s, "      float tp=bootSeg(lp,0.40f,0.86f);\n",
    "#if RP_LIBS_PROFILE == 2\n      float tp=bootSeg(lp,0.40f,0.78f);   // BOOT_LOGO_PERF: sisa waktu utk berubah jadi api\n#else\n      float tp=bootSeg(lp,0.40f,0.86f);\n#endif\n",
    "waktu terbang titik")
s = once(s, "      bootDrawDot(canvas,dx,dy,dr,dotA,sinf(3.14159f*tp));\n    }",
    "#if RP_LIBS_PROFILE == 2\n"
    "      float mp=bootSeg(lp,0.80f,0.98f);   // BOOT_LOGO_PERF: titik -> ikon api\n"
    "      if(mp<=0.0f) bootDrawDot(canvas,dx,dy,dr,dotA,sinf(3.14159f*tp));\n"
    "      else{\n"
    "        float da=1.0f-bootSeg(mp,0.0f,0.55f);\n"
    "        if(da>0.02f) bootDrawDot(canvas,dx,dy,(int)((float)dr*(1.0f-0.5f*mp)+0.5f),da,0.0f);\n"
    "        bootDrawFlame(canvas,dx,dy,(int)((float)(L->dr+3)*bootOutBack(mp)+0.5f),1.0f,navEase(mp),sinf(3.14159f*mp));\n"
    "      }\n"
    "#else\n"
    "      bootDrawDot(canvas,dx,dy,dr,dotA,sinf(3.14159f*tp));\n"
    "#endif\n"
    "    }",
    "gambar titik")

# 5. runBootSequence: build perf memakai tahap logo
s = once(s, "bootStageGame(w,h,1400,100);", "bootStageLogo(w,h,800,100);", "restart cepat perf")
s = once(s, "bootStageGame(w,h,2800,450);", "bootStageLogo(w,h,1400,300);", "cold boot perf")

# 6. frame skip: selalu logo; tanpa lencana perf
s = once(s,
    "#if RP_LIBS_PROFILE == 2\n    bootDrawNyxText(cx,cy,0,1.0f);\n#else\n    bootDrawLogoFinal(canvas,cx,cy-2,w,1.0f);   // BOOT_LOGO\n#endif\n",
    "    bootDrawLogoFinal(canvas,cx,cy-2,w,1.0f);   // BOOT_LOGO / BOOT_LOGO_PERF\n", "frame skip")
s = once(s, "    (void)twTag; (void)tag;\n#endif\n#if RP_LIBS_PROFILE == 2\n    bootDrawPerfBadge(cx,cy,1.0f);   // LIBS_PERF_UI_V1\n#endif\n",
    "    (void)twTag; (void)tag;\n#endif\n", "lencana perf di frame skip")

# 7. transisi ke lock screen: selalu logo
s = once(s,
    "#if RP_LIBS_PROFILE == 2\n    transShot.setTextSize(sz);\n    transShot.setTextColor(lerpColor565(0x0000,0xFFFF,a));\n    transShot.setCursor(cx-(5*6*sz)/2,yc-4*sz); transShot.print(nm);\n#else\n    bootDrawLogoFinal(transShot,cx,yc,SCR_W,1.0f-0.85f*e);   // BOOT_LOGO\n    (void)sz; (void)a; (void)nm;\n#endif\n",
    "    bootDrawLogoFinal(transShot,cx,yc,SCR_W,1.0f-0.85f*e);   // BOOT_LOGO / BOOT_LOGO_PERF\n    (void)sz; (void)a; (void)nm;\n", "transisi lock screen")

with open(PH, "w", encoding="utf-8", newline="") as f:
    f.write(s.replace("\n", nl))

if os.path.isfile(CL):
    with open(CL, "r", encoding="utf-8", newline="") as f:
        cl = f.read()
    cnl = "\r\n" if "\r\n" in cl else "\n"
    entry = ("## Unreleased" + cnl +
             "- Changed: the high-performance build uses the *accretion* boot logo too (BOOT_LOGO_PERF). The orange dot lands at the top right of the *n* and then turns into the fire icon "
             "(the circle shrinks, the icon grows with a small bounce and its colour goes from flame orange to amber). The old gaming boot (speed lines, HUD brackets, RGB glitch, "
             "HIGH PERFORMANCE line) is no longer called, and the tagline is off on every build unless `-DBOOT_FS_TAG=1`. Skip frame and lock screen transition show the logo with the fire icon. "
             "Not yet built or tested on a device. Script: `apply_boot_logo_perf.py`" + cnl)
    if "## Unreleased" in cl and MARK not in cl:
        cl = cl.replace("## Unreleased" + cnl, entry, 1)
        with open(CL, "w", encoding="utf-8", newline="") as f:
            f.write(cl)

print("OK: BOOT_LOGO_PERF terpasang.")
