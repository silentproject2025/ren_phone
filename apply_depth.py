#!/usr/bin/env python3
"""DEPTH_FX_V1: jam Lock Screen di belakang objek wallpaper. Jalankan dari root repo: python apply_depth.py"""
import sys, pathlib

P = pathlib.Path("firmware/phone")
INO, HDR = P / "phone.ino", P / "depth_core.h"
src = INO.read_text(encoding="utf-8", errors="surrogateescape")
if "DEPTH_FX_V1" in src:
    sys.exit("Patch sudah terpasang.")

def sub(old, new):
    global src
    n = src.count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor ketemu {n}x: {old[:70]!r}\nTidak ada file yang diubah.")
    src = src.replace(old, new)

CORE = r'''// depth_core.h -- DEPTH_FX_V1: logika mask (tanpa Arduino). Piksel = RGB565 byte tertukar (buffer sprite LovyanGFX).
#pragma once
#include <stdint.h>
#include <stddef.h>
static inline uint16_t dpSwap(uint16_t v){ return (uint16_t)((v >> 8) | (v << 8)); }
// onBlack/onWhite = potongan PNG digambar di atas hitam / putih. Hasil hampir sama = piksel tidak tembus (alpha > ~50%).
static inline bool dpOpaque(uint16_t onBlack, uint16_t onWhite){
  int a = (dpSwap(onBlack) >> 5) & 63, b = (dpSwap(onWhite) >> 5) & 63;
  return b - a < 32;
}
static inline int dpDiff(uint16_t x, uint16_t y){   // rata-rata selisih kanal, skala 0..255
  x = dpSwap(x); y = dpSwap(y);
  int r = ((x >> 11) - (y >> 11)) * 8, g = (((x >> 5) & 63) - ((y >> 5) & 63)) * 4, b = ((x & 31) - (y & 31)) * 8;
  return ((r < 0 ? -r : r) + (g < 0 ? -g : g) + (b < 0 ? -b : b)) / 3;
}
static inline bool dpBit(const uint8_t* m, size_t i){ return (m[i >> 3] >> (i & 7)) & 1; }
// Timpa area jam dgn piksel wallpaper yg termasuk objek. false = tidak dipakai (objek menutupi > 55% -> jam tak terbaca).
static inline bool dpApply(uint16_t* dst, const uint16_t* wp, const uint8_t* mask, int W, int H, int x, int y, int w, int h){
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  if (w <= 0 || h <= 0) return false;
  long n = 0;
  for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) n += dpBit(mask, (size_t)j * W + i);
  if (n * 100 > (long)w * h * 55) return false;
  for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) { size_t k = (size_t)j * W + i; if (dpBit(mask, k)) dst[k] = wp[k]; }
  return true;
}
'''

