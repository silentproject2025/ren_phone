#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_boot_v2_patch.py  (marker BOOT_V2)

Perbarui boot sequence NyxOS. Animasi huruf "NyxOS" TIDAK disentuh (tahap Reveal tetap persis).
Tanpa glitch, tanpa gauge/meter.

  1. Lubang hitam: "bintang tercabik" (tidal disruption). Bintang kecil jatuh spiral dari pinggir,
     tubuhnya memanjang jadi aliran cahaya, lalu tumbukannya membuat piringan menyala putih sesaat
     (flare) + cincin kejut kecil, baru piringan runtuh jadi titik -> "NyxOS".
  2. Lencana HIGH PERFORMANCE (hanya build RP_LIBS_PROFILE==2): meter 12 segmen DIHAPUS. Gantinya:
     ikon api menyala, label disapu kilau terang sekali, garis panas melebar dari tengah, dan
     percikan bara naik dari garis itu.
  3. Tagline "Beyond the Event Horizon": kilau menyapu kiri ke kanan saat fade-in (frame akhir sama persis).
  4. Transisi ke lock screen: tepi jendela yg membuka diberi bingkai cahaya tipis yg meredup
     (oranye di build high-performance, putih kebiruan di build lain).

Jalankan dari akar repo:  python3 apply_boot_v2_patch.py     (idempoten)
"""
import os
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
PH = os.path.join(ROOT, "firmware", "phone", "phone.ino")
MARK = "BOOT_V2"

if not os.path.isfile(PH):
    sys.exit("Jalankan dari akar repo (butuh firmware/phone/phone.ino).")

with open(PH, "r", encoding="utf-8", newline="") as f:
    src = f.read()

if MARK in src:
    print("Sudah terpasang (BOOT_V2). Tidak ada perubahan.")
    sys.exit(0)

nl = "\r\n" if "\r\n" in src else "\n"
s = src.replace("\r\n", "\n")


def rep(text, old, new, what):
    n = text.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor '%s' ditemukan %d kali (harus 1). phone.ino sudah beda dari versi yg dipakai patch ini." % (what, n))
    return text.replace(old, new, 1)


# ------------------------------------------------------------------ 1. bintang tercabik
STAR_FUNCS = r'''// BOOT_V2: "bintang tercabik" (tidal disruption). Bintang kecil jatuh spiral dari pinggir layar ke lubang
// hitam; makin dekat, ekornya makin ditarik panjang (spaghettifikasi). Tumbukannya = flare piringan.
static void bootStarPos(float s,int cx,int cy,float R,float rS0,float a0,int& x,int& y){
  float rem=1.0f-s; if(rem<0.0f) rem=0.0f;
  float r=R*1.05f+(rS0-R*1.05f)*powf(rem,1.6f);
  float a=a0+0.9f*s+3.4f*s*s;                  // makin dekat, makin cepat berputar
  x=cx+(int)(cosf(a)*r); y=cy+(int)(sinf(a)*r*0.5f);
}
static void bootDrawStarEvent(int cx,int cy,float R,float rS0,float a0,float s,float vis){
  if(s<=0.0f || s>=1.0f || vis<=0.02f) return;
  const uint16_t HEADC=bootRGB(214,228,255), TAILC=bootRGB(255,120,40);
  const int TR=16;
  for(int k=TR;k>=1;k--){
    float sk=s-(float)k*(0.014f+0.05f*s*s);   // ekor memanjang saat mendekati lubang
    if(sk<=0.0f) continue;
    int x,y; bootStarPos(sk,cx,cy,R,rS0,a0,x,y);
    float f=1.0f-(float)k/(float)(TR+1); f=f*f*vis;
    uint16_t tc=lerpColor565(0x0000,lerpColor565(HEADC,TAILC,(float)k/(float)TR),f);
    bootDot(x,y,1,tc);
    if(k<=6) nyxAaCircle(canvas,x,y,1,lerpColor565(0x0000,tc,0.55f));   // bagian dekat kepala lebih tebal
  }
  int hx,hy; bootStarPos(s,cx,cy,R,rS0,a0,hx,hy);
  nyxAaCircle(canvas,hx,hy,(int)(5.0f+4.0f*(1.0f-s)),lerpColor565(0x0000,HEADC,0.16f*vis));
  nyxAaCircle(canvas,hx,hy,(int)(3.0f+2.0f*(1.0f-s)),lerpColor565(0x0000,HEADC,0.38f*vis));
  nyxAaCircle(canvas,hx,hy,(s<0.7f)?2:1,lerpColor565(0x0000,0xFFFF,vis));
}

'''

s = rep(s, "void bootStageEventHorizon(int w,int h){",
        STAR_FUNCS + "void bootStageEventHorizon(int w,int h){", "bootStageEventHorizon")

s = rep(s, "  const unsigned long TOTAL=SEED+IGN+ORB+COL;\n",
        "  const unsigned long TOTAL=SEED+IGN+ORB+COL;\n"
        "  // BOOT_V2: jadwal bintang tercabik di dalam fase orbit; tumbukan -> flare piringan 450 ms\n"
        "  const unsigned long STS=SEED+IGN+(unsigned long)(ORB*0.04f), STD=(unsigned long)(ORB*0.80f);\n"
        "  const float rS0=rOut*0.98f, a0S=-2.4f;\n",
        "TOTAL")

s = rep(s, "    float pulse=0.88f+0.12f*sinf(tSec*5.0f);\n",
        "    float pulse=0.88f+0.12f*sinf(tSec*5.0f);\n"
        "    float starS=(el>STS)?(float)(el-STS)/(float)STD:0.0f;   // BOOT_V2\n"
        "    float flare=0.0f;\n"
        "    if(el>=STS+STD && el<STS+STD+450UL){ float fq=1.0f-(float)(el-STS-STD)/450.0f; flare=fq*fq*(1.0f-colP); }\n",
        "pulse")

s = rep(s, "    bootDrawAmbientGlow(cx,cy,(int)(curR*2.7f+6.0f),holeP*scale*pulse);\n",
        "    bootDrawAmbientGlow(cx,cy,(int)(curR*2.7f+6.0f),holeP*scale*(pulse+0.5f*flare));   // BOOT_V2\n",
        "ambient glow")

s = rep(s, "        uint16_t base=lerpColor565(bootDiskColor(p.u),0xFFFF,colP*0.85f);\n",
        "        uint16_t base=lerpColor565(bootDiskColor(p.u),0xFFFF,colP*0.85f+flare*0.5f);   // BOOT_V2: flare\n",
        "base color")

s = rep(s, "    // titik terang di akhir runtuh (jadi sumber garis cahaya tahap berikutnya)\n",
        "    // BOOT_V2: bintang tercabik + cincin kejut tumbukan\n"
        "    { float sv=starS/0.12f; if(sv>1.0f) sv=1.0f; bootDrawStarEvent(cx,cy,R,rS0,a0S,starS,sv*(1.0f-colP)); }\n"
        "    if(flare>0.02f){\n"
        "      int ix,iy; bootStarPos(1.0f,cx,cy,R,rS0,a0S,ix,iy);\n"
        "      nyxAaCircleRing(canvas,ix,iy,(int)(2.0f+22.0f*(1.0f-flare)),lerpColor565(0x0000,bootRGB(255,214,170),0.85f*flare));\n"
        "      nyxAaCircle(canvas,ix,iy,3,lerpColor565(0x0000,0xFFFF,flare));\n"
        "    }\n"
        "    // titik terang di akhir runtuh (jadi sumber garis cahaya tahap berikutnya)\n",
        "titik terang")

# ------------------------------------------------------------------ 2. lencana HIGH PERFORMANCE
b0 = s.find("void bootDrawPerfBadge(int cx,int cy,float p){")
b1 = s.find("void bootStagePerf(int w,int h,unsigned long DUR){")
if b0 < 0 or b1 < 0 or b1 < b0:
    sys.exit("GAGAL: fungsi bootDrawPerfBadge/bootStagePerf tidak ditemukan.")
NEW_BADGE = r'''void bootDrawPerfBadge(int cx,int cy,float p){   // BOOT_V2: ikon api + label berkilau + garis panas + bara (tanpa meter)
  if(p<0.0f) p=0.0f; if(p>1.0f) p=1.0f;
  const int by=cy+46;
  const char* lb="HIGH PERFORMANCE"; const int n=16, tw=n*6, lx=cx-tw/2+4;
  const uint16_t C1=RP_PERF_COL, C2=RP_PERF_COL2;
  float lit=p*1.8f; if(lit>1.0f) lit=1.0f;
  nyxIconDraw(canvas,RP_PERF_SYM,cx-tw/2-6,by+4,(int)(4+4*lit),lerpColor565(0x0000,C2,lit));   // ikon api dari icon pack
  // kilau: pita terang menyapu label sekali (kiri -> kanan); p=1 -> kembali polos, sama dgn frame statis
  const float sx=(float)lx+(-0.3f+1.6f*p)*(float)tw;
  canvas.setTextSize(1);
  for(int i=0;i<n;i++){
    int x=lx+i*6;
    float b=1.0f-fabsf((float)x-sx)/22.0f; if(b<0.0f) b=0.0f;
    canvas.setTextColor(lerpColor565(lerpColor565(0x0000,C1,lit),0xFFFF,b*0.85f*lit));
    char ch[2]={lb[i],0};
    canvas.setCursor(x,by); canvas.print(ch);
  }
  // garis panas: melebar dari tengah, amber di pusat -> oranye di ujung
  int hw=(int)((float)tw*0.5f*navEase(p));
  for(int dx=-hw; dx<hw; dx+=2){
    float f=1.0f-fabsf((float)dx)/(float)(hw>0?hw:1);
    uint16_t c=lerpColor565(0x0000,lerpColor565(C1,C2,f),0.25f+0.75f*f);
    canvas.fillRect(cx+dx,by+13,2,1,c);
    canvas.fillRect(cx+dx,by+14,2,1,lerpColor565(0x0000,c,0.25f));
  }
  // percikan bara naik dari garis panas (hanya saat p<1; frame statis = tanpa bara)
  for(int i=0;i<14;i++){
    float u=(p-0.03f*(float)i)/0.34f; if(u<=0.0f || u>=1.0f) continue;
    float hx=fmodf((float)i*0.61803f+0.13f,1.0f);
    int ex=lx+(int)(hx*(float)tw)+(int)(sinf((float)i*2.1f+u*6.0f)*3.0f);
    int ey=by+12-(int)(u*(16.0f+6.0f*hx));
    float a=1.0f-u; a=a*a;
    int es=(u<0.6f)?2:1;
    canvas.fillRect(ex,ey,es,es,lerpColor565(0x0000,lerpColor565(0xFFFF,C1,u),a));
  }
}
'''
s = s[:b0] + NEW_BADGE + s[b1:]

# ------------------------------------------------------------------ 3. tagline berkilau
s = rep(s,
        "    canvas.setTextSize(1);\n"
        "    canvas.setTextColor(lerpColor565(0x0000,bootRGB(150,150,165),p));\n"
        "    canvas.setCursor(cx-twTag/2,cy+26); canvas.print(tag);\n",
        "    canvas.setTextSize(1);\n"
        "    {   // BOOT_V2: kilau menyapu tagline saat fade-in; p=1 -> persis sama dgn frame statis\n"
        "      const int tx0=cx-twTag/2; const float shx=(float)tx0+(-0.25f+1.5f*p)*(float)twTag;\n"
        "      float fa=p*1.6f; if(fa>1.0f) fa=1.0f;\n"
        "      for(int ci=0;ci<(int)strlen(tag);ci++){\n"
        "        int gx=tx0+ci*6; float b=1.0f-fabsf((float)gx-shx)/20.0f; if(b<0.0f) b=0.0f;\n"
        "        canvas.setTextColor(lerpColor565(lerpColor565(0x0000,bootRGB(150,150,165),fa),0xFFFF,b*0.8f*fa));\n"
        "        char ch[2]={tag[ci],0};\n"
        "        canvas.setCursor(gx,cy+26); canvas.print(ch);\n"
        "      }\n"
        "    }\n",
        "tagline")

# ------------------------------------------------------------------ 4. bingkai cahaya transisi
s = rep(s, "  const int ox=cx-27, oy=yEnd-9, ow=54, oh=18;\n  int lx0=-1,ly0=-1,lx1=-1,ly1=-1;\n",
        "  const int ox=cx-27, oy=yEnd-9, ow=54, oh=18;\n  int lx0=-1,ly0=-1,lx1=-1,ly1=-1;\n"
        "#if RP_LIBS_PROFILE == 2\n"
        "  const uint16_t GACC=RP_PERF_COL;   // BOOT_V2: bingkai cahaya tepi jendela\n"
        "#else\n"
        "  const uint16_t GACC=bootRGB(190,195,220);\n"
        "#endif\n",
        "lx0 init")

s = rep(s,
        "      display.setClipRect(x0,y0,x1-x0,y1-y0);\n"
        "      canvas.pushSprite(0,0);\n"
        "      display.clearClipRect();\n",
        "      display.setClipRect(x0,y0,x1-x0,y1-y0);\n"
        "      canvas.pushSprite(0,0);\n"
        "      display.clearClipRect();\n"
        "      {   // BOOT_V2: bingkai cahaya tipis di tepi jendela; frame berikutnya menimpanya (jendela terus tumbuh)\n"
        "        float ga=1.0f-ez; ga=ga*ga*0.9f;\n"
        "        if(ga>0.03f && x1-x0>4 && y1-y0>4){\n"
        "          display.drawRect(x0,y0,x1-x0,y1-y0,lerpColor565(0x0000,GACC,ga));\n"
        "          display.drawRect(x0+1,y0+1,x1-x0-2,y1-y0-2,lerpColor565(0x0000,GACC,ga*0.4f));\n"
        "        }\n"
        "      }\n",
        "pushSprite window")

# penanda di komentar blok boot
s = rep(s, "uint16_t lerpColor565(uint16_t c1, uint16_t c2, float t){",
        "// BOOT_V2: bintang tercabik di lubang hitam, lencana HIGH PERFORMANCE tanpa meter (kilau + garis panas + bara),\n"
        "// kilau tagline, bingkai cahaya di transisi ke lock screen. Tahap Reveal (huruf NyxOS) tidak diubah.\n"
        "uint16_t lerpColor565(uint16_t c1, uint16_t c2, float t){", "marker")

out = s.replace("\n", nl) if nl == "\r\n" else s
with open(PH, "w", encoding="utf-8", newline="") as f:
    f.write(out)

# ------------------------------------------------------------------ CHANGELOG
cl = os.path.join(ROOT, "CHANGELOG.md")
if os.path.isfile(cl):
    with open(cl, "r", encoding="utf-8", newline="") as f:
        c = f.read()
    if MARK not in c:
        entry = ("- Changed: new boot sequence details (" + MARK + "). The black hole now eats a small star: it falls in on a spiral, "
                 "its tail stretches as it gets close, and the impact makes the accretion disk flare white for a moment before it collapses into the *NyxOS* reveal (the letters themselves are unchanged). "
                 "The *HIGH PERFORMANCE* badge (high-performance builds only) lost its segmented meter: the fire icon lights up, a highlight sweeps over the label, a heat line widens from the centre and embers rise from it. "
                 "The tagline gets the same highlight sweep. The window that opens to the lock screen has a thin glowing edge (orange on high-performance builds). "
                 "No glitch effect, no flashing. Not yet built or tested on a device.\n")
        marker = "## Unreleased\n"
        if marker in c:
            c = c.replace(marker, marker + entry, 1)
            with open(cl, "w", encoding="utf-8", newline="") as f:
                f.write(c)

print("Selesai (BOOT_V2): phone.ino + CHANGELOG.md diperbarui.")
print("Build, flash, lalu cold boot (colok baterai/reset) untuk lihat animasi penuh; restart dari menu Daya memakai boot cepat (tanpa lubang hitam).")
