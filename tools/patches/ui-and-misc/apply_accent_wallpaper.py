#!/usr/bin/env python3
# apply_accent_wallpaper.py -- ACCENT_WP_V1  (target: firmware/phone/phone.ino + tools/i18n_pairs.txt)
# Opsi baru di Setting > Tampilan: "Warna Aksen" = Tema (bawaan) | Wallpaper.
# Mode Wallpaper: warna aksen UI (tombol, slider, sorotan, ikon aksen) diambil dari warna dominan wallpaper aktif,
# dihitung ulang tiap wallpaper berubah (ganti file, ganti orientasi, dihapus). Wallpaper abu-abu / tidak ada -> aksen tema.
# Matematika warna ada di firmware/phone/accent_color.h (dites di PC: bash tests/accent/run.sh).
# Idempotent. Jalankan dari ROOT repo:  python3 tools/patches/ui-and-misc/apply_accent_wallpaper.py
import os, sys, subprocess
P = os.path.join("firmware", "phone", "phone.ino")
H = os.path.join("firmware", "phone", "accent_color.h")
PAIRS = os.path.join("tools", "i18n_pairs.txt")
if not (os.path.exists(P) and os.path.exists(H)):
    sys.exit("GAGAL: jalankan dari root repo (butuh %s dan %s)." % (P, H))
s = open(P, encoding="utf-8", newline="").read()
if "ACCENT_WP_V1" in s:
    print("sudah terpasang (ACCENT_WP_V1)"); sys.exit(0)
def rep(old, new, count=1):
    global s
    if s.count(old) != count: sys.exit("GAGAL: anchor ditemukan %d kali (harus %d):\n%s" % (s.count(old), count, old[:140]))
    s = s.replace(old, new, 1)

# 1) loadWallpaper() dibungkus: hasilnya selalu memicu hitung ulang aksen
rep("bool loadWallpaper(){\n  wallpaperReady=false;", "static bool loadWallpaperImpl(){   // ACCENT_WP_V1: dibungkus loadWallpaper() di bawah\n  wallpaperReady=false;")
BLOCK = r'''  wallpaperReady=true;
  needRedrawNow();
  return true;
}

// ACCENT_WP_V1: warna aksen dari wallpaper. NVS "ui"/"accwp": 0 = ikut tema (bawaan), 1 = dari wallpaper.
// themes[] ditimpa di tempat (T().accent dipakai ~150 tempat, jadi semuanya ikut); nilai asli disimpan di accBase.
#include "accent_color.h"
static int accModeV=-1;
int accentModeGet(){
  if(accModeV<0){
    Preferences p; p.begin("ui", true);
    int v=p.getInt("accwp", 0);
    p.end();
    accModeV=(v==1)?1:0;
  }
  return accModeV;
}
bool accentModeSet(int v){
  if(v<0 || v>1) return false;
  Preferences p;
  if(!p.begin("ui", false)) return false;
  size_t w=p.putInt("accwp", v);
  int back=p.getInt("accwp", -1);
  p.end();
  bool ok=(w>0 && back==v);
  if(ok) accModeV=v;
  return ok;
}
static uint16_t accBase[THEME_COUNT][2];
static bool accBaseOk=false;
static bool accActive=false;   // true selama themes[] sedang ditimpa aksen wallpaper
// ~560 titik merata di wallpaper (28 x 20); false kalau wallpaper tidak ada / hampir abu-abu
static bool accWallpaperHue(float& hue){
  if(!wallpaperReady) return false;
  int ww=wallpaperImg.width(), hh=wallpaperImg.height();
  if(ww<8 || hh<8) return false;
  AccHue a; accHueInit(a);
  const int NX=28, NY=20;
  for(int j=0;j<NY;j++) for(int i=0;i<NX;i++)
    accHueAdd(a,(uint16_t)wallpaperImg.readPixel((i*2+1)*ww/(NX*2),(j*2+1)*hh/(NY*2)));
  return accHueDominant(a,hue);
}
void accentRefresh(){
  if(!accBaseOk){
    for(int i=0;i<THEME_COUNT;i++){ accBase[i][0]=themes[i].accent; accBase[i][1]=themes[i].accent2; }
    accBaseOk=true;
  }
  float hue=0;
  bool use=(accentModeGet()==1) && accWallpaperHue(hue);
  if(!use && !accActive) return;   // tidak ada yang berubah: jangan gambar ulang cache apa pun
  accActive=use;
  for(int i=0;i<THEME_COUNT;i++){
    if(!use){ themes[i].accent=accBase[i][0]; themes[i].accent2=accBase[i][1]; continue; }
    bool light=(accLuma565(themes[i].bg)>150);
    themes[i].accent=accMake(hue,light,false);
    themes[i].accent2=accMake(hue,light,true);
  }
  initAppColors();
  homeCacheValid=false; homeBandReady=false; ccCacheValid=false; ccBgValid=false;
  needRedraw=true;
}
bool loadWallpaper(){
  bool ok=loadWallpaperImpl();
  accentRefresh();
  return ok;
}
'''
rep("  wallpaperReady=true;\n  needRedrawNow();\n  return true;\n}\n", BLOCK)

