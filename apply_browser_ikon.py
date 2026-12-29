#!/usr/bin/env python3
# BRW_IKON_V1: ikon garis halus di Browser. Pasang SESUDAH apply_browser_baca.py.
import sys
APP = "firmware/phone/browser_renphone.ino"
s = open(APP, encoding="utf-8").read()
if "BRW_IKON_V1" in s: sys.exit("sudah terpasang")
if "BRW_BACA_V1" not in s: sys.exit("pasang apply_browser_baca.py dulu")

def rep(old, new):
    global s
    if s.count(old) != 1: sys.exit("gagal, tidak ada yang diubah: " + old[:80])
    s = s.replace(old, new)
def cut(a, b, new):                       # ganti dari a sampai tepat sebelum b
    global s
    if s.count(a) != 1: sys.exit("gagal, tidak ada yang diubah: " + a[:80])
    i = s.index(a); j = s.find(b, i)
    if j < 0: sys.exit("gagal, tidak ada yang diubah: " + b[:80])
    s = s[:i] + new + s[j:]

# ---- set ikon: goresan pada kisi -8..8, P = angkat pena ----
P = 127
ICONS = {
 "BACK":   [3,-7, -4,0, 3,7],
 "FWD":    [-3,-7, 4,0, -3,7],
 "HOME":   [-8,-1, 0,-8, 8,-1, P,0, -6,-2, -6,7, 6,7, 6,-2, P,0, -2,7, -2,2, 2,2, 2,7],
 "LINK":   [-1,-3, 3,-7, 7,-3, 3,1, 1,1, P,0, 1,3, -3,7, -7,3, -3,-1, -1,-1],
 "GO":     [-6,0, 6,0, P,0, 1,-5, 6,0, 1,5],
 "RELOAD": [6,-3, 3,-6, -2,-6, -6,-3, -7,1, -4,5, 0,7, 4,5, 6,2, P,0, 7,-8, 6,-3, 1,-4],
 "LOCK":   [-5,-1, 5,-1, 5,7, -5,7, -5,-1, P,0, -3,-1, -3,-5, -1,-7, 1,-7, 3,-5, 3,-1],
 "WARN":   [0,-7, 8,7, -8,7, 0,-7, P,0, 0,-2, 0,2, P,0, 0,5, 0,5],
 "MARK":   [-5,-7, 5,-7, 5,8, 0,4, -5,8, -5,-7],
 "TEXT":   [-8,6, -4,-6, 0,6, P,0, -6,2, -2,2, P,0, 3,6, 6,-1, 8,6, P,0, 4,4, 7,4],
 "UP":     [0,7, 0,-3, P,0, -5,1, 0,-4, 5,1, P,0, -6,-7, 6,-7],
 "BOOK":   [0,-5, -3,-7, -8,-6, -8,6, -3,5, 0,7, 3,5, 8,6, 8,-6, 3,-7, 0,-5, 0,7],
 "THEME":  [0,-7, 5,-5, 7,0, 5,5, 0,7, -5,5, -7,0, -5,-5, 0,-7, 0,7, P,0, 3,-4, 3,4],
 "EXIT":   [1,-7, -7,-7, -7,7, 1,7, P,0, -2,0, 7,0, P,0, 3,-4, 7,0, 3,4],
 "SEARCH": [-2,-7, 2,-5, 3,-1, 1,3, -2,4, -6,2, -7,-1, -6,-5, -2,-7, P,0, 1,3, 7,8],
 "NEWS":   [-7,-7, 7,-7, 7,7, -7,7, -7,-7, P,0, -4,-3, 4,-3, P,0, -4,1, 4,1, P,0, -4,4, 1,4],
 "CLOUD":  [-4,6, -7,4, -7,1, -4,-1, -3,-5, 1,-6, 4,-3, 4,-1, 7,0, 8,3, 5,6, -4,6],
}
# kisi dihaluskan 4x supaya lengkungan bulat mulus
import math
ICONS = {n: [v if v == P else v * 4 for v in p] for n, p in ICONS.items()}
def arc(cx, cy, r, a0, a1, step=18):
    out = []
    for k in range(int((a1 - a0) / step) + 1):
        a = math.radians(a0 + k * step)
        out += [round((cx + r * math.cos(a)) * 4), round((cy + r * math.sin(a)) * 4)]
    return out
up = [P, 0]
ICONS["SEARCH"] = arc(-2, -2, 5.5, 0, 360) + up + [8, 8, 30, 30]
ICONS["THEME"]  = arc(0, 0, 7.2, 0, 360) + up + [0, -29, 0, 29] + up + [12, -16, 12, 16]
ICONS["RELOAD"] = arc(0, 0, 6.6, 0, 306) + up + [round(6.6*4*math.cos(math.radians(306)))-12, round(6.6*4*math.sin(math.radians(306))), round(6.6*4*math.cos(math.radians(306))), round(6.6*4*math.sin(math.radians(306)))] + [round(6.6*4*math.cos(math.radians(306))), round(6.6*4*math.sin(math.radians(306)))-12]
ICONS["CLOUD"]  = arc(-4, 2, 4, 90, 270) + arc(0, -1, 5, 198, 342) + arc(4.5, 2.5, 3.5, 270, 450) + [-16, 24]

code = "// BRW_IKON_V1: ikon garis (ujung bulat, anti-alias) pada kisi -8..8\n"
code += "enum { " + ", ".join("BI_" + n for n in ICONS) + " };\n"
for n, p in ICONS.items():
    code += "static const int8_t bi_%s[] = {%s};\n" % (n, ",".join(map(str, p)))
