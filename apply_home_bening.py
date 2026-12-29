#!/usr/bin/env python3
"""HOME_BENING_V1: kartu Home diam = sama beningnya dengan saat discroll. Jalankan dari akar repo."""
import pathlib, sys

p = pathlib.Path("firmware/phone/phone.ino")
s = p.read_text(encoding="utf-8")
if "HOME_BENING_V1" in s:
    sys.exit("Sudah terpasang.")

FUNC = """// HOME_BENING_V1: timpa area konten dengan cache scroll, supaya tampilan diam = tampilan scroll
static bool homeBeningApply(){
#if RP_HOME_CACHE
  if(!wallpaperReady || currentOrient!=ORIENT_PORTRAIT || curScreen()!=SCR_HOME || hwsIsActive() || !homeCacheUsable()) return false;
  if(canvas.width()!=SCR_W || canvas.getColorDepth()!=16 || !wallpaperImg.getBuffer()
     || wallpaperImg.width()!=SCR_W || wallpaperImg.height()!=SCR_H) return false;
  if(!homeCacheBuild()) return false;
  homeCacheValid=true;
  const int top=homeGridClipTop();
  canvas.setClipRect(0,top,SCR_W,(homeDockY()-4)-top);
  homeCacheBlit(homeScrollY);
  canvas.clearClipRect();
  return true;
#else
  return false;
#endif
}

"""
EDITS = [
    ("void loop()", FUNC + "void loop()"),
    ("{ unsigned long dbgT0=micros(); renderCurrentFrame(); push();   // DI_STRIP_DBG",
     "{ unsigned long dbgT0=micros(); renderCurrentFrame();\n"
     "          const bool bening = plainNow && homeBeningApply();   // HOME_BENING_V1\n"
     "          homeCacheValid = bening;\n"
     "          push();   // DI_STRIP_DBG"),
    ("        homeCacheValid=false;   // HOME_CACHE_V1: frame penuh = ada yg berubah -> cache dibangun ulang saat scroll berikutnya\n", ""),
    ("  if(homeCacheValid) Serial.printf(\"[home] cache wallpaper siap",
     "  // HOME_BENING_V1: sesudah animasi masuk, gambar ulang sekali supaya langsung bening\n"
     "  if(homeCacheValid && canvas.width()==SCR_W && canvas.getColorDepth()==16\n"
     "     && wallpaperImg.width()==SCR_W && wallpaperImg.height()==SCR_H) needRedraw=true;\n"
     "  if(homeCacheValid) Serial.printf(\"[home] cache wallpaper siap"),
]
for old, new in EDITS:
    n = sum(1 for l in s.split("\n") if l.startswith(old)) if old == "void loop()" else s.count(old)
    if n != 1:
        sys.exit(f"Batal, pola ketemu {n}x: {old[:50]!r}")
    if old == "void loop()":
        s = s.replace("\n" + old, "\n" + new, 1)
    else:
        s = s.replace(old, new)
p.write_text(s, encoding="utf-8")
print("OK", p)
