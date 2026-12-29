#!/usr/bin/env python3
# UIKIT_V1: ui_kit.h (ikon + teks halus) + Wikipedia gaya Browser.
# Pasang SESUDAH apply_browser_baca.py, _ikon.py, dan _fling.py.
import sys
B = "firmware/phone/browser_renphone.ino"
W = "firmware/phone/wiki_renphone.ino"
PH = "firmware/phone/phone.ino"
K = "firmware/phone/ui_kit.h"
F = {p: open(p, encoding="utf-8").read() for p in (B, W, PH)}
if "UIKIT_V1" in F[W]: sys.exit("sudah terpasang")
for m, p in (("BRW_IKON_V1", B), ("BRW_FLING_V1", PH)):
    if m not in F[p]: sys.exit("pasang patch baca, ikon, dan fling dulu")

def rep(p, old, new, n=1):
    if F[p].count(old) != n: sys.exit("gagal, tidak ada yang diubah: " + old[:90])
    F[p] = F[p].replace(old, new)
def take(a, b):                                    # potong blok [a, b) dari Browser
    s = F[B]; i = s.find(a); j = s.find(b, i)
    if i < 0 or j < 0: sys.exit("gagal, tidak ada yang diubah: " + a)
    F[B] = s[:i] + s[j:]
    return s[i:j]

font = take("// Font halus 6x10", "// teks UI: ASCII")
ikon = take("// BRW_IKON_V1: ikon garis", "static void brwDrawHome")
kit = "// ui_kit.h -- dipakai Browser & Wikipedia (UIKIT_V1)\n#pragma once\n\n" + font + ikon
rep(B, "// teks UI: ASCII", '#include "ui_kit.h"\n\n// teks UI: ASCII')

rep(W, "static float    wkScroll = 0;\n", """static float    wkScroll = 0;
#include "ui_kit.h"                                    // UIKIT_V1
extern bool     rpCatchDrag;
static bool     wkFull = false;
static uint8_t  wkTheme = 0, wkLastLang = 0;
static int      wkAcc = 0;
static char     wkLast[128] EXT_RAM_BSS_ATTR;
static int wkCW()    { int c = (SCR_W - 16) / 6; return c > 62 ? 62 : c; }
static int wkListY() { return wkLast[0] ? 104 : 74; }
static void wkPrefs(bool save) {
  Preferences p; p.begin("wkui", !save);
  if (save) { p.putString("last", wkLast); p.putUChar("lang", wkLastLang); p.putUChar("th", wkTheme); }
  else { strlcpy(wkLast, p.getString("last", "").c_str(), sizeof wkLast); wkLastLang = p.getUChar("lang", 0); wkTheme = p.getUChar("th", 0); }
  p.end();
}
""")
rep(W, "static void wkFreeArticle() {", "static void wkFreeArticle() {\n  wkFull = false;")
rep(W, "wkTitle);\n  wkMode = WKM_ARTICLE; wkMsg[0] = 0;\n", "wkTitle);\n  wkMode = WKM_ARTICLE; wkMsg[0] = 0;\n  strlcpy(wkLast, wkTitle, sizeof wkLast); wkLastLang = wkLang; wkPrefs(true);\n")
rep(W, "static int wkTop()    { return 58; }", "static int wkTop()    { return wkFull && wkMode == 2 /*artikel*/ ? 22 : 58; }".replace("wkMode == 2 /*artikel*/", "wkMode == WKM_ARTICLE"))
rep(W, "static int wkBot()    { return SCR_H - 18; }", "static int wkBot()    { return wkFull && wkMode == WKM_ARTICLE ? SCR_H - 2 : SCR_H - 18; }")
rep(W, "wkLines * 11;", "wkLines * 13;")

# ---- artikel: tema, teks halus, indikator ----
rep(W, "  int cols = (SCR_W - 16) / 6;\n  if (cols != wkCols)", """  const uint16_t bg = wkTheme == 1 ? 0xF75A : wkTheme == 2 ? 0x1082 : T().bg;
  const uint16_t fg = wkTheme == 1 ? 0x41A4 : wkTheme == 2 ? 0xD69A : T().text;
  const uint16_t hd = wkTheme == 1 ? 0x9A20 : wkTheme == 2 ? 0x7D7F : T().accent;
  const int cols = wkCW(), mx = (SCR_W - cols * 6) / 2;
  s.fillRect(0, wkTop(), SCR_W, SCR_H - wkTop(), bg);
  if (cols != wkCols)""")
rep(W, "i++, y += 11) {\n    if (y + 8 < top)", "i++, y += 13) {\n    if (y + 10 < top)")
rep(W, "    s.setTextColor(head ? T().accent : T().text); s.setCursor(8, y); s.print(t);\n  }\n  s.clearClipRect();",
"""    brwSmooth(s, mx, y, t, head ? hd : fg, bg, 1);
  }
  s.clearClipRect();
  const int mxs = wkScrollMax();
  if (mxs > 0) {
    const int view = wkBot() - top, th = max(18, view * view / (view + mxs));
    s.fillRect(SCR_W - 3, top + (int)((view - th) * wkScroll / mxs), 2, th, blend565(bg, fg, 110));
  }""")