LOADER = r'''// DEPTH_FX_V1: /wallpaper1.depth.png (potret), /wallpaper2.depth.png (lanskap) atau /wallpaper.depth.png = objek dgn latar transparan,
// ukuran PERSIS layar. FFat diutamakan (tidak memakai penyimpanan Luckfox). Tidak cocok dgn wallpaper aktif -> diabaikan.
#include "depth_core.h"
static uint8_t* wpDepthMask = nullptr;
static void wpDepthLoad(){
  if(wpDepthMask){ heap_caps_free(wpDepthMask); wpDepthMask = nullptr; }
  if(!wallpaperReady || wallpaperImg.width()!=SCR_W || wallpaperImg.height()!=SCR_H || wallpaperImg.getColorDepth()!=16) return;
  const char* names[2] = { (SCR_W>=SCR_H) ? "/wallpaper2.depth.png" : "/wallpaper1.depth.png", "/wallpaper.depth.png" };
  File f;
  for(int i=0;i<2 && !f;i++){
    if(ffatReady && FFat.exists(names[i])) f = FFat.open(names[i], FILE_READ);
    else if(sdReady && SD_MMC.exists(names[i])) f = SD_MMC.open(names[i], FILE_READ);
  }
  if(!f) return;
  const size_t n = f.size();
  uint8_t* png = (n>=24 && n<=1024*1024) ? (uint8_t*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM) : nullptr;
  bool ok = png && f.read(png, n)==n;
  f.close();
  if(ok){   // ukuran dari IHDR
    const uint32_t w = ((uint32_t)png[18]<<8)|png[19], h = ((uint32_t)png[22]<<8)|png[23];
    ok = png[1]=='P' && png[2]=='N' && png[3]=='G' && w==(uint32_t)SCR_W && h==(uint32_t)SCR_H;
    if(!ok) Serial.printf("DEPTH: ukuran PNG %ux%u, harus %dx%d\n", (unsigned)w, (unsigned)h, SCR_W, SCR_H);
  }
  if(ok){
    LGFX_Sprite k(&display), p(&display);
    k.setPsram(true); p.setPsram(true); k.setColorDepth(16); p.setColorDepth(16);
    if(k.createSprite(SCR_W,SCR_H) && p.createSprite(SCR_W,SCR_H)){
      k.fillSprite(0x0000); p.fillSprite(0xFFFF);
      k.drawPng(png, (uint32_t)n, 0, 0); p.drawPng(png, (uint32_t)n, 0, 0);
      const size_t px = (size_t)SCR_W*SCR_H;
      const uint16_t *a=(const uint16_t*)k.getBuffer(), *b=(const uint16_t*)p.getBuffer(), *wp=(const uint16_t*)wallpaperImg.getBuffer();
      uint8_t* m = (uint8_t*)heap_caps_calloc((px+7)/8, 1, MALLOC_CAP_SPIRAM);
      if(m){
        uint32_t cnt=0, sum=0;
        for(size_t i=0;i<px;i++) if(dpOpaque(a[i],b[i])){ m[i>>3] |= (uint8_t)(1<<(i&7)); cnt++; sum += dpDiff(a[i], wp[i]); }
        if(cnt && sum/cnt < 30) wpDepthMask = m;
        else { heap_caps_free(m); Serial.println("DEPTH: potongan tidak cocok dgn wallpaper -> diabaikan"); }
      }
    }
    k.deleteSprite(); p.deleteSprite();
  }
  if(png) heap_caps_free(png);
}
static void wpDepthApply(LGFX_Sprite& s,int x,int y,int w,int h){
  if(!wpDepthMask || !wallpaperReady || s.width()!=SCR_W || s.height()!=SCR_H || s.getColorDepth()!=16) return;
  dpApply((uint16_t*)s.getBuffer(), (const uint16_t*)wallpaperImg.getBuffer(), wpDepthMask, SCR_W, SCR_H, x, y, w, h);
}

bool loadWallpaper(){
  bool ok=loadWallpaperImpl();
  wpDepthLoad();'''

sub("bool loadWallpaper(){\n  bool ok=loadWallpaperImpl();", LOADER)
sub("void drawLockScreen(LGFX_Sprite& s){\n  struct tm t;",
    "static void wpDepthApply(LGFX_Sprite& s,int x,int y,int w,int h);   // DEPTH_FX_V1\nvoid drawLockScreen(LGFX_Sprite& s){\n  struct tm t;")
sub("s.setTextColor(fg); s.setCursor(tx,ty); s.print(tb);\n\n  // gembok + tanggal DI ATAS jam",
    "s.setTextColor(fg); s.setCursor(tx,ty); s.print(tb);\n  wpDepthApply(s, tx-2, ty, tw+8, fh+5);   // DEPTH_FX_V1: objek di depan jam\n\n  // gembok + tanggal DI ATAS jam")
# upload: PNG kedalaman masuk FFat dan langsung aktif
sub('(webServer.arg("fs") == "ffat" || (!sdReady && isWallpaperPath(filename)))',
    '(webServer.arg("fs") == "ffat" || filename.endsWith(".depth.png") || (!sdReady && isWallpaperPath(filename)))')
sub("      loadWallpaper();\n    }\n    needRedrawNow();\n  }\n}\n\nvoid handleWebDelete",
    '      loadWallpaper();\n    } else if (fn.endsWith(".depth.png")) loadWallpaper();   // DEPTH_FX_V1\n    needRedrawNow();\n  }\n}\n\nvoid handleWebDelete')

HDR.write_text(CORE, encoding="utf-8")
INO.write_text(src, encoding="utf-8", errors="surrogateescape")
print("OK: DEPTH_FX_V1 terpasang.")
