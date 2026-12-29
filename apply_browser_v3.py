#!/usr/bin/env python3
# BROWSER_V3: batas naik, cari di halaman, offline, form pencarian GET, 3 tab. Jalankan di root repo.
import subprocess, sys
F='firmware/phone/'
def sub(path, old, new, n=1):
    s=open(path,encoding='utf-8').read()
    if s.count(old)!=n: sys.exit('gagal di %s: %r (%d)'%(path,old[:50],s.count(old)))
    open(path,'w',encoding='utf-8').write(s.replace(old,new))
C=F+'browser_core.h'; B=F+'browser_renphone.ino'
if 'BROWSER_V3' in open(B,encoding='utf-8').read(): sys.exit('sudah terpasang')

sub(C,'BRW_TXT_CAP    49152','BRW_TXT_CAP    131072')
sub(C,'BRW_MAX_LINES  3000','BRW_MAX_LINES  8000')
sub(C,'#define BRW_IMGS     8','#define BRW_IMGS     16')
sub(C,'static void brwConvert(','static const char* brwFormLabel = "[Isi pencarian]";   // BROWSER_V3\nstatic void brwConvert(')
sub(C,'  bool inTitle = false; size_t tl = 0;\n','  bool inTitle = false; size_t tl = 0;\n  char fAct[BRW_HREF_LEN] = "", fHid[64] = ""; bool fGet = false;\n')
sub(C,'      if (brwImgOn && !closing && brwTagIs(nm, "img")',r'''      if (brwTagIs(nm, "form")) {                              // BROWSER_V3: hanya form GET
        fGet = false; fHid[0] = 0;
        char v[BRW_HREF_LEN];
        if (!closing && !(brwAttr(body, blen, "method", v, sizeof v) && !strcasecmp(v, "post"))) {
          if (brwAttr(body, blen, "action", v, sizeof v) && v[0]) fGet = brwResolve(base, v, fAct, sizeof fAct);
          else { strlcpy(fAct, base, sizeof fAct); fGet = strlen(base) < sizeof fAct; }
          if (fGet) { char* q = strchr(fAct, '?'); if (q) *q = 0; }
        }
      }
      if (fGet && !closing && brwTagIs(nm, "input")) {
        char ty[12] = "", name[24] = "", val[40] = "", ev[64];
        brwAttr(body, blen, "type", ty, sizeof ty); brwAttr(body, blen, "name", name, sizeof name); brwAttr(body, blen, "value", val, sizeof val);
        if (name[0] && !strcasecmp(ty, "hidden")) {
          brwEnc(val, ev, sizeof ev); const size_t u = strlen(fHid);
          if (u + strlen(name) + strlen(ev) + 3 < sizeof fHid) snprintf(fHid + u, sizeof fHid - u, "%s=%s&", name, ev);
        } else if (name[0] && (!ty[0] || !strcasecmp(ty, "text") || !strcasecmp(ty, "search")) && brwLinkN < BRW_MAX_LINKS
                   && strlen(fAct) + strlen(fHid) + strlen(name) + 6 < BRW_HREF_LEN) {
          brwCloseLink(c); brwNL(c, 1);
          snprintf(brwLinkHref[brwLinkN], BRW_HREF_LEN, "%s?%s%s={q}", fAct, fHid, name);
          brwLinkLbl[brwLinkN][0] = 0; c.curLink = brwLinkN++; c.linkEmit = 0; c.linkStart = c.n;
          brwPutStr(c, brwFormLabel); brwCloseLink(c); brwNL(c, 1); fGet = false;
        }
        continue;
      }
      if (brwImgOn && !closing && brwTagIs(nm, "img")''')
sub(C,'// Bungkus per baris',r'''// BROWSER_V3: baris berikutnya (mulai `from`, memutar) yang memuat q; -1 = tidak ada
static bool brwHas(const char* s, int n, const char* q) {
  const int m = (int)strlen(q);
  for (int i = 0; m && i + m <= n; i++) if (!strncasecmp(s + i, q, m)) return true;
  return false;
}
static int brwFindLine(const char* q, int from) {
  for (int k = 0; k < brwLnN; k++) {
    const int i = (from + k) % brwLnN;
    if (brwHas(brwTxt + brwLnS[i], brwLnE[i] - brwLnS[i], q)) return i;
  }
  return -1;
}

// Bungkus per baris''')

