#!/usr/bin/env python3
# BRW_BACA_V1: browser -- ketuk tautan, layar penuh, indikator scroll, cache kembali,
# mode baca + tema, beranda (lanjutkan membaca + 8 bookmark).
# Jalankan dari folder repo:  python3 apply_browser_baca.py
import re, sys

CORE = "firmware/phone/browser_core.h"
APP  = "firmware/phone/browser_renphone.ino"
PH   = "firmware/phone/phone.ino"
TST  = "tests/browser/test_browser.cpp"
F = {p: open(p, encoding="utf-8").read() for p in (CORE, APP, PH, TST)}
if "BRW_BACA_V1" in F[APP]:
    sys.exit("sudah terpasang")

def rep(p, old, new, n=1):
    c = F[p].count(old)
    if c != n:
        sys.exit("gagal di %s: cocok %d (harus %d), tidak ada yang diubah:\n%s" % (p, c, n, old[:90]))
    F[p] = F[p].replace(old, new)

# ---------------- konverter ----------------
rep(CORE, "#define BRW_MAX_LINKS  30", "#define BRW_MAX_LINKS  96")
rep(CORE, "// ---------------------------------------------------------------------\n// Utilitas teks / URL",
"""static int32_t  brwLkA[BRW_MAX_LINKS] EXT_RAM_BSS_ATTR;   // BRW_BACA_V1: rentang teks tiap tautan
static int32_t  brwLkB[BRW_MAX_LINKS] EXT_RAM_BSS_ATTR;
static bool     brwReader = false;                        // mode baca: buang nav/footer/aside

// ---------------------------------------------------------------------
// Utilitas teks / URL""")
rep(CORE, """    char t[8]; snprintf(t, sizeof t, "[%d]", c.curLink + 1); brwPutStr(c, t);
""", """    size_t a = c.linkStart; while (a < c.n && (c.out[a] == ' ' || c.out[a] == '\\n')) a++;
    brwLkA[c.curLink] = (int32_t)a; brwLkB[c.curLink] = (int32_t)c.n;
""")
rep(CORE, """      if (brwTagIs(nm, "title")) {""", """      if (brwReader && !closing && (brwTagIs(nm, "nav") || brwTagIs(nm, "footer") || brwTagIs(nm, "aside"))) {
        brwCloseLink(c); p = brwSkipTo(p, end, nm); brwNL(c, 1); continue;
      }
      if (brwTagIs(nm, "title")) {""")

# ---------------- app: status, tata letak ----------------
rep(APP, "#define BRW_LH         11 ", "#define BRW_LH         13 ")
rep(APP, "static void brwTaskFunc(void* parameter) {\n  bool ok = false;",
"""// BRW_BACA_V1
static bool    brwFull = false, brwImgOnly = false;
static uint8_t brwTheme = 0;                          // 0 = ikut sistem, 1 = sepia, 2 = gelap
static int     brwDownX = 0, brwDownY = 0, brwAcc = 0, brwWantScroll = 0;
static bool    brwMoved = false;
static volatile bool brwRecDirty = false;
#define BRW_NREC 2
static char    brwRecU[BRW_NREC][BRW_URL_LEN] EXT_RAM_BSS_ATTR;
static char    brwRecT[BRW_NREC][44] EXT_RAM_BSS_ATTR;
static int     brwRecScroll = 0;
static int brwCols() { int c = (SCR_W - 16) / (6 * brwZoom); return (brwReader && c > 62) ? 62 : c; }
static int brwMX()   { int m = (SCR_W - brwCols() * 6 * brwZoom) / 2; return m < 8 ? 8 : m; }

static void brwTaskFunc(void* parameter) {
  if (brwImgOnly) { brwImgOnly = false; brwImgFetch(); brwTaskHandle = NULL; vTaskDelete(NULL); return; }
  bool ok = false;""")
rep(APP, "          brwConvert(body.c_str(), body.length(), url);\n",
"""          brwConvert(body.c_str(), body.length(), url);
          if (brwReader && brwTxtLen < 200) {                 // mode baca membuang terlalu banyak
            brwReader = false; brwConvert(body.c_str(), body.length(), url); brwReader = true;
          }
""")
rep(APP, "          brwWrap((SCR_W - 16) / (6 * brwZoomReq));\n", "          brwWrap(brwCols());\n")
rep(APP, """    else if (brwHMode == BRW_H_FWD && brwPos + 1 < brwHistN) brwPos++;
  }""", """    else if (brwHMode == BRW_H_FWD && brwPos + 1 < brwHistN) brwPos++;
    brwRecDirty = true;
  }""")