# ---- header: sembunyi saat baca, tombol tema, lanjutkan membaca ----
rep(W, "  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);\n  if (wkMode == WKM_HOME) {",
"""  const bool full = wkFull && wkMode == WKM_ARTICLE;
  if (!full) drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  if (wkMode == WKM_HOME) {""")
rep(W, """      s.setTextColor(T().subtext); s.setCursor(12, 62);""", """      if (wkLast[0]) {
        brwIcon(s, BI_BOOK, 20, 73, 0.75f, T().accent, 0.8f);
        s.setTextColor(T().subtext); s.setCursor(34, 60); s.print(RPTR("Lanjutkan membaca"));
        char l[128]; wkJsonStr(wkLast, strlen(wkLast), 0, l, sizeof(l), true, false); ccFitLabel(s, l, sizeof(l), SCR_W - 46);
        s.setTextColor(T().text); s.setCursor(34, 74); s.print(l);
      }
      s.setTextColor(T().subtext); s.setCursor(12, wkListY() - 12);""")
rep(W, "      int y = 74 - (int)wkScroll;\n      s.setClipRect(0, 72, SCR_W, wkBot() - 72);",
"      int y = wkListY() - (int)wkScroll;\n      s.setClipRect(0, wkListY() - 2, SCR_W, wkBot() - wkListY() + 2);")
rep(W, "if (y + 26 > 72 && y < wkBot()) wkRow", "if (y + 26 > wkListY() - 2 && y < wkBot()) wkRow")
rep(W, "    ccFitLabel(s, t, sizeof(t), SCR_W - 28);\n    iosTitle(s, 10, 26, t);",
"""    ccFitLabel(s, t, sizeof(t), SCR_W - 56);
    if (!full) {
      iosTitle(s, 10, 26, t);
      if (wkMode == WKM_ARTICLE) brwIcon(s, BI_THEME, SCR_W - 22, 39, 0.9f, T().text);
    }""")
rep(W, "    } else wkDrawArticle(s);\n  }\n  drawBack(s); drawToast(s);",
"""    } else wkDrawArticle(s);
  }
  if (!full) drawBack(s);
  drawToast(s);""")

# ---- sentuh ----
rep(W, "  wkLoadSaved();\n  needRedraw = true;\n}\n\nvoid wikiExit", "  wkLoadSaved(); wkPrefs(false); wkFull = false;\n  needRedraw = true;\n}\n\nvoid wikiExit")
rep(W, "    } else if (y >= 72 && y < wkBot()) {\n      int i = (y - 74 + (int)wkScroll) / 30;",
"""    } else if (wkLast[0] && y >= 58 && y < 90) {
      vibTap(); wkLang = wkLastLang; wkScroll = 0; char l[128]; strlcpy(l, wkLast, sizeof l); wkOpen(l);
    } else if (y >= wkListY() - 2 && y < wkBot()) {
      int i = (y - wkListY() + (int)wkScroll) / 30;""")
rep(W, "  } else if (wkText && wkImgN && y >= wkTop()", """  } else if (wkMode == WKM_ARTICLE && !wkFull && y >= 24 && y < 56 && x >= SCR_W - 40) {
    wkTheme = (wkTheme + 1) % 3; wkPrefs(true); vibTap();
  } else if (wkText && wkImgN && y >= wkTop()""")
rep(W, "    if (isBack(x, y)) {", "    if (!(wkFull && wkMode == WKM_ARTICLE) && isBack(x, y)) {")
rep(W, "wkDown = true; wkMoved = false; wkPx0 = x;", "wkDown = true; wkMoved = rpCatchDrag; wkAcc = 0; wkPx0 = x;")
rep(W, "(wkBot() - (wkMode == WKM_HOME ? 74 : wkTop() + 4)));", "(wkBot() - (wkMode == WKM_HOME ? wkListY() : wkTop() + 4)));")
rep(W, "      if (wkScroll < 0) wkScroll = 0;\n      needRedraw = true;", """      if (wkScroll < 0) wkScroll = 0;
      if (wkMode == WKM_ARTICLE) {
        const int dy = wkLy - y;
        if ((dy > 0) != (wkAcc > 0)) wkAcc = 0;
        wkAcc += dy;
        const bool was = wkFull;
        if (wkAcc > 24 && wkScroll > 40 && wkScrollMax() > 60) wkFull = true;
        else if (wkAcc < -24 || wkScroll <= 0) wkFull = false;
        if (was != wkFull) wkScroll = constrain(wkScroll + (wkFull ? -36.0f : 36.0f), 0.0f, (float)wkScrollMax());
      }
      needRedraw = true;""")
rep(PH, "if(touched && c==SCR_BROWSER && c==sc", "if(touched && (c==SCR_BROWSER || c==SCR_WIKI) && c==sc")

open(K, "w", encoding="utf-8").write(kit); print("OK:", K)
for p, t in F.items():
    open(p, "w", encoding="utf-8").write(t); print("OK:", p)
