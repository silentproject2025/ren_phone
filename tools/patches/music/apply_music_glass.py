#!/usr/bin/env python3
# apply_music_glass.py -- MUS_GLASS_V1 + MUS_GLASS_V2  (target: firmware/phone/musicbt_renphone.ino)
# Jalankan dari root repo:  python3 apply_music_glass.py   (--check = cek anchor saja)
# Aman dijalankan baik sebelum maupun sesudah versi V1 terpasang; yang sudah terpasang dilewati.
# Halaman "Cover besar" di Musik (ketuk cover di pemutar) jadi full glass:
#  V1: latar gradasi + kartu kaca + tombol prev/next kaca (jalur cadangan bila PSRAM tipis)
#  V2: kaca BURAM ASLI memakai mesin kaca Home yang sudah ada (wpblur_core.h + drawFrostCardBlur):
#      - latar = cover yang di-blur sungguhan (box blur 3 lintasan), digelapkan sedikit agar teks terbaca
#      - 2 kartu + 2 tombol kaca dengan kilau, pendar bibir, dan rim bergradasi seperti widget Home
#      - semuanya di-render SEKALI ke sprite cache (layar penuh, PSRAM) dan hanya di-blit tiap frame;
#        dibangun ulang hanya saat cover/tema/orientasi berubah, dibebaskan saat keluar dari halaman cover besar
#      - PSRAM kurang / blur dimatikan (WP_BLUR_CARD=0) -> otomatis pakai jalur V1
import os, sys
M1, M2 = "MUS_GLASS_V1", "MUS_GLASS_V2"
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

# ================= V1 =================
V1_SRC = r"""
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
"""
if M1 not in s:
    exec(V1_SRC)
    s = s.replace("static void musGlassBg(", "// " + M1 + "\nstatic void musGlassBg(", 1)
    print("V1 disiapkan")

# ================= V2 =================
if M2 in s:
    print("V2 sudah terpasang"); sys.exit(0)

s = sub(s, "void musicExit() {}",
        "static void musGlassFree();   // " + M2 + "\nvoid musicExit() { musGlassFree(); }", "musicExit")
s = sub(s, "void drawMusic(LGFX_Sprite& s) {\n  musCalcLayout();\n",
        "void drawMusic(LGFX_Sprite& s) {\n  musCalcLayout();\n  if (musPage != 5) musGlassFree();   // " + M2 + ": cache kaca hanya hidup selama halaman cover besar terbuka\n", "drawMusic")