# ---------------- cache 4 halaman ----------------
rep(APP, "static void brwLoad(const char* url, uint8_t hmode) {\n",
"""// ---- cache halaman di PSRAM: kembali/maju tanpa unduh ulang ----
#define BRW_CACHE 4
struct BrwPg {
  char url[BRW_URL_LEN], title[44]; char* txt; size_t len; int scroll, linkN, imgN; uint32_t age; bool reader;
  int32_t a[BRW_MAX_LINKS], b[BRW_MAX_LINKS];
  char href[BRW_MAX_LINKS][BRW_HREF_LEN], lbl[BRW_MAX_LINKS][BRW_LBL_LEN], img[BRW_IMGS][BRW_HREF_LEN];
};
static BrwPg* brwPg[BRW_CACHE];
static uint32_t brwAge = 0;
static int brwPgFind(const char* u) { for (int i = 0; i < BRW_CACHE; i++) if (brwPg[i] && brwPg[i]->txt && !strcmp(brwPg[i]->url, u)) return i; return -1; }
static void brwPgSave() {
  if (!brwUrl[0] || brwLnN <= 0 || !brwTxt) return;
  int i = brwPgFind(brwUrl);
  if (i < 0) {
    i = 0;
    for (int k = 0; k < BRW_CACHE; k++) { if (!brwPg[k]) { i = k; break; } if (brwPg[k]->age < brwPg[i]->age) i = k; }
  }
  if (!brwPg[i]) { brwPg[i] = (BrwPg*)ps_malloc(sizeof(BrwPg)); if (!brwPg[i]) return; brwPg[i]->txt = nullptr; }
  BrwPg& g = *brwPg[i];
  free(g.txt); g.txt = (char*)ps_malloc(brwTxtLen + 1); if (!g.txt) return;
  memcpy(g.txt, brwTxt, brwTxtLen + 1); g.len = brwTxtLen;
  strlcpy(g.url, brwUrl, sizeof g.url); strlcpy(g.title, brwTitle, sizeof g.title);
  g.scroll = brwScroll; g.linkN = brwLinkN; g.imgN = brwImgN; g.age = ++brwAge; g.reader = brwReader;
  memcpy(g.a, brwLkA, sizeof g.a); memcpy(g.b, brwLkB, sizeof g.b);
  memcpy(g.href, brwLinkHref, sizeof g.href); memcpy(g.lbl, brwLinkLbl, sizeof g.lbl);
  memcpy(g.img, brwImgSrc, sizeof g.img);
}
static bool brwPgRestore(const char* u) {
  int i = brwPgFind(u);
  if (i < 0 || brwPg[i]->reader != brwReader || !brwAllocBufs()) return false;
  BrwPg& g = *brwPg[i];
  brwImgFree();
  memcpy(brwTxt, g.txt, g.len + 1); brwTxtLen = g.len; g.age = ++brwAge;
  strlcpy(brwUrl, g.url, sizeof brwUrl); strlcpy(brwTitle, g.title, sizeof brwTitle);
  brwLinkN = g.linkN; brwImgN = g.imgN;
  memcpy(brwLkA, g.a, sizeof g.a); memcpy(brwLkB, g.b, sizeof g.b);
  memcpy(brwLinkHref, g.href, sizeof g.href); memcpy(brwLinkLbl, g.lbl, sizeof g.lbl);
  memcpy(brwImgSrc, g.img, sizeof g.img);
  brwWrap(brwCols());
  brwScroll = g.scroll; brwLinkPage = 0; brwMode = 0; brwHome = false; brwErr[0] = 0; brwFull = false; brwProgV = 0;
  if (brwImgN > 0 && wifiConnected && nasaHeapReadyForTask()) {
    brwImgOnly = true; brwStop = false;
    if (createTaskPsramStack(brwTaskFunc, "brwTask", 16384, NULL, &brwTaskStack, &brwTaskTCB, &brwTaskHandle, 1) != pdPASS) { brwImgOnly = false; brwTaskHandle = NULL; }
  }
  needRedraw = true;
  return true;
}
static float brwProgV = 0;

static void brwLoad(const char* url, uint8_t hmode) {
""")
rep(APP, "static float brwProgV = 0;\nstatic void brwProgStep()", "static void brwProgStep()")
# brwProgV dipakai brwLoad & brwPgRestore: deklarasi dipindah ke atas
rep(APP, "static float brwProgV = 0;\n\nstatic void brwLoad(", "\nstatic void brwLoad(")
rep(APP, "static BrwPg* brwPg[BRW_CACHE];", "static BrwPg* brwPg[BRW_CACHE];\nstatic float brwProgV = 0;")
rep(APP, """  if (!url || !url[0]) return;
  if (!wifiConnected)""", """  if (!url || !url[0]) return;
  brwPgSave();
  if (hmode == BRW_H_BACK || hmode == BRW_H_FWD) {
    if (brwPgRestore(url)) {
      if (hmode == BRW_H_BACK && brwPos > 0) brwPos--;
      else if (hmode == BRW_H_FWD && brwPos + 1 < brwHistN) brwPos++;
      return;
    }
  }
  brwFull = false; brwWantScroll = 0;
  if (!wifiConnected)""")

