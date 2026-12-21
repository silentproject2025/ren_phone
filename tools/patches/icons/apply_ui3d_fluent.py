#!/usr/bin/env python3
# apply_ui3d_fluent.py -- UI3D_V1  (target: firmware/phone/phone.ino + theme_renphone.ino)
# "Full Fluent": ikon 3D berwarna (Fluent Emoji 3D) jadi gaya bawaan, menggantikan Phosphor monokrom.
#  1) Ikon app di Home / dock / switcher: 3D SELALU menang atas Icon Pack unduhan (dulu pack menimpa 3D -> ikon jadi monokrom).
#  2) Tombol Control Center: ikon 3D. Tombol OFF diredupkan (alpha 55%), ON penuh -> status tetap terbaca.
#  3) Chip di Setting: glyph 3D di atas chip berwarna.
#  4) Baris bawaan di Theme > Icons diberi nama "Fluent 3D" (bukan "Phosphor").
# Status bar tetap glyph monokrom (ukuran ~12 px + warna dipakai utk status). Simbol tanpa 3D tetap jatuh ke pack / Phosphor.
# Butuh firmware/phone/icons_ui3d.h (dihasilkan tools/gen_ui3d.py, ikut dalam paket ini).
# Jalankan dari ROOT repo:  python3 tools/patches/icons/apply_ui3d_fluent.py   (--check = cek anchor saja)
import os, sys
M = "UI3D_V1"
P = os.path.join("firmware", "phone", "phone.ino")
T = os.path.join("firmware", "phone", "theme_renphone.ino")
H = os.path.join("firmware", "phone", "icons_ui3d.h")
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

for f in (P, T):
    if not os.path.exists(f): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % f)
if not os.path.exists(H): sys.exit("GAGAL: %s tidak ada. Jalankan: python3 tools/gen_ui3d.py" % H)
s = rd(P)
if M in s: print("sudah terpasang"); sys.exit(0)

# 1) include data ikon UI 3D
s = sub(s, '#include "icons_data.h"   // NYX_ICONS_V1: mask ikon Phosphor (dihasilkan tools/gen_icons.py)\n',
        '#include "icons_data.h"   // NYX_ICONS_V1: mask ikon Phosphor (dihasilkan tools/gen_icons.py)\n'
        '#include "icons_ui3d.h"   // UI3D_V1: ikon Fluent 3D utk Control Center + chip Setting (tools/gen_ui3d.py)\n', "include icons_data")

# 2) ic3dDraw dipecah: ic3dDrawPIA (palet/indeks/alpha) + pembungkus ic3dDraw(k); tambah pengali redup
s = sub(s, "static void ic3dDraw(LGFX_Sprite& s, int k, int cx, int cy, int r){\n"
           "  const uint16_t* pal = ic3dTbl[k].p; const uint8_t* ix = ic3dTbl[k].i; const uint8_t* al = ic3dTbl[k].a;\n",
        "static uint8_t ic3dDimPct = 100;   // UI3D_V1: 100 = normal; <100 = ikon diredupkan (tombol OFF)\n"
        "static void ic3dDrawPIA(LGFX_Sprite& s, const uint16_t* pal, const uint8_t* ix, const uint8_t* al, int cx, int cy, int r);\n"
        "static void ic3dDraw(LGFX_Sprite& s, int k, int cx, int cy, int r){ ic3dDrawPIA(s, ic3dTbl[k].p, ic3dTbl[k].i, ic3dTbl[k].a, cx, cy, r); }\n"
        "static void ic3dDrawPIA(LGFX_Sprite& s, const uint16_t* pal, const uint8_t* ix, const uint8_t* al, int cx, int cy, int r){\n", "ic3dDraw")
s = sub(s, "      uint32_t a = (sa*255u)/(15u*n*n);\n      if(a >= 246) s.drawPixel(px, py, c);\n",
        "      uint32_t a = (sa*255u)/(15u*n*n);\n"
        "      if(ic3dDimPct < 100) a = (a*ic3dDimPct)/100;   // UI3D_V1\n"
        "      if(a >= 246) s.drawPixel(px, py, c);\n", "alpha ic3d")

