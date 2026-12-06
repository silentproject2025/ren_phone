#!/usr/bin/env python3
# apply_pin_modern.py -- LC_UI_V3  (target: firmware/phone/lockcred_renphone.ino, CHANGELOG.md)
# Tampilan baru papan PIN (butuh LC_UX_V2 / apply_pin_ux.py sudah terpasang):
#  1) tombol angka: kaca tembus + cincin tipis, ditekan = isi aksen + halo; huruf kecil (ABC, DEF, ...) di bawah angka
#     kalau tombolnya cukup besar (layar portrait)
#  2) titik PIN: berada di dalam kapsul kaca; kosong = titik kecil, terisi = titik besar; PIN salah = kapsul memerah
#  3) tombol Batal: teks polos (tanpa kapsul); Lanjut tetap kapsul aksen
#  4) pola: tiap titik punya cincin halus, biar serasi dengan papan PIN
# Posisi tombol / area sentuh TIDAK berubah (lcKeyGeom, hit-test sama), logika hash/kunci tidak disentuh.
# Jalankan dari root repo:  python3 apply_pin_modern.py
import os, sys
LC = os.path.join("firmware", "phone", "lockcred_renphone.ino")
CL = "CHANGELOG.md"
for p in (LC, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
s = open(LC, encoding="utf-8", newline="").read()
cl = open(CL, encoding="utf-8", newline="").read()
if "LC_UI_V3" in s: print("sudah terpasang"); sys.exit(0)
if "LC_UX_V2" not in s: sys.exit("GAGAL: jalankan apply_pin_ux.py dulu (LC_UX_V2 belum ada).")
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n"); cl = cl.replace("\r\n", "\n")
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

# 1) warna tambahan
s = sub(s,
"  const uint16_t keyBg  = lcGate ? blend565(0x0000, 0xFFFF, 45) : T().surface2;\n",
"  const uint16_t keyBg  = lcGate ? blend565(0x0000, 0xFFFF, 45) : T().surface2;\n"
"  const uint16_t keyRing = lcGate ? blend565(0x0000, 0xFFFF, 95) : blend565(T().surface2, T().text, 45);   // LC_UI_V3\n"
"  const uint16_t dotBg   = lcGate ? blend565(0x0000, 0xFFFF, 34) : T().surface2;                           // LC_UI_V3\n", "warna")

# 2) Batal = teks polos
s = sub(s,
"  lcPill(s, 8, 8, 60, RPTR(\"Batal\"), pillBg, fg);\n",
"  s.setTextSize(1); s.setTextColor(fg2); s.setCursor(14, 16); s.print(RPTR(\"Batal\"));   // LC_UI_V3: teks polos (area sentuh tetap 8,8,60x24)\n", "batal")

# 3) titik PIN di kapsul
s = sub(s,
"    for (int i = 0; i < n; i++) {\n"
"      int pdx = x0 + i * sp + shOff;\n"
"      if (shk)            nyxAaCircle(s, pdx, 56, 5, T().danger);\n"
"      else if (i < lcLen) nyxAaCircle(s, pdx, 56, 5, fg);\n"
"      else                nyxAaCircleRing(s, pdx, 56, 5, fg2);\n"
"    }\n",
"    {   // LC_UI_V3: kapsul kaca di belakang titik, memerah kalau PIN salah\n"
"      int pw = n * sp + 24, px0 = SCR_W / 2 - pw / 2;\n"
"      nyxAaRR(s, px0, 46, pw, 20, 10, shk ? blend565(dotBg, T().danger, 90) : dotBg);\n"
"    }\n"
"    for (int i = 0; i < n; i++) {\n"
"      int pdx = x0 + i * sp + shOff;\n"
"      if (shk)            nyxAaCircle(s, pdx, 56, 5, T().danger);\n"
"      else if (i < lcLen) nyxAaCircle(s, pdx, 56, 5, fg);\n"
"      else                nyxAaCircle(s, pdx, 56, 2, fg2);\n"
"    }\n", "titik")

# 4) tombol angka
s = sub(s,
"      bool pr = (lcPress == i);\n"
"      nyxAaCircle(s, cx, cy, r, pr ? T().accent : keyBg);\n",
"      bool pr = (lcPress == i);\n"
"      if (pr) nyxAaCircleRing(s, cx, cy, r + 3, blend565(keyBg, T().accent, 140));   // LC_UI_V3: halo saat ditekan\n"
"      nyxAaCircle(s, cx, cy, r, pr ? T().accent : keyBg);\n"
"      if (!pr) nyxAaCircleRing(s, cx, cy, r, keyRing);                               // LC_UI_V3: cincin tipis\n", "tombol")

s = sub(s,
"        s.setTextSize(2); s.setTextColor(tc); s.setCursor(cx - s.textWidth(d) / 2, cy - 8); s.print(d); s.setTextSize(1);\n",
"        static const char* const LC_ABC[10] = { \"\", \"\", \"ABC\", \"DEF\", \"GHI\", \"JKL\", \"MNO\", \"PQRS\", \"TUV\", \"WXYZ\" };   // LC_UI_V3\n"
"        bool lt = (r >= 22);   // huruf kecil hanya kalau tombolnya cukup besar\n"
"        s.setTextSize(2); s.setTextColor(tc); s.setCursor(cx - s.textWidth(d) / 2, cy - (lt ? 13 : 8)); s.print(d); s.setTextSize(1);\n"
"        if (lt && d[0] >= '2' && d[0] <= '9') {\n"
"          const char* ab = LC_ABC[d[0] - '0'];\n"
"          s.setTextColor(pr ? tc : fg2); s.setCursor(cx - s.textWidth(ab) / 2, cy + 5); s.print(ab);\n"
"        }\n", "angka")

# 5) pola: cincin halus di titik kosong
s = sub(s,
"      else             nyxAaCircle(s, NX(n), NY(n), 6, fg2);\n",
"      else             { nyxAaCircleRing(s, NX(n), NY(n), 12, keyRing); nyxAaCircle(s, NX(n), NY(n), 5, fg2); }   // LC_UI_V3\n", "pola")

# CHANGELOG
marker = "## Unreleased\n"
if marker not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
entry = ("- Improved: modern PIN pad look (LC_UI_V3). Keys are now translucent glass circles with a thin ring; a pressed key fills with the accent colour and gets a soft halo; "
         "small letters (ABC, DEF, ...) show under the digits when the keys are big enough (portrait). The PIN dots sit inside a glass capsule (empty = small dot, entered = big dot) "
         "and the capsule turns red on a wrong PIN. *Batal* is plain text. Pattern nodes get a faint ring to match. Key positions and touch areas are unchanged, and so is the hash/lockout logic. "
         "Not yet compiled or tested on a device. Script: `apply_pin_modern.py`\n")
cl = cl.replace(marker, marker + entry, 1)

open(LC, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
open(CL, "w", encoding="utf-8", newline="").write(cl.replace("\n", nl))
print("OK: LC_UI_V3 terpasang di", LC)