# 2) baris Setting: enum, batas baris, kata kunci pencarian, daftar halaman Tampilan, chip + warna chip + glyph
rep("SR_LOCKSCR /* LOCKCRED_V1 */ };", "SR_LOCKSCR /* LOCKCRED_V1 */, SR_ACCENT /* ACCENT_WP_V1 */ };")
rep("#define SETT_MAXROWS 44", "#define SETT_MAXROWS 48   // ACCENT_WP_V1: 44 -> 48 (satu baris baru)")
rep('    case SR_ICST:     return "gaya ikon icon style warna hitam putih color black white latar aplikasi";   // ICONSTYLE_V1\n',
    '    case SR_ICST:     return "gaya ikon icon style warna hitam putih color black white latar aplikasi";   // ICONSTYLE_V1\n'
    '    case SR_ACCENT:   return "aksen accent warna color wallpaper latar dominan tema theme";   // ACCENT_WP_V1\n')
rep("SADD(SR_THEME,52); SADD(SR_FONT,34);", "SADD(SR_THEME,52); SADD(SR_ACCENT,38); /* ACCENT_WP_V1 */ SADD(SR_FONT,34);")
rep("case SR_SPI: case SR_WALL: case SR_ICST:", "case SR_SPI: case SR_WALL: case SR_ICST: case SR_ACCENT:")
rep("    case SR_ICST:     col=CHIP_ORANGE; break;   // ICONSTYLE_V1\n",
    "    case SR_ICST:     col=CHIP_ORANGE; break;   // ICONSTYLE_V1\n    case SR_ACCENT:   col=CHIP_PURPLE; break;   // ACCENT_WP_V1\n")
rep("    case SR_WALL:      // THEME_BUILTIN_V1: bingkai foto + gunung + matahari\n",
    "    case SR_ACCENT:    // ACCENT_WP_V1: palet (cincin + tiga titik warna)\n"
    "      nyxAaCircleRing(s, cx,cy,8,W); nyxAaCircle(s, cx-3,cy-2,2,W); nyxAaCircle(s, cx+3,cy-2,2,W); nyxAaCircle(s, cx,cy+3,2,W);\n      break;\n"
    "    case SR_WALL:      // THEME_BUILTIN_V1: bingkai foto + gunung + matahari\n")

