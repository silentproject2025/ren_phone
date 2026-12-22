// PDFLFX_V1: pembaca PDF. Halaman dirender Luckfox (mutool di folder data) jadi PNG, HP hanya menampilkan.
// Ketuk .pdf di File Explorer. Geser = gulir, < > = ganti halaman, Zoom = 1x / 2x. Khusus Accretion v3 (SD Luckfox).
#if RP_LFX_LINK
#define PDF_PNG_MAX (1536u * 1024u)
static LGFX_Sprite EXT_RAM_BSS_ATTR pdfImg(&display);
static struct {
  bool on, busy; int page, pages, zoom, px, py, lx, ly; String path; unsigned long t0, poll; const char* msg;
} pdf;

static int pdfViewTop() { return 44; }
static int pdfViewH() { return backY() - 6 - 24 - 44; }        // 24 = baris tombol
bool pdfActive() { return pdf.on; }

void pdfClose() {
  if (pdf.busy) lfxSD.termStop();
  pdf.on = pdf.busy = false; pdfImg.deleteSprite(); pdf.path = ""; needRedraw = true;
}

static void pdfRender(int page) {
  char cmd[256];
  snprintf(cmd, sizeof cmd,
    "R=$(cat /userdata/accretion.root 2>/dev/null||echo /userdata/accretion);M=\"$R/mutool\";F=\"$R$(cat \"$R/.update/pdf.job\")\";"
    "\"$M\" show \"$F\" trailer/Root/Pages/Count&&\"$M\" draw -q -w %d -h 2000 -o \"$R/.update/pdf.png\" \"$F\" %d",
    (SCR_W - 16) * pdf.zoom, page);
  lfxSD.remove("/.update/pdf.png");
  if (lfxSD.termStart(cmd) != FS_OK) { pdf.msg = "Luckfox sibuk, coba lagi"; needRedraw = true; return; }
  pdf.page = page; pdf.busy = true; pdf.msg = "Merender..."; pdf.t0 = pdf.poll = millis(); needRedraw = true;
}

bool pdfOpen(const String& path) {                               // false = bukan jalur Luckfox
  if (expUseFfat) return false;
  if (!lfxSD.exists("/mutool")) { showToast(RPTR("mutool belum ada di Luckfox")); vibWarn(); return true; }
  File j = lfxSD.open("/.update/pdf.job", FILE_WRITE);
  if (!j) { showToast(RPTR("Luckfox tidak menjawab")); return true; }
  j.print(path); j.close();
  pdf.on = true; pdf.path = path; pdf.pages = 0; pdf.zoom = 1; pdf.px = pdf.py = 0; pdfImg.deleteSprite();
  pdfRender(1);
  return true;
}

static void pdfLoad() {
  File f = lfxSD.open("/.update/pdf.png", FILE_READ);
  size_t sz = f ? f.size() : 0;
  if (sz < 24 || sz > PDF_PNG_MAX) { if (f) f.close(); pdf.msg = "Halaman gagal dimuat"; return; }
  uint8_t* b = (uint8_t*)ps_malloc(sz);
  if (!b) { f.close(); pdf.msg = "PSRAM tidak cukup"; return; }
  size_t got = f.read(b, sz); f.close();
  int w = 0, h = 0;
  pdfImg.deleteSprite(); pdfImg.setPsram(true);
  if (got == sz && rpPngDims(b, sz, &w, &h) && pdfImg.createSprite(w, h)) {
    pdfImg.fillSprite(TFT_WHITE);
    pdf.msg = pdfImg.drawPng(b, sz, 0, 0) ? nullptr : "Halaman gagal dimuat";
  } else pdf.msg = "Halaman gagal dimuat";
  free(b);
}

void pdfTick() {                                                 // dipanggil tiap loop()
  if (!pdf.busy || millis() - pdf.poll < 250) return;
  pdf.poll = millis();
  uint8_t o[96]; uint16_t n = 0; uint32_t running = 0, code = 0;
  if (lfxSD.termRead(0, o, sizeof o - 1, &n, &running, &code) != FS_OK || running) {
    if (millis() - pdf.t0 > 25000) { lfxSD.termStop(); pdf.busy = false; pdf.msg = "Waktu habis"; needRedraw = true; }
    return;
  }
  o[n] = 0; pdf.busy = false; needRedraw = true;
  if (code) { pdf.msg = code == 124 ? "Halaman terlalu berat" : "PDF rusak / terkunci"; return; }
  pdf.pages = atoi((const char*)o); pdf.px = pdf.py = 0;
  pdfLoad();
}

void pdfDraw(LGFX_Sprite& s) {
  const int top = pdfViewTop(), h = pdfViewH(), by = top + h + 3;
  iosRR(s, SCR_W - 64, 24, 58, 18, 4, T().surface2);
  s.setTextColor(T().accent); s.setCursor(SCR_W - 54, 29); s.print(RPTR("Tutup"));
  if (pdfImg.width() > 0) {
    pdf.px = constrain(pdf.px, 0, max(0, (int)pdfImg.width() - (SCR_W - 16)));
    pdf.py = constrain(pdf.py, 0, max(0, (int)pdfImg.height() - h));
    s.setClipRect(8, top, SCR_W - 16, h);
    pdfImg.pushSprite(&s, 8 - pdf.px, top - pdf.py);
    s.clearClipRect();
  }
  if (pdf.msg) { s.setTextColor(T().text, T().surface); s.setCursor(12, top + h / 2); s.print(pdf.msg); }
  const int w = (SCR_W - 16) / 4;
  char num[16]; snprintf(num, sizeof num, "%d/%d", pdf.page, pdf.pages);
  const char* lbl[4] = { "<", num, ">", pdf.zoom == 1 ? "Zoom 2x" : "Zoom 1x" };
  for (int i = 0; i < 4; i++) {
    if (i != 1) iosRR(s, 8 + i * w + 2, by, w - 4, 20, 4, T().surface2);
    s.setTextColor(T().text); s.setCursor(8 + i * w + (w - (int)strlen(lbl[i]) * 6) / 2, by + 6); s.print(lbl[i]);
  }
}

void pdfTouch(int x, int y, bool held, bool isNew) {
  const int top = pdfViewTop(), h = pdfViewH(), by = top + h + 3;
  if (isNew) {
    pdf.lx = x; pdf.ly = y;
    if (isBack(x, y) || (x >= SCR_W - 64 && y >= 24 && y <= 42)) { pdfClose(); return; }
    if (y >= by && y < by + 22 && !pdf.busy) {
      int i = (x - 8) / ((SCR_W - 16) / 4);
      if (i == 0 && pdf.page > 1) pdfRender(pdf.page - 1);
      else if (i == 2 && pdf.page < pdf.pages) pdfRender(pdf.page + 1);
      else if (i == 3) { pdf.zoom = 3 - pdf.zoom; pdfRender(pdf.page); }
    }
  } else if (held && pdf.ly >= top && pdf.ly < top + h) {
    pdf.px -= x - pdf.lx; pdf.py -= y - pdf.ly; pdf.lx = x; pdf.ly = y; needRedraw = true;
  }
}
#endif
