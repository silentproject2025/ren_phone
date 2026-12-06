#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_boot_flagship.py  (marker BOOT_FLAGSHIP)

Boot sequence gaya flagship, teks "NyxOS" saja. Menggantikan BOOT_V3 "modern" (huruf naik satu-satu + kilau + tagline)
untuk build NON high-performance. Build high-performance (bootStageGame) TIDAK diubah.

Urutan (cold boot ~1,1 dtk + jeda; restart dari menu Daya ~0,65 dtk):
  1. titik putih kecil muncul di tengah layar hitam
  2. titik memanjang jadi garis tipis horizontal (easing out-expo)
  3. garis "membuka" sebagai jendela vertikal; huruf NyxOS tampil di dalamnya, jarak antar-huruf merapat + fade-in
  4. satu kilau tipis menyapu garis di bawah logo, lalu diam
Frame akhir sama persis dgn frame skip dan awal bootToLockReveal() (NyxOS size 3, tanpa efek tambahan).

Tagline "Beyond the Event Horizon" DIMATIKAN secara default. Nyalakan lagi dgn build flag -DBOOT_FS_TAG=1.
Build high-performance tetap memakai tagline (alur gaming-nya tidak disentuh).

Jalankan dari akar repo:  python3 apply_boot_flagship.py     (idempoten)
"""
import os
import re
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
PH = os.path.join(ROOT, "firmware", "phone", "phone.ino")
CL = os.path.join(ROOT, "CHANGELOG.md")
MARK = "BOOT_FLAGSHIP"

if not os.path.isfile(PH):
    sys.exit("Jalankan dari akar repo (butuh firmware/phone/phone.ino).")

with open(PH, "r", encoding="utf-8", newline="") as f:
    src = f.read()

if MARK in src:
    print("Sudah terpasang (BOOT_FLAGSHIP). Tidak ada perubahan.")
    sys.exit(0)

nl = "\r\n" if "\r\n" in src else "\n"
s = src.replace("\r\n", "\n")


def once(text, old, new, what):
    n = text.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor '%s' ditemukan %d kali (harus 1). phone.ino sudah beda dari versi yg dipakai patch ini." % (what, n))
    return text.replace(old, new, 1)


# ------------------------------------------------------------------ 1. fungsi baru
FUNCS = r'''// BOOT_FLAGSHIP: boot gaya flagship, teks saja. Titik -> garis tipis -> garis membuka jadi jendela yg menampilkan
// "NyxOS" (jarak huruf merapat) -> satu kilau tipis di bawah logo. Frame akhir = NyxOS size 3 (sama dgn frame skip).
// Tagline hanya bila BOOT_FS_TAG=1 (build high-performance selalu pakai tagline karena alur gaming-nya tidak berubah).
#ifndef BOOT_FS_TAG
#define BOOT_FS_TAG 0
#endif
#if RP_LIBS_PROFILE == 2
#define BOOT_TAG_ON 1
#else
#define BOOT_TAG_ON BOOT_FS_TAG
#endif
static float bootExpoOut(float t){
  if(t<=0.0f) return 0.0f; if(t>=1.0f) return 1.0f;
  return 1.0f-powf(2.0f,-10.0f*t);
}
static float bootSeg(float lp,float a,float b){
  float t=(lp-a)/(b-a); if(t<0.0f) t=0.0f; if(t>1.0f) t=1.0f; return t;
}
void bootStageFlagship(int w,int h,unsigned long DUR,unsigned long holdMs){
  if(bootSkipReq) return;
  const int cx=w/2, cy=h/2-16;
  const int my=cy-2;                 // tengah vertikal teks size 3 (tinggi 24)
  const int hh=14;                   // setengah tinggi jendela saat terbuka penuh
  const int tx0=cx-45, tx1=cx+45;    // lebar logo (5 huruf x 18 px)
  unsigned long t0=millis();
  for(;;){
    float lp=(float)(millis()-t0)/(float)DUR; if(lp>1.0f) lp=1.0f;
    canvas.fillSprite(0x0000);

    // 1-2) titik -> garis tipis, memudar saat jendela membuka
    if(lp<0.78f){
      float dotA=bootSeg(lp,0.00f,0.14f);
      float lineP=bootExpoOut(bootSeg(lp,0.12f,0.40f));
      float lineA=1.0f-bootSeg(lp,0.50f,0.72f);
      float a=dotA*lineA;
      int half=2+(int)(46.0f*lineP);
      uint16_t c=lerpColor565(0x0000,0xFFFF,a);
      if(lineP<0.3f) nyxAaCircle(canvas,cx,my,2,c);
      canvas.drawFastHLine(cx-half,my,2*half+1,c);
      uint16_t c2=lerpColor565(0x0000,0xFFFF,a*0.22f);
      canvas.drawFastHLine(cx-half/2,my-1,half+1,c2);
      canvas.drawFastHLine(cx-half/2,my+1,half+1,c2);
    }

    // 3) jendela membuka dari garis; logo di dalamnya, jarak huruf merapat + fade-in
    float openP=bootExpoOut(bootSeg(lp,0.34f,0.80f));
    if(openP>0.01f){
      int hw=1+(int)((float)hh*openP);
      float tp=bootSeg(lp,0.34f,0.62f);
      canvas.setClipRect(0,my-hw,w,hw*2);
      bootDrawNyxText(cx,cy,(int)(14.0f*(1.0f-openP)),tp);
      canvas.clearClipRect();
    }

    // 4) kilau tipis menyapu garis di bawah logo, sekali
    float sp=bootSeg(lp,0.58f,0.96f);
    if(sp>0.0f && sp<1.0f){
      int sx=tx0-36+(int)((float)(tx1-tx0+36)*navEase(sp));
      for(int k=0;k<36;k++){
        int x=sx+k; if(x<tx0||x>tx1) continue;
        float b=sinf(3.14159f*(float)k/35.0f);
        canvas.drawPixel(x,cy+18,lerpColor565(0x0000,0xFFFF,0.9f*b));
      }
    }

#if BOOT_TAG_ON
    { float ta=navEase(bootSeg(lp,0.72f,1.0f)); bootDrawTag(cx,cy,ta,(int)(4.0f*(1.0f-ta))); }
#endif

    push();
    if(lp>=1.0f) break;
    if(bootSkipPoll()) return;
    delay(1);
    if(wifiConnected && webServerRunning) webServer.handleClient();
    yield();
  }
  { unsigned long th0=millis(); while(millis()-th0<holdMs){ if(bootSkipPoll()) break; delay(5); } }
}

'''

ANCHOR_GAME = "#if RP_LIBS_PROFILE == 2\n// BOOT_V3 gaming: boot ala HP gaming flagship"
s = once(s, ANCHOR_GAME, FUNCS + ANCHOR_GAME, "blok BOOT_V3 gaming")

# ------------------------------------------------------------------ 2. runBootSequence: ganti tahap non-perf
s, n1 = re.subn(
    r"bootStageModernIn\(w,h,500\);[^\n]*\n\s*bootStageModernProgress\(w,h,650\);[^\n]*\n\s*bootStageModernDone\(w,h,300,100\);",
    "bootStageFlagship(w,h,650,60);           // BOOT_FLAGSHIP (restart cepat)", s)
s, n2 = re.subn(
    r"bootStageModernIn\(w,h,1000\);[^\n]*\n\s*bootStageModernProgress\(w,h,1500\);[^\n]*\n\s*bootStageModernDone\(w,h,450,350\);[^\n]*",
    "bootStageFlagship(w,h,1100,200);         // BOOT_FLAGSHIP: titik -> garis -> logo membuka -> kilau", s)
if n1 != 1 or n2 != 1:
    sys.exit("GAGAL: panggilan bootStageModern* di runBootSequence() tidak cocok (%d, %d)." % (n1, n2))

# ------------------------------------------------------------------ 3. frame skip: tagline ikut flag
s = once(s,
    "    canvas.setTextSize(1);\n    canvas.setTextColor(bootRGB(150,150,165));\n    canvas.setCursor(cx-twTag/2,cy+26); canvas.print(tag);\n",
    "#if BOOT_TAG_ON   // BOOT_FLAGSHIP\n    canvas.setTextSize(1);\n    canvas.setTextColor(bootRGB(150,150,165));\n    canvas.setCursor(cx-twTag/2,cy+26); canvas.print(tag);\n#else\n    (void)twTag; (void)tag;\n#endif\n",
    "frame skip tagline")

# ------------------------------------------------------------------ 4. transisi ke lock screen: tagline ikut flag
s = once(s, "    if(ta>0.02f){", "    if(BOOT_TAG_ON && ta>0.02f){   // BOOT_FLAGSHIP", "tagline bootToLockReveal")

out = s.replace("\n", nl)
with open(PH, "w", encoding="utf-8", newline="") as f:
    f.write(out)

# ------------------------------------------------------------------ 5. CHANGELOG
if os.path.isfile(CL):
    with open(CL, "r", encoding="utf-8", newline="") as f:
        cl = f.read()
    cnl = "\r\n" if "\r\n" in cl else "\n"
    entry = ("## Unreleased" + cnl +
             "- Changed: flagship boot sequence, text only (BOOT_FLAGSHIP). On the standard builds a white dot appears on black, stretches into a thin line, "
             "the line opens like a window that shows *NyxOS* (letter spacing tightens while it fades in), and one thin highlight sweeps under the logo. "
             "About 1.1 s on a cold boot (0.65 s after Restart from the power menu); tap-to-skip and the transition to the lock screen are unchanged. "
             "The tagline is off by default (build flag `-DBOOT_FS_TAG=1` brings it back). The high-performance boot is not changed. Not yet built or tested on a device. "
             "Script: `apply_boot_flagship.py`" + cnl)
    if "## Unreleased" in cl and "BOOT_FLAGSHIP" not in cl:
        cl = cl.replace("## Unreleased" + cnl, entry, 1)
        with open(CL, "w", encoding="utf-8", newline="") as f:
            f.write(cl)

print("OK: BOOT_FLAGSHIP terpasang. Build non-perf pakai bootStageFlagship(); tagline off (BOOT_FS_TAG=0).")
