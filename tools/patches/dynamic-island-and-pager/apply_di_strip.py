#!/usr/bin/env python3
# apply_di_strip.py -- DI_STRIP_V1  (target: firmware/phone/phone.ino, CHANGELOG.md)
# Animasi Dynamic Island tidak mulus saat wallpaper aktif (terutama landscape). Penyebab: wallpaper mematikan
# cache Home (homeCacheUsable) dan pil DI selalu minta frame PENUH -> tiap frame morph menggambar ulang wallpaper
# + semua kartu kaca + ikon (renderCurrentFrame), padahal yg berubah cuma pil di strip atas. Animasi pil berbasis
# waktu (420 ms), jadi frame lambat = pil loncat.
# Sekarang: tiap frame penuh Home mengambil SNAPSHOT strip atas (DI_STRIP_H baris, sebelum pil digambar). Selagi pil
# beranimasi dan tidak ada alasan redraw lain, yg dilakukan cuma: salin snapshot ke canvas -> gambar pil -> push().
# push() tetap dipakai (bukan push langsung) supaya diff-push ST7796 + pager hardware-scroll (HP_DI_FAST_V1) tetap
# konsisten. Ada alasan redraw lain / snapshot basi / overlay terbuka -> jatuh ke frame penuh seperti dulu.
# Matikan: -DDI_STRIP_V1_ON=0
# Jalankan dari root repo:  python3 apply_di_strip.py
import os, sys
PH = os.path.join("firmware", "phone", "phone.ino")
CL = "CHANGELOG.md"
for p in (PH, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
s = open(PH, encoding="utf-8", newline="").read()
cl = open(CL, encoding="utf-8", newline="").read()
if "DI_STRIP_V1" in s: print("sudah terpasang"); sys.exit(0)
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n"); cl = cl.replace("\r\n", "\n")

def rep(src, old, new, name):
    n = src.count(old)
    if n != 1: sys.exit("GAGAL: pola %s ditemukan %dx (harus 1x)." % (name, n))
    return src.replace(old, new)

# ---- 1. flag + forward decl sebelum diUpdate() ----
a1 = "// Dipanggil TIAP loop() (murah): urus auto-collapse expanded->compact/idle\n"
n1 = ("// DI_STRIP_V1: frame animasi pil cukup menggambar ulang strip atas (lihat diStripRender di dekat renderCurrentFrame).\n"
      "#ifndef DI_STRIP_V1_ON\n"
      "#define DI_STRIP_V1_ON 1\n"
      "#endif\n"
      "bool diStripReq = false;   // DI_STRIP_V1: ada permintaan frame-strip pil yg belum dilayani loop()\n"
      "bool diStripPossible();    // DI_STRIP_V1\n")
s = rep(s, a1, n1 + a1, "diUpdate-comment")

# ---- 2. diUpdate: minta frame-strip (bukan frame penuh) kalau memungkinkan ----
a2 = "    else if(diWant || diDeferred){ needRedraw = true; diDeferred = false; }\n"
n2 = ("    else if(diWant || diDeferred){   // DI_STRIP_V1\n"
      "      if(diWant && diStripPossible()){\n"
      "        static unsigned long diStripLastMs = 0; const unsigned long nowS = millis();\n"
      "        if(nowS - diStripLastMs >= 14UL){ diStripLastMs = nowS; diStripReq = true; }   // batas ~70 fps, loop tak berputar sia2\n"
      "      } else needRedraw = true;\n"
      "      diDeferred = false;\n"
      "    }\n")
s = rep(s, a2, n2, "diUpdate-redraw")

# ---- 3. helper (snapshot + cek + render strip) sebelum renderCurrentFrame() ----
a3 = "void renderCurrentFrame(){\n  if(nyxThFreezeFrame()) return;   // NYX_TH_V4\n"
helpers = r'''// =====================================================================
// DI_STRIP_V1 -- frame animasi Dynamic Island cuma menggambar ulang strip atas.
// diSnap = salinan DI_STRIP_H baris teratas canvas dari frame penuh Home TERAKHIR, diambil tepat SEBELUM pil digambar
// (jadi bersih dari pil + bayangannya). 44 = HP_TOPBAND_H (pager_renphone.ino); pil terbesar berakhir di y=28 + bayangan.
// diSnapValid = nol-kan di awal tiap renderCurrentFrame() & tiap frame pita/pager Home (canvas strip berubah tanpa snapshot).
// =====================================================================
#define DI_STRIP_H 44
LGFX_Sprite diSnap(&display);
bool diSnapValid = false;
bool toastVisibleNow();   // definisi di bawah
static void diSnapCapture(){
#if DI_STRIP_V1_ON
  const int W = canvas.width();
  if(canvas.getColorDepth()!=16 || !canvas.getBuffer() || canvas.height()<=DI_STRIP_H || W<=0){ diSnapValid=false; return; }
  if(diSnap.getBuffer() && (diSnap.width()!=W || diSnap.height()!=DI_STRIP_H)) diSnap.deleteSprite();   // rotasi berubah
  if(!diSnap.getBuffer()){
    if(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < (size_t)W*DI_STRIP_H*2 + 1500000UL){ diSnapValid=false; return; }   // sisakan utk Doom/NES/dll
    diSnap.setColorDepth(16); diSnap.setPsram(true);
    if(!diSnap.createSprite(W, DI_STRIP_H)){ diSnapValid=false; return; }
  }
  memcpy(diSnap.getBuffer(), canvas.getBuffer(), (size_t)W*DI_STRIP_H*2);
  diSnapValid = true;
#else
  diSnapValid = false;
#endif
}
// true = frame animasi pil BOLEH cuma menggambar strip (canvas = Home polos lengkap + snapshot sah).
bool diStripPossible(){
#if DI_STRIP_V1_ON
  if(!diSnapValid || !homeBandReady) return false;
  if(curScreen()!=SCR_HOME) return false;
  if(locked || appSwitcherOpen || controlCenterOpen || notifShadeOpen || panelPullActive || ccAnimating) return false;
  if(homeAodActive || diMenuOpen || powerMenuOpen || lcOpen || callOverlayActive() || callBannerActive() || nyxShotThumbActive()) return false;
  if(kbVisible || homeSearchActive() || homeSearchBar.open || homeSearchBar.animating || homeJiggle || homeGoneIdx>=0) return false;
  if(toastVisibleNow() || hpMotionNow()) return false;
  if(!diSnap.getBuffer() || !canvas.getBuffer() || canvas.getColorDepth()!=16 || diSnap.width()!=canvas.width()) return false;
  return true;
#else
  return false;
#endif
}
// Salin snapshot -> gambar pil -> push() (bukan push langsung: diff-push + pager tetap konsisten).
static void diStripRender(){
  const int W = canvas.width();
  memcpy(canvas.getBuffer(), diSnap.getBuffer(), (size_t)W*DI_STRIP_H*2);
  canvas.setFont(emjF(&lgfx::fonts::Font0));   // sama dgn awal renderCurrentFrame(): status font tak boleh bocor dari frame sebelumnya
  canvas.setTextWrap(false);
  canvas.setTextSize(1);
  canvas.setClipRect(0, 0, W, DI_STRIP_H);
  drawDynamicIsland(canvas);
  canvas.clearClipRect();
  push();
}

'''
n3 = a3 + "  diSnapValid=false; diStripReq=false;   // DI_STRIP_V1: frame penuh/layar lain -> snapshot lama tak sah (dibuat lagi saat pil digambar di Home)\n"
s = rep(s, a3, helpers + n3, "renderCurrentFrame-head")

# ---- 4. ambil snapshot tepat sebelum pil digambar di Home ----
a4 = "    if(!homeBandMode) drawDynamicIsland(canvas); // v14: overlay di atas semua layar (kecuali lock/CC/shade/App Switcher)\n"
n4 = ("    if(!homeBandMode){\n"
      "      if(curScreen()==SCR_HOME) diSnapCapture();   // DI_STRIP_V1: latar strip tanpa pil\n"
      "      drawDynamicIsland(canvas); // v14: overlay di atas semua layar (kecuali lock/CC/shade/App Switcher)\n"
      "    }\n")
s = rep(s, a4, n4, "drawDynamicIsland-call")

# ---- 5. loop(): layani frame-strip; frame pita/pager membatalkan snapshot ----
a5 = ("    if(needRedraw && hpFrame()){   // HOME_PAGER_V1: frame geser halaman (HW scroll / susun canvas)\n"
      "      needRedraw=false;\n"
      "    } else if(needRedraw){\n")
n5 = ("    if(diStripReq){   // DI_STRIP_V1: animasi pil murni -> cuma strip atas\n"
      "      diStripReq=false;\n"
      "      if(needRedraw){ redrawBefore=true; }                                   // ada alasan redraw lain -> frame penuh (pil ikut tergambar)\n"
      "      else if(diStripPossible() && !hpMotionNow()){ diStripRender(); homeWarmMarkReady(); }\n"
      "      else needRedraw=true;                                                  // snapshot/kondisi tak sah -> frame penuh spt dulu\n"
      "    }\n"
      "    if(needRedraw && hpFrame()){   // HOME_PAGER_V1: frame geser halaman (HW scroll / susun canvas)\n"
      "      needRedraw=false; diSnapValid=false;   // DI_STRIP_V1\n"
      "    } else if(needRedraw){\n")
s = rep(s, a5, n5, "loop-home-branch")

a6 = ("        renderHomeBandFrame();\n"
      "      } else {\n"
      "        renderCurrentFrame(); push();\n")
n6 = ("        diSnapValid=false;   // DI_STRIP_V1: pita menimpa baris di bawah status bar -> snapshot strip basi\n"
      "        renderHomeBandFrame();\n"
      "      } else {\n"
      "        renderCurrentFrame(); push();\n")
s = rep(s, a6, n6, "loop-band-call")

# ---- 6. CHANGELOG ----
m = "## Unreleased\n"
if m not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(m, m + "- Fixed: the Dynamic Island animation was not smooth while a wallpaper was active, most visibly in landscape (DI_STRIP_V1). A wallpaper turns off the Home cache, so every frame of the pill morph redrew the whole Home screen (wallpaper, glass cards, icons) although only the pill changes. Each full Home frame now keeps a snapshot of the top 44 rows taken just before the pill is drawn; while the pill animates and nothing else needs a redraw, only that strip is restored, the pill is drawn on it and `push()` is called (diff-push and the landscape pager keep working). Any other redraw reason, an open overlay or a stale snapshot falls back to the old full frame. Off switch: `-DDI_STRIP_V1_ON=0`. Not yet compiled or tested on a device. Script: `apply_di_strip.py`\n", 1)

open(PH, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
open(CL, "w", encoding="utf-8", newline="").write(cl.replace("\n", nl))
print("OK: DI_STRIP_V1 terpasang")