# ---------------- poll, geometri ----------------
rep(APP, "  if (brwDone) { brwDone = false; needRedraw = true; }\n",
"""  if (brwDone) {
    brwDone = false; needRedraw = true;
    if (brwWantScroll && !brwBusy) { brwScroll = min(brwWantScroll, brwMaxScroll()); brwWantScroll = 0; }
  }
  if (brwRecDirty) { brwRecDirty = false; brwRecAdd(); }      // NVS ditulis dari loop utama, bukan dari task
""")
rep(APP, "// dipanggil tiap putaran loop dari featuresLoopPoll()\n",
"""static void brwRecIO(bool save) {
  Preferences p; p.begin("brw", !save);
  for (int i = 0; i < BRW_NREC; i++) {
    char k[3] = { 'r', (char)('0' + i), 0 }, t[3] = { 't', (char)('0' + i), 0 };
    if (save) { p.putString(k, brwRecU[i]); p.putString(t, brwRecT[i]); }
    else { strlcpy(brwRecU[i], p.getString(k, "").c_str(), BRW_URL_LEN); strlcpy(brwRecT[i], p.getString(t, "").c_str(), 44); }
  }
  if (save) p.putInt("rs", brwRecScroll); else brwRecScroll = p.getInt("rs", 0);
  p.end();
}
static void brwRecAdd() {
  if (strcmp(brwRecU[0], brwUrl)) {
    strlcpy(brwRecU[1], brwRecU[0], BRW_URL_LEN); strlcpy(brwRecT[1], brwRecT[0], 44);
    strlcpy(brwRecU[0], brwUrl, BRW_URL_LEN); brwRecScroll = 0;
  }
  strlcpy(brwRecT[0], brwTitle, 44);
  brwRecIO(true);
}
static int brwMaxScroll();

// dipanggil tiap putaran loop dari featuresLoopPoll()
""")
rep(APP, "#define BRW_NBM 4\n", "#define BRW_NBM 8\n")
rep(APP, "static int brwBot()   { return brwBarY() - 2; }\n",
"""static bool brwChrome() { return !brwFull || brwHome || brwBusy || brwErr[0] || brwMode != 0 || brwMenu; }
static int brwTop()   { return brwChrome() ? BRW_TOP : 22; }
static int brwBot()   { return brwChrome() ? brwBarY() - 2 : SCR_H - 2; }
""")
rep(APP, "static int brwMaxScroll()   { int vis = brwBot() - BRW_TOP,", "static int brwMaxScroll()   { int vis = brwBot() - brwTop(),")
# teks dipakai ulang oleh bookmark/pengaturan
rep(APP, "    if (save) p.putString(k, brwBm[i]); else strlcpy(brwBm[i], p.getString(k, \"\").c_str(), BRW_URL_LEN);\n  }\n",
"""    if (save) p.putString(k, brwBm[i]); else strlcpy(brwBm[i], p.getString(k, "").c_str(), BRW_URL_LEN);
  }
  if (save) { p.putBool("rd", brwReader); p.putUChar("th", brwTheme); }
  else { brwReader = p.getBool("rd", false); brwTheme = p.getUChar("th", 0); }
""")

