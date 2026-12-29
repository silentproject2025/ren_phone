#!/usr/bin/env python3
"""MUS_SCROLL_V1: redraw kartu musik ditunda selagi Home di-scroll. Jalankan dari akar repo."""
import pathlib, sys

p = pathlib.Path("firmware/phone/musicbt_renphone.ino")
s = p.read_text(encoding="utf-8")
if "MUS_SCROLL_V1" in s:
    sys.exit("Sudah terpasang.")
old = "musLoaded && !musPaused && now - lastWidgetMs >= 1000) {"
new = ("musLoaded && !musPaused && now - lastWidgetMs >= 1000\n"
       "        // MUS_SCROLL_V1: frame penuh di tengah scroll membuang cache Home -> tersendat\n"
       "        && !(curScreen() == SCR_HOME && !locked && (wasTouched || homeScrollSpringing || fabsf(homeScrollVel) >= 0.04f))) {")
if s.count(old) != 1:
    sys.exit("Batal, pola tidak cocok.")
p.write_text(s.replace(old, new), encoding="utf-8")
print("OK", p)
