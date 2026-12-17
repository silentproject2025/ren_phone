#!/usr/bin/env python3
# NAV_CORNER_V1 + NAV_FAST_V1: zoom app dari pojok (tanpa balok), animasi lebih singkat & bisa dipotong sentuhan.
# Jalankan dari root repo ren_phone:  python3 apply_nav_corner.py
# Semua edit diperiksa dulu di memori (tiap kecocokan harus tepat 1); kalau ada yang tidak cocok, tidak ada file yang diubah.
import os, re, sys
if not os.path.isdir("firmware/phone"):
    sys.exit("Jalankan dari root repo ren_phone.")
P = "firmware/phone/phone.ino"
C = "CHANGELOG.md"
src = {f: open(f, encoding="utf-8", newline="").read() for f in (P, C)}
if "NAV_CORNER_V1" in src[P]:
    sys.exit("Patch sudah terpasang.")

def fail(msg):
    sys.exit("GAGAL, tidak ada file yang diubah. " + msg)

def rep(f, old, new):
    nl = "\r\n" if "\r\n" in src[f] else "\n"
    old, new = old.replace("\n", nl), new.replace("\n", nl)
    if src[f].count(old) != 1:
        fail("Teks tidak cocok di %s:\n%s" % (f, old))
    src[f] = src[f].replace(old, new)

# 1) intip sentuhan tanpa "memakan" ketukan (ketukan tetap diproses loop())
rep(P, "  bool getTouch(lgfx::touch_point_t* tp){ return touchSlot(0,tp); }\n",
"""  bool getTouch(lgfx::touch_point_t* tp){ return touchSlot(0,tp); }
  // NAV_FAST_V1: ada jari / ketukan yg belum dibaca? Tidak mengubah status apa pun.
  bool touchPeek(){ portENTER_CRITICAL(&rpTouchMux); bool d=_sDown[0]||_sHold[0]; portEXIT_CRITICAL(&rpTouchMux); return d; }
""")

# 2) deklarasi, status, dan pemantau ketukan
rep(P, "void navZoomAppOrigin(int ai,int& ox,int& oy,int& ow,int& oh,int& orad);         // v120:",
       "bool navZoomAppOrigin(int ai,int& ox,int& oy,int& ow,int& oh,int& orad);         // NAV_CORNER_V1: true = muncul dari tepi (bukan ikon). v120:")
rep(P, "  navZoomCloseApp=-1;\n  navZoomArmed=true; navZoomArmMs=millis();\n}\n",
"""  navZoomCloseApp=-1;
  navZoomEdge=false;   // NAV_CORNER_V1
  navZoomArmed=true; navZoomArmMs=millis();
}
// NAV_FAST_V1: sentuhan BARU di tengah animasi -> animasi langsung selesai, sentuhan diteruskan ke loop().
// Hanya panel kapasitif (I2C); XPT2046 berbagi bus SPI dgn layar jadi tidak dibaca di sini.
#if RP_TOUCH_CAPACITIVE
static bool navTapReady=false;
static void navTapWatchBegin(){ display.touchPoll(); navTapReady=!display.touchPeek(); }
static bool navTapWatch(){
  display.touchPoll();
  if(!display.touchPeek()){ navTapReady=true; return false; }   // jari yg membuka app harus lepas dulu
  return navTapReady;
}
#else
static void navTapWatchBegin(){}
static bool navTapWatch(){ return false; }
#endif
void rpPushForceFull();
""")
rep(P, "bool navZoomSaved=false;\n",
"""bool navZoomSaved=false;
bool navZoomEdge=false, navZoomSEdge=false;   // NAV_CORNER_V1: asal = titik di tepi layar (tanpa balok ikon)
""")

# 3) durasi lebih singkat
def redur(name, new):
    global src
    s, n = re.subn(r"(#define %s )\d+UL" % name, r"\g<1>%dUL" % new, src[P])
    if n != 1: fail("Durasi %s tidak ditemukan." % name)
    src[P] = s
redur("NAV_ZOOM_MS", 300)
redur("NAV_ZOOM_CLOSE_MS", 260)

# 4) animasi BUKA
rep(P, "  navZoomScr=SCR_W*1000+SCR_H; navZoomSaved=true;\n",
"""  navZoomScr=SCR_W*1000+SCR_H; navZoomSaved=true;
  const bool edge=navZoomEdge; navZoomSEdge=edge;   // NAV_CORNER_V1
  navTapWatchBegin(); bool cut=false;               // NAV_FAST_V1
""")
rep(P, """    uiBoostKick();
    unsigned long el=millis()-t0;
    bool lastFrame = el>=zoomMs;
""", """    uiBoostKick();
    if(navTapWatch()){ cut=true; break; }   // NAV_FAST_V1
    unsigned long el=millis()-t0;
    bool lastFrame = el>=zoomMs;
""")
rep(P, """      if(ez<0.5f){
        int rr=rrc; if(rr>w/2)""", """      if(ez<0.5f && !edge){   // NAV_CORNER_V1: dari tepi -> langsung isi app, tanpa balok
        int rr=rrc; if(rr>w/2)""")