# ---------------- beranda ----------------
rep(APP, "y = BRW_TOP + 52 + (i / 4) * 44; }", "y = BRW_TOP + 40 + (i / 4) * 44; }\nstatic int brwRecY(int i) { return BRW_TOP + 172 + i * 22; }")
rep(APP, '  brwText(s, SCR_W / 2, BRW_TOP + 14, RPTR("Mau buka apa?"), T().text, T().bg);\n  static const uint16_t col[4] = { 0x632C, 0xE2A4, 0xC986, 0x2D7F };\n',
'  brwText(s, SCR_W / 2, BRW_TOP + 8, RPTR("Mau buka apa?"), T().text, T().bg);\n  const uint16_t tile = blend565(T().bg, T().text, 40);\n')
rep(APP, """    s.fillSmoothCircle(x, y, 13, i < 4 ? col[i] : T().accent);
    brwText(s, x, y - 4, ini, 0xFFFF, i < 4 ? col[i] : T().accent);""",
"""    s.fillSmoothCircle(x, y, 13, tile);
    brwText(s, x, y - 4, ini, T().text, tile);""")
rep(APP, """    brwText(s, x, y + 17, name, T().text, T().bg);
  }
}""", """    brwText(s, x, y + 17, name, T().text, T().bg);
  }
  if (brwRecU[0][0]) brwStr(s, 12, brwRecY(0) - 14, RPTR("Lanjutkan membaca"), T().subtext, T().bg);
  for (int i = 0; i < BRW_NREC; i++) {
    if (!brwRecU[i][0] || brwRecY(i) + 20 > brwBot()) continue;
    char t[BRW_URL_LEN]; strlcpy(t, brwRecT[i][0] ? brwRecT[i] : brwRecU[i], sizeof t);
    brwFit(s, t, sizeof t, SCR_W - 28);
    nyxAaRR(s, 8, brwRecY(i), SCR_W - 16, 19, 6, tile);
    brwStr(s, 14, brwRecY(i) + 5, t, T().text, tile);
  }
}""")

# ---------------- menu ----------------
rep(APP, "static int brwSheetY() { return brwBarY() - 118; }", "static int brwSheetY() { return brwBarY() - 153; }")
rep(APP, "nyxAaRR(s, 4, top, SCR_W - 8, 114, 14, T().divider);", "nyxAaRR(s, 4, top, SCR_W - 8, 149, 14, T().divider);")
rep(APP, "nyxAaRR(s, 5, top + 1, SCR_W - 10, 112, 13, T().surface);", "nyxAaRR(s, 5, top + 1, SCR_W - 10, 147, 13, T().surface);")
rep(APP, "  const char* lab[6] = {", "  const char* lab[8] = {")
rep(APP, '    "Halaman awal",\n    "Keluar" };\n  for (int i = 0; i < 6; i++) {',
'''    "Halaman awal",
    brwReader ? "Mode baca: aktif" : "Mode baca: mati",
    brwTheme == 0 ? "Tema: sistem" : brwTheme == 1 ? "Tema: sepia" : "Tema: gelap",
    "Keluar" };
  for (int i = 0; i < 8; i++) {''')
rep(APP, "i == 5 ? T().danger : T().text", "i == 7 ? T().danger : T().text")
rep(APP, "row = (y - top - 4) / 35;", "row = (y - top - 4) / 35;")
rep(APP, "row > 2) return;", "row > 3) return;")
rep(APP, "brwWrap((SCR_W - 16) / (6 * brwZoom)); } }", "brwWrap(brwCols()); } }")
rep(APP, "  else navBack();\n}\n\nvoid browserTouch",
"""  else if (i == 5) { brwReader = !brwReader; brwBmIO(true); if (!brwHome && brwUrl[0]) brwLoad(brwUrl, BRW_H_KEEP); }
  else if (i == 6) { brwTheme = (brwTheme + 1) % 3; brwBmIO(true); brwMenu = true; }
  else navBack();
}

// ketukan di halaman -> tautan terdekat (toleransi 1 baris)
static int brwLinkAt(int x, int y) {
  const int lh = brwLH(), row = (y - (brwTop() + 2) + brwScroll) / lh;
  const int col = (x - brwMX()) / (6 * brwZoom);
  static const int8_t d[3] = { 0, -1, 1 };
  for (int k = 0; k < 3; k++) {
    const int r = row + d[k]; if (r < 0 || r >= brwLnN) continue;
    for (int i = 0; i < brwLinkN; i++) {
      const int a = max((int)brwLkA[i], (int)brwLnS[r]), b = min((int)brwLkB[i], (int)brwLnE[r]);
      if (a < b && col >= a - brwLnS[r] - 2 && col < b - brwLnS[r] + 2) return i;
    }
  }
  return -1;
}

void browserTouch""")