sub(B,'(160 * 1024)   // batas','(384 * 1024)   // BROWSER_V3 batas')
sub(B,'#define BRW_CACHE 4','#define BRW_CACHE 6')
# state + fungsi baru
sub(B,'static void brwLoad(const char* url, uint8_t hmode) {\n  if',r'''// ---- BROWSER_V3 ----
static char brwFindQ[40] = "", brwFormUrl[BRW_HREF_LEN] = "";
static int  brwFindAt = -1, brwMenuPg = 0;
static bool brwTyping() { return brwMode == 1 || brwMode >= 3; }
static void brwAsk(uint8_t mode) { brwInput = ""; brwMode = mode; brwMenu = false; kbTarget = &brwInput; kbVisible = true; kbMode = KB_LOWER; needRedraw = true; }
static void brwFindNext() {
  const int i = brwFindLine(brwFindQ, brwFindAt + 1);
  if (i < 0) { showToast(RPTR("Tidak ditemukan")); return; }
  brwFindAt = i; brwScroll = min(i * BRW_LH * brwZoom, brwMaxScroll()); needRedraw = true;
}
#define BRW_OFF 8
static void brwOffPath(char* p, size_t cap, int i) { snprintf(p, cap, "/.web_offline/%d.bin", i); }
static void brwOffSave() {
  if (!sdReady || brwHome || !brwUrl[0] || brwBusy) { showToast(RPTR("Tidak bisa disimpan")); return; }
  brwPgSave();
  const int c = brwPgFind(brwUrl);
  if (c < 0) { showToast(RPTR("Memori habis")); return; }
  SD_MMC.mkdir("/.web_offline");
  Preferences p; p.begin("brw", false);
  const int slot = p.getInt("off", 0) % BRW_OFF;          // penuh: timpa yang paling lama
  char path[32]; brwOffPath(path, sizeof path, slot);
  File f = SD_MMC.open(path, FILE_WRITE);
  bool ok = f && f.write((const uint8_t*)brwPg[c], sizeof(BrwPg)) == sizeof(BrwPg)
              && f.write((const uint8_t*)brwPg[c]->txt, brwPg[c]->len) == brwPg[c]->len;
  if (f) f.close();
  if (ok) p.putInt("off", slot + 1);
  p.end();
  showToast(ok ? RPTR("Disimpan offline") : RPTR("Tidak bisa disimpan"));
}
static bool brwOffRead(int i, void* dst, bool withText) {
  BrwPg& g = *(BrwPg*)dst;
  char path[32]; brwOffPath(path, sizeof path, i);
  if (!sdReady || !SD_MMC.exists(path)) return false;
  File f = SD_MMC.open(path, FILE_READ);
  bool ok = f && f.read((uint8_t*)&g, sizeof(BrwPg)) == sizeof(BrwPg) && g.len < BRW_TXT_CAP && g.linkN >= 0 && g.linkN <= BRW_MAX_LINKS;
  if (ok && withText) ok = f.read((uint8_t*)brwTxt, g.len) == g.len;
  if (f) f.close();
  return ok;
}
static void brwOffOpen(int i) {                            // i < 0 = daftar halaman tersimpan
  if (!brwAllocBufs()) return;
  BrwPg* g = (BrwPg*)ps_malloc(sizeof(BrwPg));
  if (!g) return;
  brwPgSave(); brwImgFree();
  if (i < 0) {
    String h = "<h1>Offline</h1>";
    for (int k = 0; k < BRW_OFF; k++) if (brwOffRead(k, g, false)) {
      g->title[sizeof g->title - 1] = 0; g->url[BRW_URL_LEN - 1] = 0;
      h += "<p><a href=\"http://offline.local/" + String(k) + "\">" + String(g->title[0] ? g->title : g->url) + "</a></p>";
    }
    brwImgOn = false; brwConvert(h.c_str(), h.length(), "http://offline.local/"); brwUrl[0] = 0;
  } else if (brwOffRead(i, g, true)) {
    brwTxtLen = g->len; brwTxt[brwTxtLen] = 0;
    strlcpy(brwUrl, g->url, sizeof brwUrl); strlcpy(brwTitle, g->title, sizeof brwTitle);
    brwLinkN = g->linkN; brwImgN = 0;
    memcpy(brwLkA, g->a, sizeof g->a); memcpy(brwLkB, g->b, sizeof g->b);
    memcpy(brwLinkHref, g->href, sizeof g->href); memcpy(brwLinkLbl, g->lbl, sizeof g->lbl);
    for (int k = 0; k < BRW_IMGS; k++) brwImgSt[k] = 2;      // gambar tidak ikut disimpan
  } else showToast(RPTR("Tidak ditemukan"));
  free(g);
  brwWrap(brwCols()); brwScroll = 0; brwHome = false; brwMode = 0; brwErr[0] = 0; brwFindAt = -1; needRedraw = true;
}
static void brwLoad(const char* url, uint8_t hmode) {
  if''')
