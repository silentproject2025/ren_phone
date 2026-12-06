#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_boot_logo_island2.py  (marker BOOT_LOGO_ISLAND2)

Lanjutan apply_boot_logo_island.py. Tiga perbaikan pada transisi boot -> lock screen:
  1. Jendela lock screen sekarang berbentuk PIL BULAT di awal (bukan kotak 28x14): radius 7 -> 16 di sepertiga awal,
     lalu mengecil ke 0 menjelang penuh supaya mendarat di layar persegi. Sudut ditimpa hitam per baris, bingkai cahaya
     jadi drawRoundRect.
  2. Titik (ikon api di build perf) tidak lenyap mendadak: digambar ulang di atas frame awal jendela dan mengecil
     (diserap) sampai ~45% pertama gerak jendela. Pakai sprite kecil 26x26 yg disalin dari canvas supaya antialias
     menyatu dgn lock screen; kalau sprite gagal dibuat, efek ini dilewati (tidak fatal).
  3. Fase 1 (titik naik) dilonggarkan: 300 -> 380 ms (170 -> 220 ms kalau boot dilewati).

Butuh BOOT_LOGO_ISLAND terpasang (kalau belum, apply_boot_logo_island.py dijalankan dulu; harus ada di folder yg sama).
Jalankan dari akar repo:  python3 apply_boot_logo_island2.py     (idempoten)
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
PH = os.path.join(ROOT, "firmware", "phone", "phone.ino")
CL = os.path.join(ROOT, "CHANGELOG.md")
MARK = "BOOT_LOGO_ISLAND2"

if not os.path.isfile(PH):
    sys.exit("Jalankan dari akar repo (butuh firmware/phone/phone.ino).")

with open(PH, "r", encoding="utf-8", newline="") as f:
    src = f.read()

if MARK in src:
    print("Sudah terpasang (BOOT_LOGO_ISLAND2). Tidak ada perubahan.")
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


# 3) waktu fase 1
s = once(s,
    "const unsigned long P1=bootSkipReq?170UL:300UL, P2=bootSkipReq?280UL:420UL;",
    "const unsigned long P1=bootSkipReq?220UL:380UL, P2=bootSkipReq?280UL:420UL;   // BOOT_LOGO_ISLAND2: P1 dilonggarkan",
    "durasi fase 1")

# sprite kecil utk titik yg diserap
ANCH = "  const int ox=cx-14, oy=yEnd-7, ow=28, oh=14;   // BOOT_LOGO_ISLAND: jendela mulai dari pil kecil di posisi titik\n  int lx0=-1,ly0=-1,lx1=-1,ly1=-1;\n"
s = once(s,
    ANCH,
    ANCH + r'''
  // BOOT_LOGO_ISLAND2: sprite kecil utk titik/api yg diserap jendela (disalin dari canvas supaya antialias menyatu)
  const int DS=26;
#if RP_LIBS_PROFILE == 2
  const int PR0=6;
#else
  const int PR0=4;
#endif
  LGFX_Sprite dotSpr(&display);
  dotSpr.setColorDepth(canvas.getColorDepth());
  const bool dotOk=(dotSpr.createSprite(DS,DS)!=nullptr);
''', "deklarasi sprite titik")

OLD_GLOW = '''      {   // BOOT_V2: bingkai cahaya tipis di tepi jendela; frame berikutnya menimpanya (jendela terus tumbuh)
        float ga=1.0f-ez; ga=ga*ga*0.9f;
        if(ga>0.03f && x1-x0>4 && y1-y0>4){
          display.drawRect(x0,y0,x1-x0,y1-y0,lerpColor565(0x0000,GACC,ga));
          display.drawRect(x0+1,y0+1,x1-x0-2,y1-y0-2,lerpColor565(0x0000,GACC,ga*0.4f));
        }
      }
'''