# 3) gambar baris (pil 2 pilihan) dan sentuhan
rep('      case SR_WALL:   // THEME_BUILTIN_V1\n        s.setTextColor(T().text); s.setCursor(xl,ty); s.print("Wallpaper");\n',
    '      case SR_ACCENT: {   // ACCENT_WP_V1: pil 2 pilihan Tema / Wallpaper\n'
    '        int m=accentModeGet();\n'
    '        settPrintFit(s,xl,ty-4,RPTR("Warna Aksen"),xr-150-8-xl,T().text);\n'
    '        settPrintFit(s,xl,ty+6,m==1?RPTR("Dari wallpaper"):RPTR("Ikut tema"),xr-150-8-xl,T().subtext);\n'
    '        int sw=150, sx=xr-sw, sy=ry+(rh-22)/2, segW=sw/2;\n'
    '        nyxAaRR(s, sx,sy,sw,22,11,T().surface2);\n'
    '        nyxAaRR(s, sx+2+m*segW,sy+2,segW-4,18,9,T().accent);\n'
    '        const char* al[2]={RPTR("Tema"),"Wallpaper"};\n'
    '        for(int k=0;k<2;k++){\n'
    '          s.setTextColor(k==m?(uint16_t)0xFFFF:T().subtext);\n'
    '          s.setCursor(sx+k*segW+segW/2-s.textWidth(al[k])/2,sy+7); s.print(al[k]);\n'
    '        }\n'
    '        } break;\n'
    '      case SR_WALL:   // THEME_BUILTIN_V1\n        s.setTextColor(T().text); s.setCursor(xl,ty); s.print("Wallpaper");\n')
rep("    case SR_WALL:   // THEME_BUILTIN_V1\n      settKeepPage=true; settKeepScroll=settScroll; navPush(SCR_THEME); break;\n",
    "    case SR_ACCENT: {   // ACCENT_WP_V1\n"
    "      int sw=150, sx=xr-sw;\n"
    "      if(x>=sx && x<=sx+sw){\n"
    "        int m=(x-sx)*2/sw; if(m<0) m=0; if(m>1) m=1;\n"
    "        if(m!=accentModeGet()){\n"
    "          if(accentModeSet(m)){\n"
    "            accentRefresh();\n"
    "            if(m==1) showToast(wallpaperReady?RPTR(\"Aksen: dari wallpaper\"):RPTR(\"Belum ada wallpaper, aksen ikut tema\"));\n"
    "            else showToast(RPTR(\"Aksen: ikut tema\"));\n"
    "          } else showToast(RPTR(\"Gagal simpan\"));\n"
    "          needRedraw=true;\n"
    "        }\n"
    "      }\n"
    "      } break;\n"
    "    case SR_WALL:   // THEME_BUILTIN_V1\n      settKeepPage=true; settKeepScroll=settScroll; navPush(SCR_THEME); break;\n")
open(P, "w", encoding="utf-8", newline="").write(s)

# 4) terjemahan (kamus dua bahasa) + generate ulang i18n_dict.h
pairs = [("Warna Aksen","Accent color"),("Dari wallpaper","From wallpaper"),("Ikut tema","Follows theme"),
         ("Aksen: dari wallpaper","Accent: from wallpaper"),("Aksen: ikut tema","Accent: follows theme"),
         ("Belum ada wallpaper, aksen ikut tema","No wallpaper yet, accent follows the theme")]
t = open(PAIRS, encoding="utf-8", newline="").read()
add = "".join("%s ::: %s\n" % p for p in pairs if ("\n%s ::: " % p[0]) not in "\n"+t)
if add:
    if not t.endswith("\n"): t += "\n"
    t += "# --- Warna aksen dari wallpaper (ACCENT_WP_V1) ---\n" + add
    open(PAIRS, "w", encoding="utf-8", newline="").write(t)
gen = os.path.join("tools", "gen_i18n.py")
if os.path.exists(gen):
    r = subprocess.run([sys.executable, gen], capture_output=True, text=True)
    print(r.stdout.strip() or "gen_i18n selesai", ("| " + r.stderr.strip()) if r.returncode else "")
    if r.returncode: sys.exit("GAGAL: gen_i18n.py")
print("OK: ACCENT_WP_V1 terpasang")
