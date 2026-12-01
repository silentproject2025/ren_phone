#!/usr/bin/env python3
# apply_music_liquid.py -- MUS_LIQUID_V1  (target: firmware/phone/musicbt_renphone.ino)
# Jalankan dari root repo:  python3 apply_music_liquid.py   (--check = cek anchor saja)
# Syarat: MUS_GLASS_V2 sudah terpasang (apply_music_glass.py). Aman dijalankan ulang (dilewati bila sudah ada).
# Halaman "Cover besar" di Musik: dari kaca frost (susu) -> LIQUID GLASS ala iOS 26:
#  - kartu & tombol lebih BENING (tint ~15%, susu hampir hilang) sehingga cover yang di-blur tampak menembus
#  - BIAS TEPI (refraksi): di pita 10 px dekat tepi, isi kaca diambil dari titik yang digeser ke luar (kuadratik)
#    -> warna latar "melengkung" di bibir kaca seperti lensa; di sudut bulat arah geser ikut normal sudut
#  - rim spekular dua arah: terang di kiri-atas, lebih redup di kanan-bawah, tipis di sisi lain (dihitung dari normal)
#  - pendar dalam di tepi + kilau lembut di 45% bagian atas kartu
#  - latar blur dibuat lebih jenuh (x1.4) dan sedikit kurang gelap (31% vs 37%) supaya warna cover "hidup"
#  - tombol putar: kilau cembung di separuh atas + ring terang; isi progres: garis kilau 1 px
#  Semua di-render SEKALI ke cache musGlC (sama seperti V2); biaya per frame tidak bertambah.
import os, re, sys
M = "MUS_LIQUID_V1"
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
if M in s: print(M + " sudah terpasang"); sys.exit(0)
if "MUS_GLASS_V2" not in s: sys.exit("GAGAL: butuh MUS_GLASS_V2 (jalankan apply_music_glass.py dulu).")

