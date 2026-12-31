#!/usr/bin/env python3
"""LVHOME_V2: Home LVGL tanpa blur, geser halaman dari mana saja (portrait & landscape),
Control Center Accretion v3 tanpa blur. Jalankan dari akar repo."""
import pathlib, sys, re

H = pathlib.Path("firmware/phone/lvhome.h")
P = pathlib.Path("firmware/phone/phone.ino")
h = H.read_text(encoding="utf-8"); p = P.read_text(encoding="utf-8")
if "LVHOME_V2" in h: sys.exit("Sudah terpasang.")

def rep(s, old, new):
    if s.count(old) != 1: sys.exit("Gagal, tidak cocok: " + old[:60] + " (tidak ada yang diubah)")
    return s.replace(old, new)

# 1) latar = wallpaper polos (tanpa panel kaca/blur)
a = h.find("  memcpy(glass,base,W*H*2);\n"); b = h.find("  free(a); free(b);\n}\n", a)
if a < 0 or b < 0: sys.exit("Gagal: blok blur tidak ditemukan")
h = h[:a] + "  memcpy(glass,base,W*H*2);   // LVHOME_V2: tanpa blur, app langsung di atas wallpaper\n}\n" + h[b+len("  free(a); free(b);\n}\n"):]
h = rep(h, "lv_obj_set_style_text_color(l,C(T().text),0);\n  lv_label_set_text(l,RPTR(apps[idx].name));",
           "lv_obj_set_style_text_color(l,wallpaperReady?lv_color_white():C(T().text),0);   // LVHOME_V2\n  lv_label_set_text(l,RPTR(apps[idx].name));")

# 2) geser: cukup 36 px, mulai dari mana saja. Bawaan LVGL sering balik lagi kalau < setengah layar.
h = rep(h, "static void frame(bool touched,int tx,int ty,bool plain){\n",
"""static bool swOn=false; static int swX=0,swY=0,swLX=0,swLY=0,swPage=0;   // LVHOME_V2
static void swipe(bool touched,int tx,int ty){
  if(touched){
    if(!swOn){ swOn=true; swX=tx; swY=ty; swPage=page; }
    swLX=tx; swLY=ty; return;
  }
  if(!swOn) return;
  swOn=false;
  if(search||!tv) return;
  if(swPage==1 && swY<STATUS_H+CHIP_H) return;   // deretan chip punya geseran sendiri
  int dx=swLX-swX, dy=swLY-swY;
  if(abs(dx)<36 || abs(dx)<=abs(dy)) return;
  int np=constrain(swPage+(dx<0?1:-1),0,pages-1);
  lv_indev_reset(indev,NULL);   // batalkan klik & lemparan bawaan
  lv_tileview_set_tile_by_index(tv,np,0,LV_ANIM_ON);
  page=np; drawDots();
}
static void frame(bool touched,int tx,int ty,bool plain){
""")
# 3) frame lambat (>120 ms) dulu dianggap "baru balik ke Home" -> geseran diputus di tengah jalan
h = rep(h, "bool resumed=now-lastFrame>120; lastFrame=now;", "bool resumed=now-lastFrame>120;\n  if(resumed) swOn=false;")
h = rep(h, "  bool ch=render(plain);\n", "  swipe(touched,tx,ty);\n  bool ch=render(plain);\n")
h = rep(h, "  needRedraw=false;\n\n  Act a=act;", "  needRedraw=false;\n  lastFrame=millis();   // LVHOME_V2: dihitung sesudah render\n\n  Act a=act;")

# 4) Control Center (juga panel notifikasi & menu daya) tanpa blur di Accretion v3
p = rep(p, "#ifndef CC_GLASS_V1\n#define CC_GLASS_V1 1\n",
           "#ifndef CC_GLASS_V1\n#if defined(RP_BOARD_ACCRETION_V3)\n#define CC_GLASS_V1 0   // LVHOME_V2: panel rata, tanpa blur\n#else\n#define CC_GLASS_V1 1\n#endif\n")
H.write_text(h, encoding="utf-8"); P.write_text(p, encoding="utf-8")
print("OK: lvhome.h, phone.ino")
