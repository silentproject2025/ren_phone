#!/usr/bin/env python3
# apply_icon_style_patch.py -- ICONSTYLE_V1  (target: firmware/phone/phone.ino)
# Opsi "Gaya Ikon" di Setting > Tampilan: Warna (bawaan) / Hitam / Putih.
#  - Warna : latar ikon app berwarna-warni seperti sekarang (tidak berubah).
#  - Hitam : semua latar ikon app jadi hitam, glyph otomatis putih.
#  - Putih : semua latar ikon app jadi putih, glyph otomatis gelap.
# Berlaku di Home, dock, App Switcher, notifikasi -- semua yang lewat drawAppIcon().
# Hanya ikon yang punya mask Phosphor (icons_data.h) yang diubah; glyph feedback Dynamic Island
# ('!' 'W' 'T' 'Y' 'L' 'I') tetap berwarna supaya status merah/hijau tidak hilang.
# Disimpan di NVS "ui"/"icst" (0=Warna, 1=Hitam, 2=Putih), langsung berlaku tanpa restart.
# Jalankan dari ROOT repo:  python3 apply_icon_style_patch.py   (--check = cek anchor saja)
import os, sys
M = "ICONSTYLE_V1"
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
if M in s: print("sudah terpasang"); sys.exit(0)

# 1) enum baris Setting
s = sub(s, "SR_WALL /* THEME_BUILTIN_V1 */ };",
        "SR_WALL /* THEME_BUILTIN_V1 */, SR_ICST /* ICONSTYLE_V1 */ };", "enum SR_")

# 2) kata kunci pencarian Setting
s = sub(s, '    case SR_WALL:     return "wallpaper latar belakang tema theme picsum unsplash foto gambar";   // THEME_BUILTIN_V1\n',
        '    case SR_WALL:     return "wallpaper latar belakang tema theme picsum unsplash foto gambar";   // THEME_BUILTIN_V1\n'
        '    case SR_ICST:     return "gaya ikon icon style warna hitam putih color black white latar aplikasi";   // ICONSTYLE_V1\n',
        "settKeys")

# 3) baris di halaman Tampilan
s = sub(s, "SADD(SR_WALL,34);", "SADD(SR_WALL,34); SADD(SR_ICST,38);   /* ICONSTYLE_V1 */", "SADD tampilan")

# 4) chip ikon
s = sub(s, "case SR_HOMEEDIT: case SR_SPI: case SR_WALL:\n",
        "case SR_HOMEEDIT: case SR_SPI: case SR_WALL: case SR_ICST:\n", "settHasChip")
s = sub(s, "    case SR_WALL:     col=CHIP_PINK;   break;   // THEME_BUILTIN_V1\n",
        "    case SR_WALL:     col=CHIP_PINK;   break;   // THEME_BUILTIN_V1\n"
        "    case SR_ICST:     col=CHIP_ORANGE; break;   // ICONSTYLE_V1\n", "chip warna")
s = sub(s, "    case SR_WALL:      // THEME_BUILTIN_V1: bingkai foto + gunung + matahari\n",
        "    case SR_ICST:      // ICONSTYLE_V1: squircle setengah isi\n"
        "      nyxAaRRRing(s, cx-7,cy-7,14,14,4,W); s.fillRect(cx,cy-6,6,12,W);\n"
        "      break;\n"
        "    case SR_WALL:      // THEME_BUILTIN_V1: bingkai foto + gunung + matahari\n", "chip glyph")

# 5) gambar baris (pil 3 pilihan, gaya sama dgn Scroll Hardware)
s = sub(s, "\n      case SR_WALL:   // THEME_BUILTIN_V1\n",
        "\n      case SR_ICST: {   // ICONSTYLE_V1: pil 3 pilihan Warna / Hitam / Putih\n"
        "        int m=iconStyleGet();\n"
        "        settPrintFit(s,xl,ty-4,\"Gaya Ikon\",xr-150-8-xl,T().text);\n"
        "        settPrintFit(s,xl,ty+6,iconStyleText(m),xr-150-8-xl,T().subtext);\n"
        "        int sw=150, sx=xr-sw, sy=ry+(rh-22)/2, segW=sw/3;\n"
        "        nyxAaRR(s, sx,sy,sw,22,11,T().surface2);\n"
        "        nyxAaRR(s, sx+2+m*segW,sy+2,segW-4,18,9,T().accent);\n"
        "        const char* il[3]={\"Warna\",\"Hitam\",\"Putih\"};\n"
        "        for(int k=0;k<3;k++){\n"
        "          s.setTextColor(k==m?(uint16_t)0xFFFF:T().subtext);\n"
        "          s.setCursor(sx+k*segW+segW/2-s.textWidth(il[k])/2,sy+7); s.print(il[k]);\n"
        "        }\n"
        "        } break;\n"
        "      case SR_WALL:   // THEME_BUILTIN_V1\n", "draw row")