sub(B,'  if (!url || !url[0]) return;\n  brwPgSave();\n',r'''  if (!url || !url[0]) return;
  if (strstr(url, "{q}")) { strlcpy(brwFormUrl, url, sizeof brwFormUrl); brwAsk(4); return; }
  if (!strncmp(url, "http://offline.local/", 21)) { brwOffOpen(url[21] ? atoi(url + 21) : -1); return; }
  brwFindAt = -1;
  brwPgSave();
''')
sub(B,'static void brwSubmit() { shRecord(SH_BRW, brwInput.c_str()); brwGo(brwInput.c_str()); }',r'''static void brwFindNext();
static char* brwFindBuf();
static void brwSubmit();''')
sub(B,'static void brwProgStep() {',r'''static void brwProgStep();
static void brwProgStepImpl() {}
static void brwProgStep() {''')
s=open(B,encoding='utf-8').read().replace('static void brwFindNext();\nstatic char* brwFindBuf();\nstatic void brwSubmit();\n','').replace('static void brwProgStep();\nstatic void brwProgStepImpl() {}\n','')
open(B,'w',encoding='utf-8').write(s)
sub(B,'// ---- halaman awal: pintasan',r'''// ---- BROWSER_V3: kirim ketikan & tab ----
static void brwSubmit() {
  const uint8_t m = brwMode; brwMode = 0;
  if (m == 3) { strlcpy(brwFindQ, brwInput.c_str(), sizeof brwFindQ); brwFindAt = -1; if (brwFindQ[0]) brwFindNext(); }
  else if (m == 4) {
    char enc[BRW_URL_LEN], u[BRW_URL_LEN];
    brwEnc(brwInput.c_str(), enc, sizeof enc);
    const char* q = strstr(brwFormUrl, "{q}");
    if (!q || snprintf(u, sizeof u, "%.*s%s%s", (int)(q - brwFormUrl), brwFormUrl, enc, q + 3) >= (int)sizeof u) { showToast(RPTR("Alamat tidak valid")); return; }
    brwLoad(u, BRW_H_PUSH);
  } else { shRecord(SH_BRW, brwInput.c_str()); brwGo(brwInput.c_str()); }
}
#define BRW_TABS 3
struct BrwTab { int n, pos, scroll; char hist[BRW_HIST][BRW_URL_LEN]; };
static BrwTab* brwTabs = nullptr;
static int brwTab = 0;
static void brwTabNext() {
  if (brwBusy || brwTaskHandle != NULL) { showToast(RPTR("Tunggu, masih memuat")); return; }
  if (!brwTabs) { brwTabs = (BrwTab*)ps_calloc(BRW_TABS, sizeof(BrwTab)); if (!brwTabs) return; for (int i = 0; i < BRW_TABS; i++) brwTabs[i].pos = -1; }
  BrwTab& o = brwTabs[brwTab];
  o.n = brwHistN; o.pos = brwPos; o.scroll = brwHome ? 0 : brwScroll; memcpy(o.hist, brwHist, sizeof o.hist);
  brwPgSave();
  brwTab = (brwTab + 1) % BRW_TABS;
  BrwTab& t = brwTabs[brwTab];
  brwHistN = t.n; brwPos = t.pos; memcpy(brwHist, t.hist, sizeof t.hist);
  brwImgFree(); brwUrl[0] = 0; brwTitle[0] = 0; brwLnN = 0; brwLinkN = 0; brwImgN = 0; brwTxtLen = 0; brwScroll = 0; brwErr[0] = 0; brwFindAt = -1; brwMode = 0;
  brwHome = brwPos < 0;
  if (!brwHome) {
    if (brwPgRestore(brwHist[brwPos])) brwScroll = t.scroll;
    else { brwLoad(brwHist[brwPos], BRW_H_KEEP); brwWantScroll = t.scroll; }
  }
  char m[16]; snprintf(m, sizeof m, "Tab %d/%d", brwTab + 1, BRW_TABS); showToast(m);
}

// ---- halaman awal: pintasan''')
# UI
sub(B,'bool typing = brwMode == 1,','bool typing = brwTyping(),')
sub(B,'q[0] ? q : RPTR("Cari atau ketik alamat")','q[0] ? q : brwMode == 3 ? RPTR("Cari di halaman") : brwMode == 4 ? RPTR("Isi pencarian") : RPTR("Cari atau ketik alamat")')
sub(B,'if (brwMode == 1 && kbVisible && kbTarget == &brwInput) { shDraw(s, SH_BRW, brwShFilter(), BRW_SH_TOP); drawKb(s); }',
      'if (brwTyping() && kbVisible && kbTarget == &brwInput) { if (brwMode == 1) shDraw(s, SH_BRW, brwShFilter(), BRW_SH_TOP); drawKb(s); }')