NEW_GLOW = r'''      {   // BOOT_LOGO_ISLAND2: titik/api diserap jendela + sudut bulat (pil -> persegi) + bingkai cahaya bulat
        const int ww=x1-x0, wh=y1-y0;
        // (a) titik/api: gambar ulang di pusat pulau di atas frame awal, mengecil sampai ~45% gerak jendela.
        //     Dilakukan SEBELUM sudut dihitamkan supaya sprite tidak menimpa potongan sudut.
        if(dotOk){
          const float ds=ez/0.45f;
          int pr=(int)((float)PR0*(1.0f-ds)+0.5f);
          if(ds<1.0f && pr>=1){
            const int sx=cx-DS/2, sy=yEnd-DS/2;
            canvas.pushSprite(&dotSpr,-sx,-sy);                  // salin latar lock screen di area titik
#if RP_LIBS_PROFILE == 2
            bootDrawFlame(dotSpr,DS/2,DS/2,pr,1.0f,1.0f,0.0f);
#else
            bootDrawDot(dotSpr,DS/2,DS/2,pr,1.0f,0.0f);
#endif
            display.setClipRect(x0,y0,ww,wh);                    // jangan bocor keluar jendela
            dotSpr.pushSprite(sx,sy);
            display.clearClipRect();
          }
        }
        // (b) sudut bulat: pil (7) -> 16 di sepertiga awal -> 0 menjelang penuh
        int rr=7+(int)(9.0f*((ez*3.0f>1.0f)?1.0f:ez*3.0f)+0.5f);
        if(ez>0.75f) rr=(int)((float)rr*(1.0f-(ez-0.75f)/0.25f)+0.5f);
        if(rr>ww/2) rr=ww/2;
        if(rr>wh/2) rr=wh/2;
        if(rr>=2){
          for(int i=0;i<rr;i++){
            const float dy=(float)rr-((float)i+0.5f);
            const int dx=rr-(int)(sqrtf((float)rr*(float)rr-dy*dy)+0.5f);
            if(dx>0){
              display.fillRect(x0,y0+i,dx,1,0x0000);       display.fillRect(x1-dx,y0+i,dx,1,0x0000);
              display.fillRect(x0,y1-1-i,dx,1,0x0000);     display.fillRect(x1-dx,y1-1-i,dx,1,0x0000);
            }
          }
        }
        // (c) BOOT_V2: bingkai cahaya tipis di tepi jendela (kini mengikuti sudut bulat)
        float ga=1.0f-ez; ga=ga*ga*0.9f;
        if(ga>0.03f && ww>4 && wh>4){
          display.drawRoundRect(x0,y0,ww,wh,rr,lerpColor565(0x0000,GACC,ga));
          display.drawRoundRect(x0+1,y0+1,ww-2,wh-2,(rr>1)?rr-1:0,lerpColor565(0x0000,GACC,ga*0.4f));
        }
      }
'''

s = once(s, OLD_GLOW, NEW_GLOW, "bingkai cahaya jendela")

with open(PH, "w", encoding="utf-8", newline="") as f:
    f.write(s.replace("\n", nl))

if os.path.isfile(CL):
    with open(CL, "r", encoding="utf-8", newline="") as f:
        cl = f.read()
    cnl = "\r\n" if "\r\n" in cl else "\n"
    entry = ("## Unreleased" + cnl +
             "- Changed: boot to lock screen island transition polish (BOOT_LOGO_ISLAND2). The opening window now starts as a rounded pill and its corners ease to square as it fills the screen; "
             "the dot (fire icon on high-performance builds) is absorbed into the window instead of vanishing; the dot's float-up phase is slightly longer (380 ms, 220 ms when boot is skipped). "
             "Not yet built or tested on a device. Script: `apply_boot_logo_island2.py`" + cnl)
    if "## Unreleased" in cl and MARK not in cl:
        cl = cl.replace("## Unreleased" + cnl, entry, 1)
        with open(CL, "w", encoding="utf-8", newline="") as f:
            f.write(cl)

print("OK: BOOT_LOGO_ISLAND2 terpasang.")