HELPERS = r'''// MUS_LIQUID_V1: liquid glass. Memakai wpbBuf/wpbBw/wpbBh yang dipinjam musGlassBuild (latar cover yang sudah di-blur).
// Tambah kejenuhan warna (x1.4 terhadap luma) pada piksel RGB565 native.
static uint16_t musSatBoost(uint16_t c) {
  int r = (c >> 11) & 0x1F, g = (c >> 6) & 0x1F, b = c & 0x1F;           // g diturunkan ke 5 bit
  int l = (r * 3 + g * 6 + b) / 10;
  r = l + ((r - l) * 358) / 256; g = l + ((g - l) * 358) / 256; b = l + ((b - l) * 358) / 256;
  if (r < 0) r = 0; if (r > 31) r = 31;
  if (g < 0) g = 0; if (g > 31) g = 31;
  if (b < 0) b = 0; if (b > 31) b = 31;
  return (uint16_t)((r << 11) | (((g << 1) | (g >> 4)) << 5) | b);
}
// Kartu / tombol liquid glass. Bentuk = rounded rect (x,y,w,h,r). tint = warna tint tipis (bukan susu).
static void musLiquidCard(LGFX_Sprite& s, int x, int y, int w, int h, int r, uint16_t tint) {
  if (w < 8 || h < 8 || y >= SCR_H || y + h <= 0) return;
  if (r > h / 2) r = h / 2;
  if (r > w / 2) r = w / 2;
  int E = 10; if (E > h / 3) E = h / 3; if (E > w / 3) E = w / 3;        // lebar pita bias tepi
  const float cx = (float)x + (float)w * 0.5f, cy = (float)y + (float)h * 0.5f;
  const float hx = (float)w * 0.5f, hy = (float)h * 0.5f, rr = (float)r;
  const uint16_t base = wpbAt(wpbBuf, wpbBw, wpbBh, x + w / 2, y + h / 2);
  const uint16_t midC = blend565(blend565(base, tint, 40), 0xFFFF, 14);
  nyxAaRR(s, x - 1, y + 5, w + 2, h, r + 1, blend565(base, 0x0000, 30));   // bayangan ambient
  nyxAaRR(s, x, y + 2, w, h, r, blend565(base, 0x0000, 56));               // bayangan kontak
  nyxAaRR(s, x, y, w, h, r, midC);                                         // siluet (tepi AA)
  nyxAaRRRing(s, x, y, w, h, r, blend565(midC, 0xFFFF, 36));               // cincin redup; piksel dalam ditimpa di bawah
  static uint16_t rowBE[WPB_MAX_W];
  const int xl0 = x < 0 ? 0 : x, xr0 = (x + w) > SCR_W ? SCR_W : (x + w);
  if (xr0 - xl0 <= 0 || xr0 - xl0 > WPB_MAX_W) return;
  const int mA = x + E, mB = x + w - E;                                    // bagian tengah (tanpa bias) -> jalur cepat per baris
  for (int dy = 0; dy < h; dy++) {
    const int sy = y + dy;
    if (sy < 0 || sy >= SCR_H) continue;
    float f = 1.0f - ((float)dy / (float)h) / 0.45f; if (f < 0.0f) f = 0.0f;   // kilau lembut di 45% atas
    const uint32_t cp = wpbSpread(blend565(tint, 0xFFFF, (uint8_t)(40 + (int)(130.0f * f))));
    const uint32_t a5 = 5u + (uint32_t)(2.0f * f + 0.5f);                  // ~16-22% tint -> bening
    const bool bandRow = (dy < E) || (dy >= h - E);
    for (int px = xl0; px < xr0; ) {
      if (!bandRow && px >= mA && px < mB) {                               // tengah: 1:1, tanpa refraksi
        int e = mB < xr0 ? mB : xr0;
        wpbComposeSpan(wpbBuf, wpbBw, wpbBh, px, sy, e - px, cp, a5, rowBE + (px - xl0));
        px = e; continue;
      }
      const float fx = (float)px + 0.5f - cx, fy = (float)sy + 0.5f - cy;
      const float qx = fabsf(fx) - (hx - rr), qy = fabsf(fy) - (hy - rr);
      const float ox = qx > 0.0f ? qx : 0.0f, oy = qy > 0.0f ? qy : 0.0f;
      const float ol = sqrtf(ox * ox + oy * oy);
      const float sd = ol + fminf(fmaxf(qx, qy), 0.0f) - rr;               // jarak bertanda ke tepi (negatif = di dalam)
      if (sd > -0.5f) { rowBE[px - xl0] = wpbSwap((uint16_t)s.readPixel(px, sy)); px++; continue; }   // di luar bentuk: biarkan
      const float depth = -sd;
      float nx, ny;                                                        // normal ke luar
      if (ol > 0.001f) { nx = (fx < 0.0f ? -ox : ox) / ol; ny = (fy < 0.0f ? -oy : oy) / ol; }
      else if (qx > qy) { nx = (fx < 0.0f) ? -1.0f : 1.0f; ny = 0.0f; }
      else              { nx = 0.0f; ny = (fy < 0.0f) ? -1.0f : 1.0f; }
      float u = 0.0f; int spx = px, spy = sy;
      if (depth < (float)E) {                                              // refraksi: ambil latar dari titik yang digeser ke luar
        u = 1.0f - depth / (float)E;
        const float sh = (float)E * 1.15f * u * u;
        spx = px + (int)lroundf(nx * sh); spy = sy + (int)lroundf(ny * sh);
      }
      uint16_t pc = wpbMix(wpbAt(wpbBuf, wpbBw, wpbBh, spx, spy), cp, a5);
      if (u > 0.0f) pc = blend565(pc, 0xFFFF, (uint8_t)(u * u * 46.0f));   // pendar dalam di tepi
      if (depth < 2.6f) {                                                  // rim spekular dua arah (kiri-atas kuat, kanan-bawah sedang)
        float l1 = -(nx + ny) * 0.7071f; if (l1 < 0.0f) l1 = 0.0f;
        float l2 =  (nx + ny) * 0.7071f * 0.55f; if (l2 < 0.0f) l2 = 0.0f;
        float sp = 0.16f + 0.78f * l1 + 0.45f * l2; if (sp > 1.0f) sp = 1.0f;
        pc = blend565(pc, 0xFFFF, (uint8_t)(sp * (1.0f - depth / 2.6f) * 255.0f));
      }
      rowBE[px - xl0] = wpbSwap(pc); px++;
    }
    s.pushImage(xl0, sy, xr0 - xl0, 1, (const lgfx::swap565_t*)rowBE);
  }
}
'''