rep(P, """  display.endWrite();
  push();                  // frame akhir persis sama dgn 'canvas'
}
""", """  display.endWrite();
  if(cut) rpPushForceFull();   // NAV_FAST_V1: panel baru terisi sebagian
  push();                  // frame akhir persis sama dgn 'canvas'
}
""")

# 5) animasi TUTUP
rep(P, """  if(navZoomCloseApp>=0){   // v118: app dibuka dari Switcher/notif/dll -> menyusut ke ikonnya di Home (kalau kelihatan)
    navZoomAppOrigin(navZoomCloseApp,ox,oy,ow,oh,orad);   // v120: ikon di luar layar -> tempel ke tepi bawah di kolom yg sama
  }
""", """  bool edge=navZoomSEdge;   // NAV_CORNER_V1
  if(navZoomCloseApp>=0){   // v118: app dibuka dari Switcher/notif/dll -> menyusut ke ikonnya di Home (kalau kelihatan)
    edge=navZoomAppOrigin(navZoomCloseApp,ox,oy,ow,oh,orad);   // NAV_CORNER_V1: ikon tak kelihatan -> ke pojok/tepi bawah
  }
  navTapWatchBegin(); bool cut=false;   // NAV_FAST_V1
""")
rep(P, """    uiBoostKick();
    unsigned long el=millis()-t0;
    bool lastFrame = el>=NAV_ZOOM_CLOSE_MS;
""", """    uiBoostKick();
    if(navTapWatch()){ cut=true; break; }   // NAV_FAST_V1
    unsigned long el=millis()-t0;
    bool lastFrame = el>=NAV_ZOOM_CLOSE_MS;
""")
rep(P, """      if(ez<0.5f){
        int rr=navZoomRadius(ez,orad);             // NAV_ROUND_V1""", """      if(ez<0.5f && !edge){
        int rr=navZoomRadius(ez,orad);             // NAV_ROUND_V1""")
rep(P, """  display.endWrite();
  push();                  // frame akhir = Home penuh (ikon asli muncul lagi)
""", """  display.endWrite();
  if(cut) rpPushForceFull();   // NAV_FAST_V1
  push();                  // frame akhir = Home penuh (ikon asli muncul lagi)
""")

# 6) asal zoom: ikon bila kelihatan, selain itu titik di pojok / tepi bawah
nl = "\r\n" if "\r\n" in src[P] else "\n"
a = src[P].find("// v120: posisi zoom buka/tutup utk app ai di grid Home.")
b = src[P].find("uint16_t zoomIconCol(int ai){", a)
if a < 0 or b < 0: fail("Blok navZoomAppOrigin tidak ditemukan.")
src[P] = src[P][:a] + """// NAV_CORNER_V1: ikon app kelihatan di Home -> persis di ikon (return false). Selain itu (return true) titik tanpa
// ukuran di tepi bawah: kolom kiri -> pojok kiri, kolom kanan -> pojok kanan, tengah / tak ada di grid -> tengah.
bool navZoomAppOrigin(int ai,int& ox,int& oy,int& ow,int& oh,int& orad){
  int px=SCR_W/2;
  if(ai>=0 && homeIconGeom(ai,homeScrollY,ox,oy,ow,oh,orad)){
    const int cx=ox+ow/2, cy=oy+oh/2;
    if(cy>=STATUS_H && cy<=homeDockY() && ox>=0 && ox+ow<=SCR_W) return false;
    if(cx<SCR_W*2/5) px=0;
    else if(cx>SCR_W*3/5) px=SCR_W;
  }
  ox=px; oy=SCR_H; ow=0; oh=0; orad=18;
  return true;
}
""".replace("\n", nl) + src[P][b:]

# 7) buka BUKAN dari ikon/widget (notifikasi, suara, remote, CC) -> selalu dari tepi
rep(P, """  int ox,oy,ow,oh,orad;
  navZoomAppOrigin(ai,ox,oy,ow,oh,orad);
  navZoomArm(ox,oy,ow,oh,orad,col);
  navZoomCloseApp=ai;
}
""", """  int ox,oy,ow,oh,orad;
  if(!navZoomAppOrigin(ai,ox,oy,ow,oh,orad)){   // NAV_CORNER_V1: ikonnya kelihatan tapi tidak diketuk -> tetap dari pojok
    const int cx=ox+ow/2;
    ox=(cx<SCR_W*2/5)?0:(cx>SCR_W*3/5)?SCR_W:SCR_W/2; oy=SCR_H; ow=0; oh=0; orad=18;
  }
  navZoomArm(ox,oy,ow,oh,orad,col);
  navZoomEdge=true;
  navZoomCloseApp=ai;
}
""")

rep(C, "## Unreleased\n", """## Unreleased
- Changed: apps not opened from an icon or widget now grow from the bottom left, bottom right or bottom middle edge (NAV_CORNER_V1). No rounded block is drawn; closing shrinks to the icon if it is on screen, otherwise to the same edge. Not yet tested on a device.
- Improved: app open/close zoom is shorter (300/260 ms, was 450/360) and a new touch ends it at once on capacitive panels (NAV_FAST_V1). Not yet tested on a device.
""")

for f, s in src.items():
    open(f, "w", encoding="utf-8", newline="").write(s)
print("OK: NAV_CORNER_V1 + NAV_FAST_V1 terpasang.")