# 3) ui3dDraw (cari kode UIC_* di tabel ui3dTbl) + 3D menang atas Icon Pack utk ikon app
s = sub(s, "void drawAppIcon(LGFX_Sprite& s, char sym, int cx, int cy, int r, uint16_t bgCircle){\n",
        "// UI3D_V1: gambar ikon UI 3D utk kode UIC_*. false = tak ada ikon 3D utk kode itu (pemanggil jatuh ke pack/Phosphor).\n"
        "static bool ui3dDraw(LGFX_Sprite& s, int us, int cx, int cy, int r, int dimPct){\n"
        "  for(int k=0;k<UI3D_COUNT;k++) if(ui3dTbl[k].code==(uint8_t)us){\n"
        "    ic3dDimPct = (uint8_t)dimPct;\n"
        "    ic3dDrawPIA(s, ui3dTbl[k].p, ui3dTbl[k].i, ui3dTbl[k].a, cx, cy, r);\n"
        "    ic3dDimPct = 100;\n"
        "    return true;\n"
        "  }\n"
        "  return false;\n"
        "}\n"
        "void drawAppIcon(LGFX_Sprite& s, char sym, int cx, int cy, int r, uint16_t bgCircle){\n", "drawAppIcon")
s = sub(s, "  { int k = icpLookup(sym) ? -1 : ic3dFind(sym);   // IC3D_V1: Icon Pack unduhan tetap menang\n",
        "  { int k = ic3dFind(sym);   // UI3D_V1: Fluent 3D SELALU menang atas Icon Pack (dulu: pack menimpa 3D -> monokrom)\n", "ic3dFind")

# 4) Control Center: forward declaration + hook (kondisi digabung supaya titik hijau BT tetap jalan)
s = sub(s, "void drawCCIcon(LGFX_Sprite& s, int idx, int cx, int cy, int r, bool active, uint16_t ic, uint16_t fillCol){\n",
        "static bool ui3dDraw(LGFX_Sprite& s, int us, int cx, int cy, int r, int dimPct);   // UI3D_V1 (definisi di dekat drawAppIcon)\n"
        "void drawCCIcon(LGFX_Sprite& s, int idx, int cx, int cy, int r, bool active, uint16_t ic, uint16_t fillCol){\n", "drawCCIcon")
s = sub(s, "    if(us>=0 && uiIconDraw(s, us, cx, cy, r*3/2, ic)){\n",
        "    if(us>=0 && (ui3dDraw(s, us, cx, cy, (r*23)/20, active ? 100 : 55) || uiIconDraw(s, us, cx, cy, r*3/2, ic))){   // UI3D_V1: ikon 3D, OFF diredupkan\n", "CC hook")

# 5) chip Setting
s = sub(s, "    if(us>=0 && uiIconDraw(s, us, cx, cy, 11, W)) return;\n",
        "    if(us>=0 && (ui3dDraw(s, us, cx, cy, 9, 100) || uiIconDraw(s, us, cx, cy, 11, W))) return;   // UI3D_V1\n", "chip hook")
if CHECK: print("OK (anchor phone.ino semua ketemu 1x)")
else: wr(P, s)

# 6) label baris bawaan di Theme > Icons
t = rd(T)
t = sub(t, 'thAscii(nm, isDef ? "Phosphor" : icpList[idx].name, sizeof(nm));',
        'thAscii(nm, isDef ? "Fluent 3D" : icpList[idx].name, sizeof(nm));   // UI3D_V1', "label tema")
if CHECK: print("OK (anchor theme_renphone.ino ketemu 1x)"); sys.exit(0)
wr(T, t)
D = os.path.join("docs", "third-party-icons.md")   # lisensi: Fluent Emoji MIT, (c) Microsoft Corporation
if os.path.exists(D):
    d = rd(D)
    if "Fluent Emoji" not in d:
        wr(D, d.rstrip("\n") + "\n\n## Fluent Emoji 3D (UI3D_V1)\n\nIkon app dan ikon Control Center / Setting memakai **Fluent Emoji 3D** (https://github.com/microsoft/fluentui-emoji),\n"
              "MIT License, Copyright (c) Microsoft Corporation. Hanya hasil render 48x48 yang disertakan (`icons_data.h`, `icons_ui3d.h`).\n")
print("UI3D_V1 terpasang. Build firmware seperti biasa (lihat docs/building.md).")
