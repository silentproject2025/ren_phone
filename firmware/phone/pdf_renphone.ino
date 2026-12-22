// PDFLFX_V1: pembaca PDF. Halaman dirender Luckfox (mutool dari Update > Luckfox) jadi PNG, HP hanya menampilkan.
// Ketuk .pdf di File Explorer. Khusus Accretion v3 (SD Luckfox).
#if RP_LFX_LINK
#define PDF_PNG_MAX (1536u * 1024u)
static LGFX_Sprite EXT_RAM_BSS_ATTR pdfImg(&display);
static struct {
  bool on, busy; int page, pages, zoom, px, py, lx, ly, sx, sy; bool down, drag, atL, atR; unsigned long tapAt; String path; unsigned long t0, poll; const char* msg;
} pdf;

static int pdfViewTop() { return 44; }
static int pdfViewH() { return backY() - 6 - 18 - 44; }        // 18 = nomor halaman
bool pdfActive() { return pdf.on; }

void pdfClose() {
  if (pdf.busy) lfxSD.termStop();
  pdf.on = pdf.busy = false; pdfImg.deleteSprite(); pdf.path = ""; needRedraw = true;
}

static void pdfRender(int page) {
  char cmd[512];
  snprintf(cmd, sizeof cmd,
    "R=$(cat /userdata/accretion.root 2>/dev/null||echo /userdata/accretion);"
    "M=/tmp/x.mutool;cmp -s \"$R/.bin/mutool\" $M||cp \"$R/.bin/mutool\" $M;chmod +x $M;"
    "F=\"$R$(cat \"$R/.update/pdf.job\")\";"
    "$M show \"$F\" trailer/Root/Pages/Count&&$M draw -q -w %d -h 2000 -o \"$R/.update/pdf.png\" \"$F\" %d",
    (SCR_W - 16) * pdf.zoom, page);
  lfxSD.remove("/.update/pdf.png");
  const int st = lfxSD.termStart(cmd);
  if (st != FS_OK) { pdf.msg = st == FS_EBADOP ? "Update Luckfox dulu" : "Luckfox sibuk, coba lagi"; needRedraw = true; return; }
  pdf.page = page; pdf.busy = true; pdf.msg = "Merender..."; pdf.t0 = pdf.poll = millis(); needRedraw = true;
}

bool pdfOpen(const String& path) {                               // false = bukan jalur Luckfox
  if (expUseFfat) return false;
  if (!lfxSD.exists("/.bin/mutool")) { showToast(RPTR("Jalankan Update Luckfox dulu")); vibWarn(); return true; }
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

// PDFLFX_GESTUR_V2: tanpa tombol. Geser kiri/kanan = ganti halaman, geser = gulir, ketuk dua kali = zoom,
// geser dari tepi kiri = tutup (gestur sistem, lihat expBackStep).
void pdfDraw(LGFX_Sprite& s) {
  const int top = pdfViewTop(), h = pdfViewH();
  if (pdfImg.width() > 0) {
    pdf.px = constrain(pdf.px, 0, max(0, (int)pdfImg.width() - (SCR_W - 16)));
    pdf.py = constrain(pdf.py, 0, max(0, (int)pdfImg.height() - h));
    s.setClipRect(8, top, SCR_W - 16, h);
    pdfImg.pushSprite(&s, 8 - pdf.px, top - pdf.py);
    s.clearClipRect();
  }
  if (pdf.msg) { s.setTextColor(T().text, T().surface); s.setCursor(12, top + h / 2); s.print(pdf.msg); }
  if (pdf.pages > 0) {
    char num[16]; snprintf(num, sizeof num, "%d / %d", pdf.page, pdf.pages);
    s.setTextColor(T().subtext); s.setCursor((SCR_W - (int)strlen(num) * 6) / 2, top + h + 8); s.print(num);
  }
}

void pdfPointer(bool touched, bool wasT, int x, int y) {
  if (touched && !wasT) {
    pdf.down = x > 12 && x < SCR_W - 12 && y >= pdfViewTop() && y < backY();       // tepi kiri & home bar milik sistem
    pdf.sx = pdf.lx = x; pdf.sy = pdf.ly = y; pdf.drag = false;
    const int maxX = pdfImg.width() - (SCR_W - 16);
    pdf.atL = pdf.px <= 0; pdf.atR = pdf.px >= maxX;             // saat zoom: ganti halaman hanya bila mulai dari tepi
  } else if (touched && pdf.down) {
    if (abs(x - pdf.sx) > 8 || abs(y - pdf.sy) > 8) pdf.drag = true;
    if (pdf.drag) { pdf.px -= x - pdf.lx; pdf.py -= y - pdf.ly; needRedraw = true; }
    pdf.lx = x; pdf.ly = y;
  } else if (!touched && wasT && pdf.down) {
    pdf.down = false;
    if (pdf.busy) return;
    const int dx = pdf.lx - pdf.sx, dy = pdf.ly - pdf.sy;
    if (!pdf.drag) {
      if (millis() - pdf.tapAt < 350) { pdf.tapAt = 0; pdf.zoom = 3 - pdf.zoom; vibTap(); pdfRender(pdf.page); }
      else pdf.tapAt = millis();
    } else if (abs(dx) >= 60 && abs(dx) > abs(dy) * 3 / 2) {
      if (dx < 0 && pdf.atR && pdf.page < pdf.pages) { vibTap(); pdfRender(pdf.page + 1); }
      else if (dx > 0 && pdf.atL && pdf.page > 1) { vibTap(); pdfRender(pdf.page - 1); }
    }
  }
}
#endif
