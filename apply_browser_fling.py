#!/usr/bin/env python3
# BRW_FLING_V1: sentuh saat halaman meluncur lalu geser -> langsung lanjut menggulir.
# Pasang SESUDAH apply_browser_baca.py.
import sys
APP = "firmware/phone/browser_renphone.ino"
PH  = "firmware/phone/phone.ino"
F = {p: open(p, encoding="utf-8").read() for p in (APP, PH)}
if "BRW_FLING_V1" in F[PH]: sys.exit("sudah terpasang")
if "BRW_BACA_V1" not in F[APP]: sys.exit("pasang apply_browser_baca.py dulu")

def rep(p, old, new):
    if F[p].count(old) != 1: sys.exit("gagal, tidak ada yang diubah: " + old[:90])
    F[p] = F[p].replace(old, new)

# posisi jari saat menangkap luncuran
rep(PH, "    static bool telan=false;\n", "    static bool telan=false;\n    static int tkx=0, tky=0;                     // BRW_FLING_V1\n    rpCatchDrag = rpCatchDrag && touched;\n")
rep(PH, """    if(telan){                       // sentuhan yang menghentikan luncuran tidak dianggap ketukan
      if(!touched) telan=false;
      touched=false; newT=false; tx=0; ty=0;
    } else if(on){""", """    if(telan){                       // sentuhan yang menghentikan luncuran tidak dianggap ketukan
      if(touched && c==SCR_BROWSER && c==sc && (abs(tx-tkx)>=4 || abs(ty-tky)>=4)){   // BRW_FLING_V1: jari bergeser = gulir baru
        telan=false; rpCatchDrag=true; newT=true;
        x0=lx=tx; y0=ly=ty;
      } else {
        if(!touched) telan=false;
        touched=false; newT=false; tx=0; ty=0;
      }
    } else if(on){""")
rep(PH, """        on=false; telan=touched;
""", """        on=false; telan=touched; tkx=tx; tky=ty;   // BRW_FLING_V1
""")
s = F[PH]
i = s.index("{   // LIST_FLING_V1")
i = s.rfind("\n", 0, i) + 1
j = s.find("void loop()")
if j < 0 or j > i: sys.exit("gagal, loop() tidak ketemu")
F[PH] = s[:j] + "bool rpCatchDrag=false;   // BRW_FLING_V1: geseran yang menangkap luncuran bukan ketukan\n" + s[j:]

rep(APP, "brwDrag = true; brwMoved = false;", "brwDrag = true; brwMoved = rpCatchDrag;")
rep(APP, "static bool    brwMoved = false;\n", "static bool    brwMoved = false;\nextern bool    rpCatchDrag;                          // BRW_FLING_V1 (phone.ino)\n")
for p, t in F.items():
    open(p, "w", encoding="utf-8").write(t); print("OK:", p)
