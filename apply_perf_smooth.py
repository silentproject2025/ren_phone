#!/usr/bin/env python3
# apply_perf_smooth.py -- PERF_MOVE_V1 + SW_BGCACHE_V1  (target: firmware/phone/phone.ino)
# Jalankan dari root repo:  python3 apply_perf_smooth.py   (--check = cek anchor saja)
#  1) PERF_MOVE_V1  : selama jari MENGGESER (+220 ms sesudahnya) -> CPU naik ke clock boost (uiBoostKick) dan
#                     drawGlassPanel() pakai panel rata (tanpa bayangan/gradasi/mosaic) -> scroll list berkaca jadi ringan.
#                     Begitu jari diam, kaca penuh kembali otomatis.
#  2) SW_BGCACHE_V1 : App Switcher: wallpaper yg sudah di-dim disimpan 1x (PSRAM) saat sudah penuh terbuka, jadi tiap frame swipe
#                     cukup 1 salinan, bukan salin wallpaper + alpha-blend satu layar penuh. Dibebaskan saat switcher ditutup.
import os, sys
M1, M2 = "PERF_MOVE_V1", "SW_BGCACHE_V1"
P = os.path.join("firmware", "phone", "phone.ino")
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
if not os.path.exists(P): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % P)
s = rd(P)
if M1 in s or M2 in s: print("sudah terpasang"); sys.exit(0)

# --- 1a) global penanda gerak (sebelum drawGlassPanel)
s = sub(s,
"bool ccNoShadow=false;   // SMOOTH_FX_V1: CC tanpa bayangan (konsisten saat bergerak & diam)\n",
"bool ccNoShadow=false;   // SMOOTH_FX_V1: CC tanpa bayangan (konsisten saat bergerak & diam)\n"
"unsigned long glassMoveUntilMs=0;   // PERF_MOVE_V1: sampai kapan jari dianggap 'sedang menggeser' (panel kaca -> rata)\n"
"#define PERF_MOVE_HOLD_MS 220UL\n", "global glass move")

# --- 1b) jalur rata di drawGlassPanel
s = sub(s,
"  shadowSoft(s,x,y,w,h,radius);\n  if(ccNoShadow){   // CC_FLAT_PANEL_V1",
"""  if((long)(glassMoveUntilMs-millis())>0){   // PERF_MOVE_V1: jari menggeser -> panel rata, tanpa bayangan/gradasi (jauh lebih ringan)
    if(w>2 && h>2){
      uint16_t gc = blend565(glassSampleAvg(s,x,y,w,h,3), tint, tintAlpha);
      nyxAaRR(s, x,y,w,h,radius, gc);
      nyxAaRRRing(s, x,y,w,h,radius, blend565(gc, T().text, 55));
    }
    return;
  }
  shadowSoft(s,x,y,w,h,radius);
  if(ccNoShadow){   // CC_FLAT_PANEL_V1""", "glass flat path")

# --- 1c) deteksi geser di loop() (satu tempat utk semua layar)
s = sub(s,
"  bool touched=getInputPoint(tp); // touchscreen fisik (lihat getInputPoint())\n  int tx=touched?(int)tp.x:0,ty=touched?(int)tp.y:0;\n  bool newT=touched&&!wasTouched;\n",
"""  bool touched=getInputPoint(tp); // touchscreen fisik (lihat getInputPoint())
  int tx=touched?(int)tp.x:0,ty=touched?(int)tp.y:0;
  bool newT=touched&&!wasTouched;
  {   // PERF_MOVE_V1: jari bergeser >=3 px -> clock boost + kaca rata selama menggeser (berlaku utk semua layar/list)
    static int pmx=0, pmy=0;
    if(touched){
      if(newT){ pmx=tx; pmy=ty; }
      else if(abs(tx-pmx)+abs(ty-pmy)>=3){ pmx=tx; pmy=ty; glassMoveUntilMs=millis()+PERF_MOVE_HOLD_MS; uiBoostKick(); }
    }
  }
""", "touch hook")

# --- 2a) helper cache wallpaper ter-dim (sebelum closeAppSwitcherNow dipakai)
s = sub(s,
"bool switcherHasRealTouch=false;\n",
"""bool switcherHasRealTouch=false;
// SW_BGCACHE_V1: wallpaper + dim (120) disimpan SEKALI selagi switcher penuh terbuka -> frame swipe cukup 1 salinan.
static LGFX_Sprite swBgDim(&display);
static bool swBgDimOk=false;
static void swBgDimFree(){ if(swBgDim.getBuffer()) swBgDim.deleteSprite(); swBgDimOk=false; }
static bool swBgDimGet(){
  if(!wallpaperReady) return false;
  if(swBgDimOk && swBgDim.getBuffer() && swBgDim.width()==SCR_W && swBgDim.height()==SCR_H) return true;
  swBgDimFree();
  if(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < (size_t)SCR_W*(size_t)SCR_H*2 + 1500000UL) return false;   // sisakan PSRAM utk Doom/NES/dll
  swBgDim.setColorDepth(16); swBgDim.setPsram(true);
  if(!swBgDim.createSprite(SCR_W,SCR_H)){ swBgDimFree(); return false; }
  wallpaperImg.pushSprite(&swBgDim,0,0);
  swBgDim.fillRectAlpha(0,0,SCR_W,SCR_H,120,TFT_BLACK);
  swBgDimOk=true; return true;
}
""", "switcher cache helper")

# --- 2b) bebaskan saat switcher ditutup (2 tempat)
s = sub(s,
"  appSwitcherOpen=false; swAnimating=false; swClosing=false; swProg=1.0f; swGhostOn=false;\n",
"  appSwitcherOpen=false; swAnimating=false; swClosing=false; swProg=1.0f; swGhostOn=false; swBgDimFree();   // SW_BGCACHE_V1\n", "free now")
s = sub(s,
"    if(swClosing){ swClosing=false; appSwitcherOpen=false; swProg=1.0f; }",
"    if(swClosing){ swClosing=false; appSwitcherOpen=false; swProg=1.0f; swBgDimFree(); }   // SW_BGCACHE_V1", "free anim")

# --- 2c) pakai cache saat switcher penuh terbuka
s = sub(s,
"""  if(wallpaperReady){
    wallpaperImg.pushSprite(&s,0,0);
    if(dimA>0) s.fillRectAlpha(0,0,SCR_W,SCR_H,dimA,TFT_BLACK); // dim overlay -- kartu kaca di atasnya tetap kebaca jelas
  } else {""",
"""  if(wallpaperReady){
    if(dimA>=120 && swBgDimGet()) swBgDim.pushSprite(&s,0,0);   // SW_BGCACHE_V1: 1 salinan, tanpa alpha-blend layar penuh
    else {
      wallpaperImg.pushSprite(&s,0,0);
      if(dimA>0) s.fillRectAlpha(0,0,SCR_W,SCR_H,dimA,TFT_BLACK); // dim overlay -- kartu kaca di atasnya tetap kebaca jelas
    }
  } else {""", "switcher draw")

if CHECK: print("OK: semua anchor ketemu (belum ditulis)."); sys.exit(0)
wr(P, s)
print("terpasang %s + %s -> %s" % (M1, M2, P))
