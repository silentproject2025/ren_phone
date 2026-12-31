#!/usr/bin/env python3
"""SCROLL_TEKS_V1: judul berjalan mulus (Musik + Control Center LVGL). Jalankan dari akar repo."""
import pathlib, sys

MUS = pathlib.Path("firmware/phone/musicbt_renphone.ino")
CC = pathlib.Path("firmware/phone/lvcc.h")
src = {p: p.read_text(encoding="utf-8") for p in (MUS, CC)}
if any("SCROLL_TEKS_V1" in s for s in src.values()):
    sys.exit("Sudah terpasang.")

def rep(p, old, new):
    if src[p].count(old) != 1:
        sys.exit(f"Batal, pola tidak cocok di {p}: {old[:50]}")
    src[p] = src[p].replace(old, new)

# 1) Musik: tandai kalau judul sedang berjalan
rep(MUS, "// dipanggil TERUS dari loop() utama (murah kalau app belum pernah dibuka)",
    "static bool waScrolling = false;   // SCROLL_TEKS_V1\n// dipanggil TERUS dari loop() utama (murah kalau app belum pernah dibuka)")
rep(MUS, "  s.setClipRect(x, y - 1, w, sz * 8 + 2);\n  if (tw <= w)",
    "  s.setClipRect(x, y - 1, w, sz * 8 + 2);\n  waScrolling = tw > w;   // SCROLL_TEKS_V1\n  if (tw <= w)")
# 2) halaman utama: 100 ms -> 28 ms (1 px per frame) hanya selagi judul berjalan
rep(MUS, "if (musPage == 0)      iv = 100;",
    "if (musPage == 0)      iv = waScrolling ? 28 : 100;   // SCROLL_TEKS_V1")
rep(MUS, "if (onScr && now - lastRd >= iv) { lastRd = now; needRedraw = true; }",
    "if (onScr && now - lastRd >= iv) { lastRd = now; needRedraw = true; waScrolling = false; }")
# 3) Control Center LVGL: judul lagu dipotong '...' -> berjalan melingkar
rep(CC, 'ccMt=ccText(m,"",14,10,mw-28,LV_TEXT_ALIGN_LEFT);',
    'ccMt=ccText(m,"",14,10,mw-28,LV_TEXT_ALIGN_LEFT);\n  lv_label_set_long_mode(ccMt,LV_LABEL_LONG_SCROLL_CIRCULAR);   // SCROLL_TEKS_V1')

for p, s in src.items():
    p.write_text(s, encoding="utf-8")
    print("OK", p)