# ---------------- gambar halaman ----------------
rep(APP, """static void brwDrawPage(LGFX_Sprite& s) {
  const int top = BRW_TOP, bot = brwBot(), lh = brwLH();""",
"""static void brwDrawPage(LGFX_Sprite& s) {
  const int top = brwTop(), bot = brwBot(), lh = brwLH();
  const uint16_t bg = brwTheme == 1 ? 0xF75A : brwTheme == 2 ? 0x1082 : T().bg;
  const uint16_t fg = brwTheme == 1 ? 0x41A4 : brwTheme == 2 ? 0xD69A : T().text;
  const uint16_t lk = brwTheme == 1 ? 0x9A20 : brwTheme == 2 ? 0x7D7F : T().accent;""")
rep(APP, """  s.setClipRect(0, top, SCR_W, bot - top);
  int first""", """  s.fillRect(0, top, SCR_W, SCR_H - top, bg);
  s.setClipRect(0, top, SCR_W, bot - top);
  int first""")
rep(APP, "s.setTextSize(brwZoom); s.setTextColor(T().text);\n  for", "s.setTextSize(brwZoom); s.setTextColor(fg);\n  for")
rep(APP, "    brwSmooth(s, 8, y, line, T().text, T().bg, brwZoom);\n  }\n  s.setTextSize(1); s.clearClipRect();",
"""    const int cw = 6 * brwZoom, mx = brwMX();
    for (int k = 0; k < L;) {                                  // potong per ruas: teks biasa / tautan
      const int off = a + k; int stop = a + L; bool isLink = false;
      for (int j = 0; j < brwLinkN; j++) {
        if (off >= brwLkA[j] && off < brwLkB[j]) { isLink = true; stop = min(a + L, (int)brwLkB[j]); break; }
        if (brwLkA[j] > off && brwLkA[j] < stop) stop = brwLkA[j];
      }
      const int m = stop - off; char seg[96]; memcpy(seg, line + k, m); seg[m] = 0;
      brwSmooth(s, mx + k * cw, y, seg, isLink ? lk : fg, bg, brwZoom);
      if (isLink) s.drawFastHLine(mx + k * cw, y + 10 * brwZoom + 1, m * cw, blend565(bg, lk, 140));
      k += m;
    }
  }
  s.setTextSize(1); s.clearClipRect();
  const int mxs = brwMaxScroll();
  if (mxs > 0) {                                               // indikator posisi
    const int view = bot - top, th = max(18, view * view / (view + mxs));
    s.fillRect(SCR_W - 3, top + (view - th) * brwScroll / mxs, 2, th, blend565(bg, fg, 110));
  }""")

# ---------------- masuk, gambar, sentuh ----------------
rep(APP, "  brwBmIO(false);\n  brwHome", "  brwBmIO(false); brwRecIO(false); brwFull = false;\n  brwHome")
rep(APP, "void brwExit() { brwCloseKb();",
"""void brwExit() { if (!brwHome && brwUrl[0] && !strcmp(brwUrl, brwRecU[0])) { brwRecScroll = brwScroll; brwRecIO(true); }
  brwCloseKb();""")
