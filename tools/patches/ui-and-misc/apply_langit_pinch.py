#!/usr/bin/env python3
# apply_langit_pinch.py -- LANGIT_PINCH_V1
# Jalankan dari root repo:  python3 apply_langit_pinch.py   (--check = cek anchor saja)
# Langit Malam: zoom (ubah FOV) dengan cubit 2 jari di tampilan Arah dan Geser.
#   - jari menjauh = zoom in (FOV mengecil), jari mendekat = zoom out, batas 15..110 derajat (sama seperti tombol +/-)
#   - tombol zoom +/- tetap ada; tampilan Peta (lingkaran seluruh langit) tidak punya zoom, jadi tidak terpengaruh
#   - selama dan sesudah cubit, geser 1 jari diabaikan sampai jari diangkat (tidak ada lompatan arah / ketukan nyasar)
#   - butuh RP_MULTITOUCH=1 (sudah default di build ST7796 / FT6236); di build lain patch ini tidak berefek
# File: firmware/phone/langit_renphone.ino, firmware/phone/phone.ino, CHANGELOG.md
import os, sys
CHECK = "--check" in sys.argv
L = os.path.join("firmware", "phone", "langit_renphone.ino")
P = os.path.join("firmware", "phone", "phone.ino")
C = "CHANGELOG.md"
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
for p in (L, P, C):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
l, p, c = rd(L), rd(P), rd(C)
if "LANGIT_PINCH_V1" in l or "LANGIT_PINCH_V1" in p: print("sudah terpasang"); sys.exit(0)

# ---- 1) langit_renphone.ino: simpan posisi jari 1 + handler jari 2
l = sub(l,
"void lngTouch(int x, int y, bool held, bool isNew) {\n",
"void lngTouch(int x, int y, bool held, bool isNew) {\n"
"  lngP0x = x; lngP0y = y;                                                  // LANGIT_PINCH_V1: posisi jari pertama, dipakai handler jari kedua\n",
"lngTouch awal")
l = sub(l,
"  if (lngDown && !lngMoved) lngTap(lngX0, lngY0);\n  lngDown = false;\n}\n",
"  if (lngDown && !lngMoved) lngTap(lngX0, lngY0);\n  lngDown = false; lngPinch = false;                                       // LANGIT_PINCH_V1\n}\n",
"lngTouch lepas")
l = sub(l,
"// dipanggil tiap putaran loop dari featuresLoopPoll()\n",
"""// LANGIT_PINCH_V1: cubit 2 jari = zoom (FOV). Jari kedua dikirim phone.ino tiap loop (juga saat tidak menyentuh).
// Jari menjauh -> FOV mengecil (zoom in). Hanya tampilan Arah/Geser (Peta tidak memakai FOV) dan hanya saat tidak ada kartu input.
void lngTouch2(int x2, int y2, bool held2, bool new2) {
  if (curScreen() != SCR_LANGIT) { lngPinch = false; return; }
  bool okCard = (lngCard == LNG_CARD_NONE || lngCard == LNG_CARD_OBJ || lngCard == LNG_CARD_TON);
  if (lngMode == LNG_M_MAP || !okCard || !lngDown || (!held2 && !new2)) { lngPinch = false; return; }
  float dx = (float)(x2 - lngP0x), dy = (float)(y2 - lngP0y);
  float d = sqrtf(dx * dx + dy * dy); if (d < 1.0f) d = 1.0f;
  if (!lngPinch) {                                                         // awal cubit: simpan jarak & FOV awal, batalkan geser/ketuk jari pertama
    lngPinch = true; lngPinchD0 = d; lngPinchFov0 = lngFov;
    lngMoved = true; lngDragOk = false;
    return;
  }
  float f = lngPinchFov0 * lngPinchD0 / d;
  if (f < 15.0f) f = 15.0f;
  if (f > 110.0f) f = 110.0f;
  if (fabsf(f - lngFov) > 0.25f) { lngFov = f; needRedraw = true; }
}

// dipanggil tiap putaran loop dari featuresLoopPoll()
""", "sebelum lngPoll")
l = sub(l,
"static bool     lngDown = false, lngMoved = false, lngDragOk = false;\n",
"static bool     lngDown = false, lngMoved = false, lngDragOk = false;\n"
"static int      lngP0x = 0, lngP0y = 0;                                // LANGIT_PINCH_V1: posisi jari pertama\n"
"static bool     lngPinch = false;                                      // LANGIT_PINCH_V1: sedang cubit 2 jari\n"
"static float    lngPinchD0 = 1, lngPinchFov0 = 65;                     // LANGIT_PINCH_V1: jarak & FOV saat cubit mulai\n",
"deklarasi statis")

# ---- 2) phone.ino: prototype + kirim jari kedua ke Langit
p = sub(p,
"void lngTouch(int,int,bool,bool); void lngPoll();",
"void lngTouch(int,int,bool,bool); void lngTouch2(int,int,bool,bool); void lngPoll();",
"prototype")
p = sub(p,
"else if(curScreen()==SCR_INF){ if(new2) infTouch2(x2,y2,false,true); else if(held2) infTouch2(x2,y2,true,false); }",
"else if(curScreen()==SCR_INF){ if(new2) infTouch2(x2,y2,false,true); else if(held2) infTouch2(x2,y2,true,false); }\n"
"        else if(curScreen()==SCR_LANGIT) lngTouch2(x2,y2,held2,new2);   // LANGIT_PINCH_V1: cubit 2 jari = zoom\n",
"dispatch jari kedua")

# ---- 3) CHANGELOG
c = sub(c, "## Unreleased\n",
"## Unreleased\n- New: *Langit Malam* zooms with a two-finger pinch (LANGIT_PINCH_V1). In the Aim and Pan views, spreading two fingers zooms in and pinching them together zooms out (field of view 15 to 110 degrees, same limits as the +/- buttons, which stay). One-finger drag is ignored during and after a pinch until the fingers are lifted, so the view does not jump. The all-sky Map view has no zoom and is unchanged. Needs a multi-touch panel (`RP_MULTITOUCH`, on by default for ST7796/FT6236). Not yet compiled or tested on a device. Script: `tools/patches/ui-and-misc/apply_langit_pinch.py`\n",
"changelog")

if CHECK: print("anchor OK"); sys.exit(0)
wr(L, l); wr(P, p); wr(C, c)
print("OK: LANGIT_PINCH_V1 terpasang (langit_renphone.ino, phone.ino, CHANGELOG.md)")
