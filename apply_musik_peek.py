#!/usr/bin/env python3
"""MUS_DOMHUE_V1 + GAL_PEEK_V1. Jalankan dari root repo: python apply_musik_peek.py"""
import re, sys, pathlib

P = pathlib.Path("firmware/phone")
files = {n: (P / n).read_text(encoding="utf-8", errors="surrogateescape")
         for n in ("phone.ino", "musicbt_renphone.ino", "gallery_renphone.ino")}

if "GAL_PEEK_V1" in files["gallery_renphone.ino"]:
    sys.exit("Patch sudah terpasang.")

def sub(name, old, new, count=1):
    n = files[name].count(old)
    if n != count:
        sys.exit(f"GAGAL: {name}: anchor ketemu {n}x (harus {count}x): {old[:60]!r}\nTidak ada file yang diubah.")
    files[name] = files[name].replace(old, new)

M, H, G = "musicbt_renphone.ino", "phone.ino", "gallery_renphone.ino"

# ---- 2. warna sampul: hue dominan (bukan rata-rata yang cenderung kusam) ----
tint = '''static uint16_t musAvgTint(LGFX_Sprite* sp) {   // MUS_DOMHUE_V1: hue dominan sampul
  if (!sp || (int)sp->getColorDepth() != 16 || !sp->getBuffer()) return 0;
  const uint16_t* px = (const uint16_t*)sp->getBuffer();
  int w = sp->width(), h = sp->height();
  AccHue a; accHueInit(a);
  for (int yy = 2; yy < h; yy += 4) for (int xx = 2; xx < w; xx += 4) {
    uint16_t v = px[yy * w + xx];
    accHueAdd(a, (uint16_t)((v >> 8) | (v << 8)));               // buffer sprite = big-endian
  }
  float hue = 0;
  if (!accHueDominant(a, hue)) return 0;                          // abu-abu -> aksen tema
  return accMake(hue, false, false);
}
'''
pat = re.compile(r"static uint16_t musAvgTint\(LGFX_Sprite\* sp\) \{.*?\n\}\n", re.S)
if len(pat.findall(files[M])) != 1:
    sys.exit("GAGAL: musAvgTint tidak ketemu. Tidak ada file yang diubah.")
files[M] = pat.sub(lambda _: tint, files[M])

sub(M, "bool homeMusCoverDraw(LGFX_Sprite& s, int x, int y, int size) {",
'''uint16_t homeMusAccent(uint16_t fallback) {   // MUS_DOMHUE_V1
  return (musStarted && musLoaded && musCoverReady && musCoverTint) ? musAcc() : fallback;
}
bool homeMusCoverDraw(LGFX_Sprite& s, int x, int y, int size) {''')

sub(H, "bool homeMusCoverDraw(LGFX_Sprite& s,int x,int y,int size); // MUS_COVER_V2",
"uint16_t homeMusAccent(uint16_t fallback); // MUS_DOMHUE_V1\nbool homeMusCoverDraw(LGFX_Sprite& s,int x,int y,int size); // MUS_COVER_V2")
sub(H, "bentoTint(T().accent2,70),224)", "bentoTint(homeMusAccent(T().accent2),70),224)")
sub(H, "if(has) nyxAaCircle(s, plp, by, 11, T().accent);",
       "if(has) nyxAaCircle(s, plp, by, 11, homeMusAccent(T().accent));")

# ---- 4. peek foto: tahan thumbnail ----
decl = re.search(r"^static int\s+galPressIdx = -1;.*$", files[G], re.M)
if not decl:
    sys.exit("GAGAL: deklarasi galPressIdx tidak ketemu. Tidak ada file yang diubah.")
sub(G, decl.group(0), decl.group(0) + '''
static bool          galPeek = false;    // GAL_PEEK_V1: pratinjau melayang selama ditahan
static unsigned long galPressT = 0;''')

# reset di semua tempat yang membatalkan sentuhan
files[G] = files[G].replace("galPtrDown = false; galPressIdx = -1;", "galPtrDown = false; galPressIdx = -1; galPeek = false;")
sub(G, "static void galBack() {\n  galPtrDown = false;", "static void galBack() {\n  galPtrDown = false; galPeek = false;")

head, mark, tail = files[G].partition("static void galDrawGrid(LGFX_Sprite& s) {")
END = "    nyxAaRR(s, SCR_W - 3, ty, 2, th, 1, T().divider);\n  }\n}"
if not mark or END not in tail:
    sys.exit("GAGAL: galDrawGrid tidak ketemu. Tidak ada file yang diubah.")
files[G] = head + mark + tail.replace(END, '''    nyxAaRR(s, SCR_W - 3, ty, 2, th, 1, T().divider);
  }
  if (galPeek && galViewReady && galViewW > 0 && galViewH > 0) {   // GAL_PEEK_V1
    float zx = SCR_W * 0.84f / galViewW, zy = SCR_H * 0.72f / galViewH;
    float z = zx < zy ? zx : zy; if (z > 1.0f) z = 1.0f;
    int w = (int)(galViewW * z), h = (int)(galViewH * z);
    int x = (SCR_W - w) / 2, y = (SCR_H - h) / 2;
    s.fillRectAlpha(0, 0, SCR_W, SCR_H, 160, 0x0000);
    s.setClipRect(x, y, w, h);
    galView.pushRotateZoom(&s, SCR_W * 0.5f, SCR_H * 0.5f, 0.0f, z, z);
    s.clearClipRect();
    s.drawRoundRect(x - 1, y - 1, w + 2, h + 2, 4, T().divider);
  }
}''', 1)

sub(G, "  if (touched) {\n    if (!wasT) {\n      galPtrDown = (ty >= galTop && ty <= galBot);",
'''  if (galPeek) {                       // GAL_PEEK_V1: lepas jari = tutup, tanpa membuka foto
    if (!touched) { galPeek = false; galPtrDown = false; galPressIdx = -1; needRedraw = true; }
    return;
  }
  if (touched && wasT && galPtrDown && !galPtrDrag && galMode == GM_GRID && !ownerPickActive()
      && galPressIdx >= 0 && galPressIdx < galItemCount && galItems[galPressIdx].kind != 2
      && abs(tx - galPtrSx) <= 8 && abs(ty - galPtrSy) <= 8 && millis() - galPressT >= 420) {
    galViewIdx = galPressIdx;
    galDecodeCurrent();                // cache Luckfox kalau ada, kalau tidak decode biasa
    if (galViewReady) { galPeek = true; vibTap(); }
    else { galPtrDown = false; galPressIdx = -1; }
    needRedraw = true;
    return;
  }
  if (touched) {
    if (!wasT) {
      galPressT = millis();
      galPtrDown = (ty >= galTop && ty <= galBot);''')

for n, t in files.items():
    (P / n).write_text(t, encoding="utf-8", errors="surrogateescape")
print("OK: MUS_DOMHUE_V1 + GAL_PEEK_V1 terpasang.")