code += "static const int8_t* const BI_PTS[] = {%s};\n" % ",".join("bi_" + n for n in ICONS)
code += "static const uint8_t BI_LEN[] = {%s};\n" % ",".join("sizeof(bi_%s)" % n for n in ICONS)
code += """static void brwIcon(LGFX_Sprite& s, int id, int cx, int cy, float sc, uint16_t col, float r = 0.9f) {
  const int8_t* p = BI_PTS[id];
  sc *= 0.25f;
  for (int i = 0; i + 3 < BI_LEN[id]; i += 2) {
    if (p[i] == 127 || p[i + 2] == 127) continue;
    s.drawWideLine(cx + p[i] * sc, cy + p[i + 1] * sc, cx + p[i + 2] * sc, cy + p[i + 3] * sc, r, col);
  }
}

"""
rep("static void brwDrawHome(LGFX_Sprite& s) {", code + "static void brwDrawHome(LGFX_Sprite& s) {")

# ---- beranda: 4 pintasan pakai ikon (Wikipedia tetap huruf W) ----
rep("    brwText(s, x, y - 4, ini, T().text, tile);",
"""    if (i == 1) brwIcon(s, BI_SEARCH, x, y, 0.8f, T().text);
    else if (i == 2) brwIcon(s, BI_NEWS, x, y, 0.8f, T().text);
    else if (i == 3) brwIcon(s, BI_CLOUD, x, y, 0.85f, T().text);
    else brwText(s, x, y - 4, ini, T().text, tile);""")

# ---- kotak alamat: gembok / peringatan, buka, muat ulang ----
cut("  if (page && !typing) {", "  char q[BRW_URL_LEN];",
"""  if (page && !typing) {                                       // gembok = https, segitiga merah = http
    const bool plain = !strncasecmp(brwUrl, "http://", 7);
    brwIcon(s, plain ? BI_WARN : BI_LOCK, 20, 37, 0.65f, plain ? T().danger : T().subtext, 0.7f);
    tx = 31;
  } else { brwIcon(s, BI_SEARCH, 20, 37, 0.65f, T().subtext, 0.7f); tx = 31; }
""")
cut("  if (typing) { s.fillSmoothCircle(cx, cy, 10, T().accent);", "}\n\nstatic void brwDrawProgress",
"""  if (typing) { s.fillSmoothCircle(cx, cy, 11, T().accent); brwIcon(s, BI_GO, cx, cy, 0.8f, T().bg); }
  else if (page) brwIcon(s, BI_RELOAD, cx, cy, 0.85f, T().text);
""")

# ---- toolbar bawah ----
cut("    if (i < 2) {\n      uint16_t c = (i == 0", "  nyxAaRR(s, SCR_W / 2 - 48, SCR_H - 6",
"""    if (i < 2) brwIcon(s, i == 0 ? BI_BACK : BI_FWD, x, cy, 1.0f, (i == 0 ? cb : cf) ? T().text : dim, 1.1f);
    else if (i == 2) {
      if (brwHome) nyxAaRR(s, x - 17, cy - 13, 34, 26, 13, blend565(T().surface, T().accent, 60));
      brwIcon(s, BI_HOME, x, cy, 1.0f, brwHome ? T().accent : T().text);
    } else if (i == 3) {                                       // tautan + jumlahnya
      const uint16_t c = brwMode == 2 ? T().accent : (brwLinkN && !brwHome ? T().text : dim);
      brwIcon(s, BI_LINK, x - 4, cy, 1.0f, c);
      if (brwLinkN && !brwHome) { char n[6]; snprintf(n, sizeof n, "%d", brwLinkN > 99 ? 99 : brwLinkN); brwStr(s, x + 6, cy + 1, n, c, T().surface); }
    } else for (int k = -1; k <= 1; k++) s.fillSmoothCircle(x + k * 7, cy, 2, brwMenu ? T().accent : T().text);
  }
""")

# ---- menu: ikon di kiri label ----
rep('    brwText(s, x + cw / 2, y + 10, RPTR(lab[i]), i == 7 ? T().danger : T().text, blend565(T().bg, T().text, 30));',
"""    static const uint8_t ic[8] = { BI_MARK, BI_TEXT, BI_UP, BI_RELOAD, BI_HOME, BI_BOOK, BI_THEME, BI_EXIT };
    const uint16_t c = i == 7 ? T().danger : T().text;
    brwIcon(s, ic[i], x + 17, y + 15, 0.75f, c, 0.8f);
    brwStr(s, x + 32, y + 10, RPTR(lab[i]), c, blend565(T().bg, T().text, 30));""")
open(APP, "w", encoding="utf-8").write(s)
print("OK:", APP)

if "--pratinjau" in sys.argv:
    from PIL import Image, ImageDraw
    S = 24; names = list(ICONS)
    im = Image.new("RGB", (6 * 40 * S // 4, 3 * 40 * S // 4), (18, 18, 20)); d = ImageDraw.Draw(im)
    for k, n in enumerate(names):
        cx, cy = (k % 6 * 40 + 20) * S // 4, (k // 6 * 40 + 20) * S // 4
        p = ICONS[n]; w = int(1.8 * S / 2)
        for i in range(0, len(p) - 3, 2):
            if P in (p[i], p[i + 2]): continue
            a = (cx + p[i] * S // 8, cy + p[i+1] * S // 8); b = (cx + p[i+2] * S // 8, cy + p[i+3] * S // 8)
            d.line([a, b], fill=(232, 232, 236), width=w)
            for q in (a, b): d.ellipse([q[0]-w//2, q[1]-w//2, q[0]+w//2, q[1]+w//2], fill=(232, 232, 236))
    im.resize((im.width // 4, im.height // 4), Image.LANCZOS).save("/mnt/user-data/outputs/pratinjau_ikon.png")
