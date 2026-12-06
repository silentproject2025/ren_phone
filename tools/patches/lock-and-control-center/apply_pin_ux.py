#!/usr/bin/env python3
# apply_pin_ux.py -- LC_UX_V2  (target: firmware/phone/lockcred_renphone.ino, CHANGELOG.md)
# Penyegaran UI/UX papan PIN:
#  1) PIN salah: titik PIN berubah merah dan bergetar ke samping ~0,45 dtk (dulu hanya teks kecil di bawah judul)
#  2) tombol Hapus: ikon backspace (bukan teks), redup kalau PIN masih kosong
#  3) tahan Hapus ~0,6 dtk = hapus semua digit sekaligus (getar singkat sebagai tanda)
# Pola, menu Kunci Layar, dan logika hash/kunci tidak berubah.
# Jalankan dari root repo:  python3 apply_pin_ux.py
import os, sys
LC = os.path.join("firmware", "phone", "lockcred_renphone.ino")
CL = "CHANGELOG.md"
for p in (LC, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
s = open(LC, encoding="utf-8", newline="").read()
cl = open(CL, encoding="utf-8", newline="").read()
if "LC_UX_V2" in s: print("sudah terpasang"); sys.exit(0)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

s = sub(s, "static bool     lcPatDown = false;\n",
"static bool     lcPatDown = false;\n"
"static unsigned long lcShakeMs = 0, lcPressMs = 0;   // LC_UX_V2: awal animasi PIN salah / awal tekan tombol Hapus\n"
"static bool     lcClrDone = false;                   // LC_UX_V2: tahan-Hapus sudah menghapus semua\n", "statics")

s = sub(s, "    lcSetMsg(b, true);\n  }\n}\nstatic void lcUnlock() {",
"    lcSetMsg(b, true);\n  }\n  lcShakeMs = millis(); if (!lcShakeMs) lcShakeMs = 1;   // LC_UX_V2: titik merah + getar\n}\nstatic void lcUnlock() {", "lcWrong")

s = sub(s, "  static uint32_t lastSec = 0;",
"  if (lcShakeMs) { if (now - lcShakeMs >= 450) lcShakeMs = 0; needRedraw = true; }   // LC_UX_V2: animasi PIN salah\n  static uint32_t lastSec = 0;", "shake tick")

s = sub(s, "  if (!newT) return;\n  for (int i = 0; i < 12; i++) {\n    if (i == 9) continue;\n    int cx, cy, r; lcKeyGeom(i, cx, cy, r);\n    int dx = tx - cx",
"  if (!newT) {   // LC_UX_V2: tahan Hapus ~0,6 dtk = hapus semua\n"
"    if (lcPress == 11 && lcLen && !lcClrDone && now - lcPressMs > 600) { lcLen = 0; lcBuf[0] = 0; lcClrDone = true; vibTap(); needRedraw = true; }\n"
"    return;\n  }\n"
"  for (int i = 0; i < 12; i++) {\n    if (i == 9) continue;\n    int cx, cy, r; lcKeyGeom(i, cx, cy, r);\n    int dx = tx - cx", "hold clear")
s = sub(s, "    if (i == 11) { if (lcLen) { lcBuf[--lcLen] = 0; vibTap(); } }",
"    if (i == 11) { lcPressMs = now; lcClrDone = false; if (lcLen) { lcBuf[--lcLen] = 0; vibTap(); } }", "press hapus")

s = sub(s,
"    for (int i = 0; i < n; i++) {\n      if (i < lcLen) nyxAaCircle(s, x0 + i * sp, 56, 5, fg);\n      else           nyxAaCircleRing(s, x0 + i * sp, 56, 5, fg2);\n    }\n",
"    unsigned long shT = lcShakeMs ? millis() - lcShakeMs : 9999UL;   // LC_UX_V2\n"
"    bool shk = shT < 450UL;\n"
"    int shOff = shk ? (int)(sinf(shT * 0.045f) * 9.0f * (1.0f - shT / 450.0f)) : 0;\n"
"    for (int i = 0; i < n; i++) {\n"
"      int pdx = x0 + i * sp + shOff;\n"
"      if (shk)            nyxAaCircle(s, pdx, 56, 5, T().danger);\n"
"      else if (i < lcLen) nyxAaCircle(s, pdx, 56, 5, fg);\n"
"      else                nyxAaCircleRing(s, pdx, 56, 5, fg2);\n"
"    }\n", "dots")

s = sub(s,
"      if (i == 11) {\n        const char* t = RPTR(\"Hapus\");\n        s.setTextSize(1); s.setTextColor(tc); s.setCursor(cx - s.textWidth(t) / 2, cy - 4); s.print(t);\n      } else {",
"      if (i == 11) {   // LC_UX_V2: ikon backspace, redup kalau kosong\n"
"        uint16_t ic = (lcLen || pr) ? tc : fg2;\n"
"        int ax = cx - 12, bx2 = cx - 4, rx = cx + 12, ty2 = cy - 8, by2 = cy + 8;\n"
"        s.drawLine(ax, cy, bx2, ty2, ic); s.drawLine(bx2, ty2, rx, ty2, ic); s.drawLine(rx, ty2, rx, by2, ic);\n"
"        s.drawLine(rx, by2, bx2, by2, ic); s.drawLine(bx2, by2, ax, cy, ic);\n"
"        s.drawLine(cx - 1, cy - 4, cx + 7, cy + 4, ic); s.drawLine(cx + 7, cy - 4, cx - 1, cy + 4, ic);\n"
"      } else {", "backspace icon")

cl = sub(cl, "## Unreleased\n",
"## Unreleased\n"
"- Improved: PIN pad UI/UX (LC_UX_V2). A wrong PIN now turns the PIN dots red and shakes them sideways for about 0.45 s instead of only showing small text. The delete key is a backspace icon (dimmed while the PIN is empty), and holding it for about 0.6 s clears every digit at once. Pattern lock, the lock menu and the hash/lockout logic are unchanged. Not yet compiled or tested on a device. Script: `apply_pin_ux.py`\n", "changelog")
open(LC, "w", encoding="utf-8", newline="").write(s)
open(CL, "w", encoding="utf-8", newline="").write(cl)
print("OK: LC_UX_V2 terpasang.")