GLOSS_PLAY = r'''  nyxAaCircle(s, mBgPlayX, mBgCy, mPlayR + 2, pc);
  if (glOk) {                                        // MUS_LIQUID_V1: kilau cembung di separuh atas + ring terang
    const int R = mPlayR + 2, span = R * 2 / 3;
    for (int j = 0; j < span; j++) {
      int yy = mBgCy - R + 2 + j;
      float dyy = (float)(yy - mBgCy), q = (float)R * (float)R - dyy * dyy;
      if (q <= 0.0f) continue;
      int hw = (int)sqrtf(q) - 3; if (hw < 2) continue;
      s.drawFastHLine(mBgPlayX - hw, yy, hw * 2, blend565(pc, 0xFFFF, (uint8_t)(78 - (78 * j) / span)));
    }
    nyxAaRRRing(s, mBgPlayX - R, mBgCy - R, R * 2, R * 2, R, blend565(pc, 0xFFFF, 90));
  }
'''

if CHECK:
    sub(s, "#if WP_BLUR_CARD\nstatic bool musGlassBuild(uint16_t acc, bool land) {", "x", "anchor build")
    sub(s, "a[i] = wpbMix(a[i], cp, 12);", "x", "gelap")
    sub(s, "  const uint8_t  ga = 150;\n", "x", "ga")
    sub(s, "  nyxAaCircle(s, mBgPlayX, mBgCy, mPlayR + 2, pc);\n", "x", "play")
    sub(s, "  if (fw > 3) nyxAaRR(s, mBgBarX, mBgBarY + 1, fw, 4, 2, acc);\n", "x", "bar")
    n = len(re.findall(r"drawFrostCardBlur\(musGlC, .*?, tint, ga\);", s))
    if n != 6: sys.exit("GAGAL: panggilan drawFrostCardBlur(musGlC..) = %d (harus 6)." % n)
    print("anchor OK"); sys.exit(0)

s = sub(s, "#if WP_BLUR_CARD\nstatic bool musGlassBuild(uint16_t acc, bool land) {",
           "#if WP_BLUR_CARD\n" + HELPERS + "static bool musGlassBuild(uint16_t acc, bool land) {", "anchor build")
s = sub(s, "a[i] = wpbMix(a[i], cp, 12);",
           "a[i] = wpbMix(musSatBoost(a[i]), cp, 10);   // MUS_LIQUID_V1: lebih jenuh, gelap 31% (dulu 37%)", "gelap")
s = sub(s, "  const uint8_t  ga = 150;\n", "", "ga")
s, n = re.subn(r"drawFrostCardBlur\(musGlC, (.*?), tint, ga\);", r"musLiquidCard(musGlC, \1, tint);", s)
if n != 6: sys.exit("GAGAL: panggilan drawFrostCardBlur(musGlC..) = %d (harus 6)." % n)
s = sub(s, "  nyxAaCircle(s, mBgPlayX, mBgCy, mPlayR + 2, pc);\n", GLOSS_PLAY, "play")
s = sub(s, "  if (fw > 3) nyxAaRR(s, mBgBarX, mBgBarY + 1, fw, 4, 2, acc);\n",
           "  if (fw > 3) nyxAaRR(s, mBgBarX, mBgBarY + 1, fw, 4, 2, acc);\n"
           "  if (glOk && fw > 6) s.drawFastHLine(mBgBarX + 2, mBgBarY + 1, fw - 4, blend565(acc, 0xFFFF, 110));   // MUS_LIQUID_V1: kilau isi progres\n", "bar")
wr(P, s)
print(M + " terpasang di " + P)