sub(B,'    brwZoom == 1 ? "Perbesar teks"','    brwZoom == 1 ? "Perbesar teks"',1)
sub(B,'    "Keluar" };\n  for','    "Lainnya" };\n  const char* lab2[8] = { "Cari di halaman", "Cari berikutnya", "Simpan offline", "Halaman offline", "Ganti tab", "Halaman awal", "Kembali", "Keluar" };\n  for')
sub(B,'const uint16_t c = i == 7 ? T().danger : T().text;','const uint16_t c = brwMenuPg && i == 7 ? T().danger : T().text;\n    static const uint8_t ic2[8] = { BI_SEARCH, BI_FWD, BI_MARK, BI_BOOK, BI_LINK, BI_HOME, BI_BACK, BI_EXIT };')
sub(B,'brwIcon(s, ic[i], x','brwIcon(s, brwMenuPg ? ic2[i] : ic[i], x')
sub(B,'RPTR(lab[i])','RPTR(brwMenuPg ? lab2[i] : lab[i])')
sub(B,'  if (i == 0) brwBmToggle();',r'''  if (brwMenuPg) {
    if (i == 0) { if (!brwHome) brwAsk(3); }
    else if (i == 1) { if (!brwHome && brwFindQ[0]) brwFindNext(); }
    else if (i == 2) brwOffSave();
    else if (i == 3) brwLoad("http://offline.local/", BRW_H_KEEP);
    else if (i == 4) brwTabNext();
    else if (i == 5) { brwHome = true; brwMode = 0; }
    else if (i == 6) { brwMenuPg = 0; brwMenu = true; }
    else navBack();
    return;
  }
  if (i == 0) brwBmToggle();''')
sub(B,'  else navBack();\n}\n\n// ketukan','  else { brwMenuPg = 1; brwMenu = true; }\n}\n\n// ketukan')
sub(B,'    else brwMenu = true;\n','    else { brwMenu = true; brwMenuPg = 0; }\n')
sub(B,'if (brwMode == 1) { brwCloseKb(); brwMode = 0; brwSubmit(); }','if (brwTyping()) { brwCloseKb(); brwSubmit(); }')
sub(B,'} else brwType();','} else if (!brwTyping()) brwType();')
sub(B,'if (r == 2) { brwCloseKb(); brwMode = 0; brwSubmit(); }','if (r == 2) { brwCloseKb(); brwSubmit(); }')
sub(B,'int r = shTouch(','int r = brwMode != 1 ? 0 : shTouch(')
sub(B,'if (brwMode == 1) { brwCloseKb(); brwMode = 0; return; }','if (brwTyping()) { brwCloseKb(); brwMode = 0; return; }')
sub(B,'    const int cw = 6 * brwZoom, mx = brwMX();\n','    const int cw = 6 * brwZoom, mx = brwMX();\n    if (brwFindAt >= 0 && brwHas(line, L, brwFindQ)) s.drawRect(mx - 2, y - 2, L * cw + 4, lh, lk);\n')
sub(B,'brwBmIO(false); brwRecIO(false);','brwFormLabel = RPTR("[Isi pencarian]"); brwBmIO(false); brwRecIO(false);')
with open('tools/i18n_pairs.txt',encoding='utf-8') as f: L=f.read().split('\n')
sample=next(x for x in L if x.startswith('Kalkulator'))
sep=sample[len('Kalkulator'):-len('Calculator')]
have={x.split(sep)[0] for x in L if sep in x}
new=[('Isi pencarian','Enter search'),('[Isi pencarian]','[Enter search]'),('Tidak ditemukan','Not found'),('Tidak bisa disimpan','Could not save'),('Disimpan offline','Saved offline'),('Cari di halaman','Find in page'),('Cari berikutnya','Find next'),('Simpan offline','Save offline'),('Halaman offline','Offline pages'),('Ganti tab','Switch tab'),('Lainnya','More'),('Kembali','Back')]
with open('tools/i18n_pairs.txt','a',encoding='utf-8') as f:
    for a,b in new:
        if a not in have: f.write(a+sep+b+'\n')
subprocess.check_call([sys.executable,'tools/gen_i18n.py'])
print('BROWSER_V3 terpasang')
