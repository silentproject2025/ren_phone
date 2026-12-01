#!/usr/bin/env python3
# apply_music_glass.py -- MUS_GLASS_V1  (target: firmware/phone/musicbt_renphone.ino)
# Jalankan dari root repo:  python3 apply_music_glass.py   (--check = cek anchor saja)
# Halaman "Cover besar" di Musik (ketuk cover di pemutar) jadi full glass:
#  - latar gradasi + 2 bola cahaya dari warna cover (bahan yang "dibiaskan" kaca)
#  - kartu kaca di belakang cover dan di belakang judul/progres/kontrol
#  - tombol prev/next berupa lingkaran kaca; halo tombol play ikut warna latar
# Kaca digambar sendiri (tanpa drawGlassPanel), jadi tetap kaca walau landscape (rpFlatLandscape) dan ringan.
import os, sys
M = "MUS_GLASS_V1"
P = os.path.join("firmware", "phone", "musicbt_renphone.ino")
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

s = sub(s, "int bs = bot - top; if (bs > 150) bs = 150; if (bs > W / 2 - 14) bs = W / 2 - 14;",
           "int bs = bot - top - 12; if (bs > 150) bs = 150; if (bs > W / 2 - 14) bs = W / 2 - 14;   // MUS_GLASS_V1: sisakan ruang utk kartu kaca", "layout bs")
s = sub(s, "mBgTx = mBgX + bs + 16; mBgTw = W - 12 - mBgTx; mBgTy = mBgY + 14;",
           "mBgTx = mBgX + bs + 24; mBgTw = W - 14 - mBgTx; mBgTy = mBgY + 14;   // MUS_GLASS_V1: padding dalam kartu", "layout teks")

s = sub(s, "static void musDrawBig(LGFX_Sprite& s) {", r'''// MUS_GLASS_V1: latar gradasi + bola cahaya dari warna cover, dipotong di bawah status bar
static void musGlassBg(LGFX_Sprite& s, uint16_t acc) {
  int y0 = STATUS_H, y1 = SCR_H;
  s.setClipRect(0, y0, SCR_W, y1 - y0);
  for (int y = y0; y < y1; y += 4) {
    uint8_t a = (uint8_t)(70 - (60 * (y - y0)) / (y1 - y0));          // atas lebih berwarna, bawah mendekati warna tema
    s.fillRect(0, y, SCR_W, 4, blend565((uint16_t)T().bg, acc, a));
  }
  nyxAaCircle(s, SCR_W * 22 / 100, SCR_H * 30 / 100, SCR_H * 28 / 100, blend565((uint16_t)T().bg, acc, 60));
  nyxAaCircle(s, SCR_W * 82 / 100, SCR_H * 78 / 100, SCR_H * 24 / 100, blend565((uint16_t)T().bg, acc, 48));
  s.clearClipRect();
}
// kartu kaca: warna dasar disampel dari latar yang sudah digambar, ditimpa putih tipis + bingkai + pantulan atas
static void musGlassCard(LGFX_Sprite& s, int x, int y, int w, int h, int r) {
  uint16_t base = glassSampleAvg(s, x, y, w, h, 3);
  uint16_t fill = blend565(base, 0xFFFF, 34);
  nyxAaRR(s, x, y, w, h, r, blend565(base, 0xFFFF, 90));
  nyxAaRR(s, x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : r, fill);
  s.drawFastHLine(x + r, y + 1, w - 2 * r, blend565(fill, 0xFFFF, 70));
}
static void musGlassDot(LGFX_Sprite& s, int cx, int cy, int r) {
  uint16_t base = s.readPixel(cx, cy - r + 2);
  nyxAaCircle(s, cx, cy, r, blend565(base, 0xFFFF, 90));
  nyxAaCircle(s, cx, cy, r - 1, blend565(base, 0xFFFF, 34));
}
static void musDrawBig(LGFX_Sprite& s) {''', "helpers")

s = sub(s, "  bool land = (SCR_W >= SCR_H);\n\n  int sx = mCovX, sy = mCovY, ss = mCovS;",
r'''  bool land = (SCR_W >= SCR_H);

  musGlassBg(s, acc);                                // MUS_GLASS_V1
  if (land) {
    int ch = mBgS + 12, cy0 = mBgY - 6;
    musGlassCard(s, 4, cy0, mBgS + 16, ch, 14);
    int rx = mBgTx - 8;
    musGlassCard(s, rx, cy0, SCR_W - 4 - rx, ch, 14);
  } else {
    musGlassCard(s, mBgX - 8, mBgY - 6, mBgS + 16, mBgS + 8, 16);
    int ty0 = mBgTy - 8, bot = SCR_H - BACK_H;
    musGlassCard(s, 6, ty0, SCR_W - 12, bot - ty0, 16);
  }

  int sx = mCovX, sy = mCovY, ss = mCovS;''', "draw cards")
s = sub(s, "  musDrawIcon(s, 0, mBgPrevX, mBgCy, T().text);      // kontrol\n",
r'''  musGlassDot(s, mBgPrevX, mBgCy, 18);               // MUS_GLASS_V1
  musGlassDot(s, mBgNextX, mBgCy, 18);
  musDrawIcon(s, 0, mBgPrevX, mBgCy, T().text);      // kontrol
''', "dots")
s = sub(s, "  nyxAaCircle(s, mBgPlayX, mBgCy, mPlayR + 6, blend565(T().bg, acc, 34));",
           "  nyxAaCircle(s, mBgPlayX, mBgCy, mPlayR + 6, blend565(s.readPixel(mBgPlayX, mBgCy - mPlayR - 8), acc, 70));   // MUS_GLASS_V1: halo ikut latar kaca", "halo")
s = s.replace("static void musGlassBg(", "// " + M + "\nstatic void musGlassBg(", 1)
if CHECK: print("OK: semua anchor ditemukan"); sys.exit(0)
wr(P, s); print("terpasang:", M)