rep(APP, "  brwDrawBar(s);\n  brwDrawProgress(s);\n  if (brwMode == 2)",
"  if (brwChrome()) { brwDrawBar(s); brwDrawProgress(s); }\n  if (brwMode == 2)")
rep(APP, "  else { brwDrawNav(s); if (brwMenu) brwDrawMenu(s); }", "  else if (brwChrome()) { brwDrawNav(s); if (brwMenu) brwDrawMenu(s); }")
rep(APP, """    if (held && brwDrag && brwMode == 0) {
      int mx = brwMaxScroll();
      brwScroll += brwLastY - y; brwLastY = y;
      if (brwScroll > mx) brwScroll = mx;
      if (brwScroll < 0) brwScroll = 0;
      needRedraw = true;
    }
    return;""", """    if (held && brwDrag && brwMode == 0) {
      if (abs(x - brwDownX) > 6 || abs(y - brwDownY) > 6) brwMoved = true;
      if (!brwMoved) return;
      const int dy = brwLastY - y; brwLastY = y;
      brwScroll += dy;
      if ((dy > 0) != (brwAcc > 0)) brwAcc = 0;
      brwAcc += dy;
      const bool was = brwFull;
      if (brwAcc > 24 && brwScroll > 40 && brwMaxScroll() > 60) brwFull = true;
      else if (brwAcc < -24 || brwScroll <= 0) brwFull = false;
      if (was != brwFull) brwScroll += brwFull ? -(BRW_TOP - 22) : (BRW_TOP - 22);   // teks tidak melompat
      brwScroll = constrain(brwScroll, 0, brwMaxScroll());
      needRedraw = true;
    } else if (!held && brwDrag) {                            // jari dilepas
      brwDrag = false;
      if (!brwMoved && brwMode == 0) {
        const int i = brwLinkAt(brwDownX, brwDownY);
        if (i >= 0) { vibTap(); char u[BRW_HREF_LEN]; strlcpy(u, brwLinkHref[i], sizeof u); brwLoad(u, BRW_H_PUSH); }
      }
    }
    return;""")
rep(APP, "  if (y >= 22 && y < BRW_TOP) {                               // kotak alamat",
"  if (brwChrome() && y >= 22 && y < BRW_TOP) {                // kotak alamat")
rep(APP, "  if (y >= SCR_H - 9 && abs", "  if (brwChrome() && y >= SCR_H - 9 && abs")
rep(APP, "  if (y >= brwBarY()) {                                       // toolbar bawah",
"  if (brwChrome() && y >= brwBarY()) {                        // toolbar bawah")
rep(APP, """      if (brwTileUrl(i)[0] && abs(x - tx) < SCR_W / 8 && y >= ty - 16 && y < ty + 27) { vibTap(); brwLoad(brwTileUrl(i), BRW_H_PUSH); return; }
    }""", """      if (brwTileUrl(i)[0] && abs(x - tx) < SCR_W / 8 && y >= ty - 16 && y < ty + 27) { vibTap(); brwLoad(brwTileUrl(i), BRW_H_PUSH); return; }
    }
    for (int i = 0; i < BRW_NREC; i++)
      if (brwRecU[i][0] && y >= brwRecY(i) && y < brwRecY(i) + 20 && brwRecY(i) + 20 <= brwBot()) {
        vibTap(); char u[BRW_URL_LEN]; strlcpy(u, brwRecU[i], sizeof u);
        const int sc = i == 0 ? brwRecScroll : 0;
        brwLoad(u, BRW_H_PUSH); brwWantScroll = sc; return;
      }""")
rep(APP, "  if (y < brwBot()) { brwDrag = true; brwLastY = y; }",
"  if (y >= brwTop() && y < brwBot()) { brwDrag = true; brwMoved = false; brwAcc = 0; brwDownX = x; brwDownY = y; brwLastY = y; }")
rep(APP, "// browser_renphone.ino -- app BROWSER teks (SCR_BROWSER)   // BROWSER_APP_V1",
"// browser_renphone.ino -- app BROWSER teks (SCR_BROWSER)   // BROWSER_APP_V1  BRW_BACA_V1")

# ---------------- kirim event lepas ke browser ----------------
rep(PH, "|| curScreen()==SCR_AGPU || curScreen()==SCR_MC){   // LANGIT_V2",
"|| curScreen()==SCR_AGPU || curScreen()==SCR_MC || curScreen()==SCR_BROWSER){   // BRW_BACA_V1  LANGIT_V2")

rep(TST, "halaman X[1] dan Y[2].", "halaman X dan Y.")
rep(TST, "i < 50; i++) h +=", "i < BRW_MAX_LINKS + 20; i++) h +=")
for p, s in F.items():
    open(p, "w", encoding="utf-8").write(s)
    print("OK:", p)
