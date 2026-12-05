#!/usr/bin/env python3
# apply_lock_menu.py -- LC_MENU_V1  (target: firmware/phone/lockcred_renphone.ino, CHANGELOG.md)
# Menu "Kunci Layar" (Tanpa Kunci / PIN / Pola / Batal) disamakan dgn gaya papan PIN baru:
# panel kaca dengan cincin tipis, tombol pil dengan cincin, "Batal" jadi tombol hantu (hanya cincin + teks redup).
# Posisi dan area sentuh tidak berubah.
# Jalankan dari root repo:  python3 apply_lock_menu.py
import os, sys
LC = os.path.join("firmware", "phone", "lockcred_renphone.ino")
CL = "CHANGELOG.md"
for p in (LC, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
s = open(LC, encoding="utf-8", newline="").read()
cl = open(CL, encoding="utf-8", newline="").read()
if "LC_MENU_V1" in s: print("sudah terpasang"); sys.exit(0)
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n"); cl = cl.replace("\r\n", "\n")
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

s = sub(s,
"    drawGlassPanel(s, px, py, pw, ph, 18, T().surface, 235);\n",
"    drawGlassPanel(s, px, py, pw, ph, 18, T().surface, 235);\n"
"    nyxAaRRRing(s, px, py, pw, ph, 18, blend565(T().surface, T().text, 40));   // LC_MENU_V1: cincin tipis\n", "panel")

s = sub(s,
"      nyxAaRR(s, bx, by, bw, bh, 12, c);\n",
"      if (i < 3) nyxAaRR(s, bx, by, bw, bh, bh / 2, c);                            // LC_MENU_V1: pil; Batal = tombol hantu\n"
"      nyxAaRRRing(s, bx, by, bw, bh, bh / 2, blend565(c, cur ? (uint16_t)0xFFFF : T().text, 50));\n", "tombol")

s = sub(s,
"      s.setTextColor(cur ? appIconInk(T().accent) : T().text);\n",
"      s.setTextColor(cur ? appIconInk(T().accent) : (i == 3 ? T().subtext : T().text));   // LC_MENU_V1\n", "teks")

m = "## Unreleased\n"
if m not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(m, m + "- Improved: the lock-type menu (None / PIN / Pattern / Cancel) matches the new PIN pad look (LC_MENU_V1): glass panel with a thin ring, pill buttons with rings, and Cancel as a ghost button. Positions and touch areas unchanged. Not yet compiled or tested on a device. Script: `apply_lock_menu.py`\n", 1)
open(LC, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
open(CL, "w", encoding="utf-8", newline="").write(cl.replace("\n", nl))
print("OK: LC_MENU_V1 terpasang")
