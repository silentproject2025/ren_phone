#!/usr/bin/env python3
# apply_music_sleeve.py -- MUS_SLEEVE_V1
# Jalankan dari root repo:  python3 apply_music_sleeve.py   (--check = cek anchor saja)
# Cover app Musik jadi ala referensi: SAMPUL persegi (cover asli) di depan, PIRINGAN HITAM menyembul dari atas sampul
# dan berputar saat lagu main. Label tengah piringan = cover yang sama, ikut berputar.
# Tanpa cover: sampul gelap bergaya poster + label piringan berwarna (dari hash judul).
# Dipakai di pemutar (landscape & portrait) dan halaman "Cover besar" (musDrawCover dipakai bersama). Hanya kode gambar yang berubah.
import os, sys
M = "MUS_SLEEVE_V1"
MB = os.path.join("firmware", "phone", "musicbt_renphone.ino")
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
if not os.path.exists(MB): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % MB)
mb = rd(MB)
if M in mb: print("sudah terpasang (%s)" % M); sys.exit(0)
if "MUS_DISC_V1" not in mb: sys.exit("GAGAL: musicbt_renphone.ino belum punya MUS_DISC_V1.")

# 1) layout landscape: kotak cover 92 px, kolom teks mulai tepat di kanan sampul
mb = sub(mb,
"""    mCovX = 14; mCovY = 48; mCovS = 88;   // COVER_CLEAR_V1: 80 -> 88
    int x0 = mCovX + mCovS + 16, rw = W - 12 - x0;""",
"""    mCovS = 92; mCovY = 47;               // MUS_SLEEVE_V1: kotak komposisi (sampul + piringan di atasnya)
    int slv = mCovS * 66 / 100;           // sisi sampul; kotak digeser supaya sampul rata dengan margin kiri 14
    mCovX = 14 - (mCovS - slv) / 2;
    int x0 = 14 + slv + 16, rw = W - 12 - x0;""", "layout landscape")

# 2) musDrawDisc: parameter halo (tanpa default arg -- aman utk prototype arduino-cli)
mb = sub(mb,
"static void musDrawDisc(LGFX_Sprite& s, int cx, int cy, int R, bool playing, uint32_t hsh) {",
"static void musDrawDisc(LGFX_Sprite& s, int cx, int cy, int R, bool playing, uint32_t hsh, bool halo) {   // MUS_SLEEVE_V1: halo=false -> tanpa cahaya aksen", "signature disc")
mb = sub(mb,
"""  nyxAaCircle(s, cx, cy, R + 6, blend565(T().bg, acc, playing ? 22 : 10));            // cahaya aksen tipis di sekeliling
  nyxAaCircle(s, cx, cy, R + 3, blend565(T().bg, acc, playing ? 38 : 18));
""",
"""  if (halo) {
    nyxAaCircle(s, cx, cy, R + 6, blend565(T().bg, acc, playing ? 22 : 10));          // cahaya aksen tipis di sekeliling
    nyxAaCircle(s, cx, cy, R + 3, blend565(T().bg, acc, playing ? 38 : 18));
  }
""", "halo disc")

# 3) musDrawCover diganti: piringan dulu, sampul menimpa di depannya
a = mb.find("static void musDrawCover(LGFX_Sprite& s, bool playing, const char* title) {   // MUS_DISC_V1")
b = mb.find("static void musDrawEq(")
if a < 0 or b < 0 or b < a: sys.exit("GAGAL: blok musDrawCover tidak ditemukan.")
NEW = r'''// MUS_SLEEVE_V1: sampul album persegi di depan, piringan hitam menyembul dari atasnya (gaya mockup vinyl).
// Urutan gambar: piringan (label = cover, berputar) -> sampul menimpa separuh bawah piringan.
static void musDrawSleeve(LGFX_Sprite& s, int x, int y, int sl, uint16_t lc) {
  if (musCoverReady) {
    LGFX_Sprite* cv = musCvP[musCoverCur];
    if (cv->width() == MUS_COVER_SZ) {                                                 // cover asli memenuhi sampul
      float z = (float)sl / MUS_COVER_SZ;
      cv->pushRotateZoom(&s, x + sl / 2.0f, y + sl / 2.0f, 0.0f, z, z);
      nyxAaRRRing(s, x - 1, y - 1, sl + 2, sl + 2, 2, musLn());
      return;
    }
  }
  const uint16_t INK = MUS_RGB(22, 22, 26);                                            // tanpa cover: sampul gelap + pendar warna label
  const uint16_t LIN = blend565(INK, 0xFFFF, 150);
  nyxAaRR(s, x, y, sl, sl, 2, INK);
  s.setClipRect(x, y, sl, sl);
  nyxAaCircle(s, x + sl * 88 / 100, y + sl * 96 / 100, sl * 52 / 100, blend565(INK, lc, 70));
  nyxAaCircle(s, x + sl * 88 / 100, y + sl * 96 / 100, sl * 32 / 100, blend565(INK, lc, 130));
  s.clearClipRect();
  s.fillRect(x + sl / 10, y + sl * 34 / 100, sl * 62 / 100, 1, LIN);                   // garis tipis ala poster
  s.fillRect(x + sl / 10, y + sl * 46 / 100, sl * 36 / 100, 1, LIN);
  int ax = x + sl * 84 / 100, ay = y + sl * 16 / 100, al = sl * 10 / 100 + 2;          // panah kecil kanan atas
  s.drawLine(ax - al, ay + al, ax, ay, LIN);
  s.drawLine(ax - al, ay, ax, ay, LIN);
  s.drawLine(ax, ay, ax, ay + al, LIN);
  nyxAaRRRing(s, x - 1, y - 1, sl + 2, sl + 2, 2, musLn());
}

static void musDrawCover(LGFX_Sprite& s, bool playing, const char* title) {   // MUS_SLEEVE_V1
  uint32_t now = millis();
  float dt = musAnimMs ? (float)(now - musAnimMs) * 0.001f : 0.f;
  musAnimMs = now;
  if (dt > 0.25f) dt = 0.25f;
  if (playing) { musDiscAng += dt * 80.f; if (musDiscAng >= 360.f) musDiscAng -= 360.f; }   // ~4,5 dtk per putaran; berhenti saat jeda
  uint32_t hsh = 5381;
  for (const char* q = title; *q; q++) hsh = hsh * 33 + (uint8_t)*q;
  int S = mCovS;                                                                       // kotak komposisi (tinggi = sampul + piringan yg menyembul)
  int sl = S * 66 / 100; if (sl < 24) sl = 24;                                         // sisi sampul
  int sx = mCovX + (S - sl) / 2, sy = mCovY + S - sl;                                  // sampul rata bawah kotak, di tengah
  int R = sl * 46 / 100;                                                               // piringan sedikit lebih kecil dari sampul
  int dcx = sx + sl / 2, dcy = sy - sl * 5 / 100;                                      // pusat piringan sedikit di atas tepi atas sampul
  musDrawDisc(s, dcx, dcy, R, playing, hsh, false);
  musDrawSleeve(s, sx, sy, sl, MUS_CVPAL[hsh % 8]);
}

'''
mb = mb[:a] + NEW + mb[b:]
if CHECK: print("OK: semua anchor ketemu (belum ditulis)."); sys.exit(0)
wr(MB, mb)
print("terpasang %s -> %s" % (M, MB))
