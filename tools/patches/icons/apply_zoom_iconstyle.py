#!/usr/bin/env python3
# apply_zoom_iconstyle.py -- ICONZOOM_V1  (target: firmware/phone/phone.ino, CHANGELOG.md)
# Gaya ikon "Latar hitam" / "Latar putih": balok zoom buka/tutup app ikut hitam/putih, bukan warna asli app.
# Aturannya disalin persis dari drawAppIcon(): hanya ikon yang punya mask (nyxIconHas) yang dipaksa hitam/putih.
# Dipakai di 4 tempat: ikon grid Home, ikon dock, kartu app switcher, dan buka dari jalur lain (notif/suara/dll).
# Jalankan dari root repo:  python3 apply_zoom_iconstyle.py
import os, sys
PH = os.path.join("firmware", "phone", "phone.ino")
CL = "CHANGELOG.md"
for p in (PH, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
s = open(PH, encoding="utf-8", newline="").read()
cl = open(CL, encoding="utf-8", newline="").read()
if "ICONZOOM_V1" in s: print("sudah terpasang"); sys.exit(0)
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n"); cl = cl.replace("\r\n", "\n")
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

s = sub(s, "void navZoomFallbackArm(Screen s);",
           "void navZoomFallbackArm(Screen s);\nuint16_t zoomIconCol(int ai);   // ICONZOOM_V1: warna balok zoom = warna latar ikon (ikut Gaya Ikon)", "prototype")

s = sub(s, "void navZoomFallbackArm(Screen s){\n",
"uint16_t zoomIconCol(int ai){   // ICONZOOM_V1: sama dgn aturan di drawAppIcon()\n"
"  if(ai < 0) return T().surface2;\n"
"  uint16_t c = apps[ai].color;\n"
"  int st = iconStyleGet();\n"
"  if(st != 0 && nyxIconHas(apps[ai].sym)) c = (st == 1) ? (uint16_t)0x1082 : (uint16_t)0xF7BE;\n"
"  return c;\n"
"}\n"
"void navZoomFallbackArm(Screen s){\n", "definisi")

s = sub(s, "uint16_t col = (ai>=0) ? apps[ai].color : T().surface2;\n  int ox,oy,ow,oh,orad;\n  navZoomAppOrigin(",
           "uint16_t col = (ai>=0) ? zoomIconCol(ai) : T().surface2;\n  int ox,oy,ow,oh,orad;\n  navZoomAppOrigin(", "fallback")
s = sub(s, "navZoomArm(ox,oy,ow,oh,orad,apps[idx].color);", "navZoomArm(ox,oy,ow,oh,orad,zoomIconCol(idx));", "grid")
s = sub(s, "(r*11)/20,apps[dockIdx[i]].color)", "(r*11)/20,zoomIconCol(dockIdx[i]))", "dock")
s = sub(s, "navZoomArm(cbx,cby,swCardW(),swCardH(),14,apps[ai].color);", "navZoomArm(cbx,cby,swCardW(),swCardH(),14,zoomIconCol(ai));", "switcher")

m = "## Unreleased\n"
if m not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(m, m + "- Fixed: with the icon style set to black or white background, the open/close zoom block still used the app's own colour (ICONZOOM_V1). It now follows the icon style, using the same rule as the icon drawing. Not yet compiled or tested on a device. Script: `apply_zoom_iconstyle.py`\n", 1)
open(PH, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
open(CL, "w", encoding="utf-8", newline="").write(cl.replace("\n", nl))
print("OK: ICONZOOM_V1 terpasang")