s = sub(s, "// " + M1 + "\nstatic void musGlassBg(", r"""// MUS_GLASS_V2: cache kaca buram asli (latar cover yang di-blur + kartu frost). Memakai mesin kaca Home:
// wpbBuf/wpbBw/wpbBh + drawFrostCardBlur() (static di phone.ino, satu translation unit). Buffer wallpaper Home
// DISIMPAN lalu dikembalikan di sekitar pemanggilan, jadi Home tidak terganggu.
static LGFX_Sprite musGlC(&display);        // layar penuh, PSRAM
static bool     musGlOk = false;
static uint32_t musGlKey = 0, musGlFailKey = 0;
static void musGlassFree() {
  if (musGlOk || musGlC.getBuffer()) musGlC.deleteSprite();
  musGlOk = false; musGlKey = 0; musGlFailKey = 0;
}
#if WP_BLUR_CARD
static bool musGlassBuild(uint16_t acc, bool land) {
  const int W = SCR_W, H = SCR_H;
  const int bw = wpbDimW(W), bh = wpbDimH(H);
  if (bw > WPB_MAX_W || bw < 8 || bh < 8) return false;
  const size_t bytes = wpbBytes(W, H);
  if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < (size_t)W * H * 2 + bytes * 2 + 1200000UL) return false;   // sisakan PSRAM utk app lain
  uint16_t* a = (uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  uint16_t* b = (uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  int32_t* sums = (int32_t*)heap_caps_malloc((size_t)bw * 3 * sizeof(int32_t), MALLOC_CAP_8BIT);
  if (!a || !b || !sums) {
    if (a) heap_caps_free(a); if (b) heap_caps_free(b); if (sums) heap_caps_free(sums);
    return false;
  }
  const uint16_t bg = (uint16_t)T().bg;
  LGFX_Sprite* cv = musCoverReady ? musCvP[musCoverCur] : nullptr;
  const uint16_t* craw = (cv && cv->width() == MUS_COVER_SZ && cv->height() == MUS_COVER_SZ && cv->getColorDepth() == 16)
                         ? (const uint16_t*)cv->getBuffer() : nullptr;
  if (craw) {                                   // cover memenuhi layar (tepi panjang dipotong), lalu di-blur kuat
    const int cw = MUS_COVER_SZ;
    const float sc = (float)((bw > bh) ? bw : bh) / (float)cw;
    const float ox = ((float)bw - cw * sc) * 0.5f, oy = ((float)bh - cw * sc) * 0.5f;
    for (int y = 0; y < bh; y++) {
      int sy = (int)(((float)y - oy) / sc); if (sy < 0) sy = 0; if (sy >= cw) sy = cw - 1;
      for (int x = 0; x < bw; x++) {
        int sx = (int)(((float)x - ox) / sc); if (sx < 0) sx = 0; if (sx >= cw) sx = cw - 1;
        a[(size_t)y * bw + x] = wpbSwap(craw[(size_t)sy * cw + sx]);
      }
    }
  } else {                                      // tanpa cover asli: gradasi aksen + dua bola cahaya
    const long r1 = (long)bh * 28 / 100, r2 = (long)bh * 24 / 100;
    const long c1x = (long)bw * 22 / 100, c1y = (long)bh * 30 / 100, c2x = (long)bw * 82 / 100, c2y = (long)bh * 78 / 100;
    for (int y = 0; y < bh; y++) {
      uint8_t al = (uint8_t)(70 - (60 * y) / bh);
      for (int x = 0; x < bw; x++) {
        uint16_t c = blend565(bg, acc, al);
        long dx = x - c1x, dy = y - c1y; if (dx * dx + dy * dy < r1 * r1) c = blend565(c, acc, 60);
        dx = x - c2x; dy = y - c2y;      if (dx * dx + dy * dy < r2 * r2) c = blend565(c, acc, 48);
        a[(size_t)y * bw + x] = c;
      }
    }
  }
  wpbBlur(a, b, bw, bh, craw ? 7 : 3, 3, sums);
  if (craw) {                                   // gelapkan ~37% ke warna tema supaya teks tetap terbaca
    const uint32_t cp = wpbSpread(bg);
    for (size_t i = 0; i < (size_t)bw * bh; i++) a[i] = wpbMix(a[i], cp, 12);
  }
  heap_caps_free(b); heap_caps_free(sums);

  musGlC.deleteSprite();
  musGlC.setPsram(true);
  musGlC.setColorDepth(16);
  if (!musGlC.createSprite(W, H)) { heap_caps_free(a); return false; }
  static uint16_t rowBE[WPB_MAX_W];
  for (int y = 0; y < H; y++) {                 // latar buram -> sprite cache
    wpbComposeSpan(a, bw, bh, 0, y, W, 0, 0, rowBE);
    musGlC.pushImage(0, y, W, 1, (const lgfx::swap565_t*)rowBE);
  }
  uint16_t* sBuf = wpbBuf; int sBw = wpbBw, sBh = wpbBh;   // pinjam mesin kaca Home
  wpbBuf = a; wpbBw = bw; wpbBh = bh;
  const uint16_t tint = blend565(bg, acc, 60);
  const uint8_t  ga = 150;
  if (land) {
    int ch = mBgS + 12, cy0 = mBgY - 6;
    drawFrostCardBlur(musGlC, 4, cy0, mBgS + 16, ch, 14, tint, ga);
    int rx = mBgTx - 8;
    drawFrostCardBlur(musGlC, rx, cy0, SCR_W - 4 - rx, ch, 14, tint, ga);
  } else {
    drawFrostCardBlur(musGlC, mBgX - 8, mBgY - 6, mBgS + 16, mBgS + 8, 16, tint, ga);
    int ty0 = mBgTy - 8, bot = SCR_H - BACK_H;
    drawFrostCardBlur(musGlC, 6, ty0, SCR_W - 12, bot - ty0, 16, tint, ga);
  }
  drawFrostCardBlur(musGlC, mBgPrevX - 18, mBgCy - 18, 36, 36, 18, tint, ga);
  drawFrostCardBlur(musGlC, mBgNextX - 18, mBgCy - 18, 36, 36, 18, tint, ga);
  wpbBuf = sBuf; wpbBw = sBw; wpbBh = sBh;
  heap_caps_free(a);
  return true;
}
#endif
// true = latar + kartu kaca sudah dipasang dari cache; false = pemanggil memakai jalur V1
static bool musGlassCacheDraw(LGFX_Sprite& s, uint16_t acc, bool land) {
#if WP_BLUR_CARD
  if (s.width() != SCR_W || s.height() != SCR_H) return false;
  uint32_t key = ((uint32_t)musCoverCur << 1) ^ (musCoverReady ? 1u : 0u) ^ ((uint32_t)musCoverTint << 8)
               ^ ((uint32_t)acc * 2654435761u) ^ ((uint32_t)T().bg << 3) ^ (land ? 0x5A5A0000u : 0u) ^ ((uint32_t)SCR_W << 20);
  if (key == musGlFailKey) return false;
  if (!musGlOk || key != musGlKey) {
    musGlOk = false;
    if (!musGlassBuild(acc, land)) { musGlassFree(); musGlFailKey = key; return false; }
    musGlOk = true; musGlKey = key; musGlFailKey = 0;
  }
  const uint16_t* raw = (const uint16_t*)musGlC.getBuffer();
  if (!raw) return false;
  s.pushImage(0, STATUS_H, SCR_W, SCR_H - STATUS_H, (const lgfx::swap565_t*)(raw + (size_t)STATUS_H * SCR_W));   // status bar tetap milik drawStatusBar
  return true;
#else
  (void)s; (void)acc; (void)land;
  return false;
#endif
}
// MUS_GLASS_V1
static void musGlassBg(""", "helpers V2")

s = sub(s, "  musGlassBg(s, acc);                                // MUS_GLASS_V1\n  if (land) {",
        "  bool glOk = musGlassCacheDraw(s, acc, land);       // MUS_GLASS_V2: latar buram + kartu frost dari cache\n  if (!glOk) musGlassBg(s, acc);                     // MUS_GLASS_V1 (cadangan)\n  if (glOk) {\n    // kartu & tombol kaca sudah ada di cache\n  } else if (land) {", "V2 hook cards")
s = sub(s, "  musGlassDot(s, mBgPrevX, mBgCy, 18);               // MUS_GLASS_V1\n  musGlassDot(s, mBgNextX, mBgCy, 18);\n",
        "  if (!glOk) { musGlassDot(s, mBgPrevX, mBgCy, 18); musGlassDot(s, mBgNextX, mBgCy, 18); }   // MUS_GLASS_V1 (cadangan)\n", "V2 hook dots")
if CHECK: print("OK: semua anchor ditemukan"); sys.exit(0)
wr(P, s); print("terpasang:", M1, "+", M2)