# 6) sentuhan
s = sub(s, "\n    case SR_WALL:   // THEME_BUILTIN_V1\n",
        "\n    case SR_ICST: {   // ICONSTYLE_V1\n"
        "      int sw=150, sx=xr-sw;\n"
        "      if(x>=sx && x<=sx+sw){\n"
        "        int m=(x-sx)*3/sw; if(m<0) m=0; if(m>2) m=2;\n"
        "        if(m!=iconStyleGet()){\n"
        "          if(iconStyleSet(m)){\n"
        "            homeCacheValid=false; homeBandReady=false; ccCacheValid=false; ccBgValid=false;   // gambar ulang semua ikon\n"
        "            char tb[40]; snprintf(tb,sizeof(tb),\"Gaya ikon: %s\",iconStyleText(m)); showToast(tb);\n"
        "          } else showToast(RPTR(\"Gagal simpan\"));\n"
        "          needRedraw=true;\n"
        "        }\n"
        "      }\n"
        "      } break;\n"
        "    case SR_WALL:   // THEME_BUILTIN_V1\n", "touch row")

# 7) logika inti: NVS + override warna di drawAppIcon
OLD = ("void drawAppIcon(LGFX_Sprite& s, char sym, int cx, int cy, int r, uint16_t bgCircle){\n"
       "  modernIconBase(s,cx,cy,r,bgCircle); // UI-MODERN: squircle (dulu s.fillCircle)\n")
NEW = ('''// ICONSTYLE_V1: gaya latar ikon app. 0=Warna (bawaan), 1=Hitam, 2=Putih. NVS "ui"/"icst".
static int iconStyleV = -1;
const char* iconStyleText(int m){ return m == 1 ? "Latar hitam" : (m == 2 ? "Latar putih" : "Berwarna-warni"); }
int iconStyleGet(){
  if(iconStyleV < 0){
    Preferences p; p.begin("ui", true);
    int v = p.getInt("icst", 0);
    p.end();
    if(v < 0 || v > 2) v = 0;
    iconStyleV = v;
  }
  return iconStyleV;
}
bool iconStyleSet(int v){
  if(v < 0 || v > 2) return false;
  Preferences p;
  if(!p.begin("ui", false)) return false;
  size_t w = p.putInt("icst", v);
  int back = p.getInt("icst", -1);
  p.end();
  bool ok = (w > 0 && back == v);
  if(ok) iconStyleV = v;
  return ok;
}
// true kalau simbol ini punya mask Phosphor (= ikon app). Glyph feedback/Dynamic Island tidak punya -> tetap berwarna.
static bool nyxIconHas(char sym){
  for(int i=0;i<NYX_ICON_COUNT;i++) if(nyxIconTbl[i].sym==sym) return true;
  return false;
}
''' + OLD +
'  { int st = iconStyleGet();   // ICONSTYLE_V1: paksa latar hitam / putih; glyph ikut otomatis lewat appIconInk()\n'
'    if(st != 0 && nyxIconHas(sym)) bgCircle = (st == 1) ? (uint16_t)0x1082 : (uint16_t)0xF7BE; }\n'
'  modernIconBase(s,cx,cy,r,bgCircle); // UI-MODERN: squircle (dulu s.fillCircle)\n')
s = sub(s, OLD, NEW, "drawAppIcon")

if CHECK: print("anchor OK"); sys.exit(0)
wr(P, s)
print("OK: phone.ino dipatch (%s). Setting > Tampilan > Gaya Ikon: Warna / Hitam / Putih." % M)
