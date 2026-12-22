// PDFLFX_V1: pembaca PDF. Halaman dirender Luckfox (mutool dari Update > Luckfox) jadi PNG, HP hanya menampilkan.
// Ketuk .pdf di File Explorer. Khusus Accretion v3 (SD Luckfox).
#if RP_LFX_LINK
#define PDF_PNG_MAX (1536u * 1024u)
// PDFLFX_PREFETCH_V1: halaman di depan dirender diam-diam selagi membaca. Dua lapis cache di PSRAM:
// PNG mentah (hal-1 .. hal+3) dan 3 halaman siap tampil (sebelumnya, sekarang, berikutnya).
#define PDF_NPNG 5
#define PDF_AHEAD 3
static LGFX_Sprite EXT_RAM_BSS_ATTR pdfSp0(&display), pdfSp1(&display), pdfSp2(&display), pdfSpin(&display);
static LGFX_Sprite* const pdfSp[3] = { &pdfSp0, &pdfSp1, &pdfSp2 };
static int pdfSpPage[3];                                       // 0 = kosong
static struct { int page; uint8_t* b; size_t n; } pdfPng[PDF_NPNG];   // page != 0 && !b = gagal
static struct {
  bool on; int page, pages, zoom, px, py, lx, ly, sx, sy; bool down, drag, atL, atR; unsigned long tapAt, touchAt, spinAt, t0; String path; const char* msg;
} pdf;
static struct { int page; bool started; uint8_t* b; size_t n, got; unsigned long t0, poll; File f; } pdfJob;   // page 0 = nganggur

static int pdfViewTop() { return 0; }                          // PDFAPP_V1: layar penuh
static int pdfViewH() { return SCR_H; }
bool pdfActive() { return pdf.on; }
static void vidLoaderDraw(LGFX_Sprite& g, float t, bool play);  // loader komet, doom_renphone.ino

static int pdfSpFind(int page) { for (int i = 0; i < 3; i++) if (pdfSpPage[i] == page) return i; return -1; }
static int pdfPngFind(int page) { for (int i = 0; i < PDF_NPNG; i++) if (pdfPng[i].page == page) return i; return -1; }
static void pdfPngDrop(int i) { free(pdfPng[i].b); pdfPng[i].b = nullptr; pdfPng[i].n = 0; pdfPng[i].page = 0; }

static void pdfJobCancel() {
  if (pdfJob.started) lfxSD.termStop();                        // hanya perintah milik kita
  if (pdfJob.f) pdfJob.f.close();
  free(pdfJob.b); pdfJob.b = nullptr; pdfJob.page = 0; pdfJob.started = false;
}

static void pdfFlush() {
  pdfJobCancel();
  for (int i = 0; i < 3; i++) { pdfSp[i]->deleteSprite(); pdfSpPage[i] = 0; }
  for (int i = 0; i < PDF_NPNG; i++) pdfPngDrop(i);
}

void pdfClose() {
  pdfFlush(); pdfSpin.deleteSprite();
  pdf.on = false; pdf.path = ""; needRedraw = true;
}

// Simpan hasil (b == nullptr = gagal). Yang dibuang: slot kosong, kalau tidak ada halaman terjauh.
static void pdfPngStore(int page, uint8_t* b, size_t n) {
  int v = 0, far = -1;
  for (int i = 0; i < PDF_NPNG; i++) {
    const int d = pdfPng[i].page ? abs(pdfPng[i].page - pdf.page) : 1000000;
    if (d > far) { far = d; v = i; }
  }
  pdfPngDrop(v); pdfPng[v].page = page; pdfPng[v].b = b; pdfPng[v].n = n;
}

static bool pdfDecode(int page) {
  const int k = pdfPngFind(page);
  if (k < 0 || !pdfPng[k].b) return false;
  int v = 0, far = -1;
  for (int i = 0; i < 3; i++) {
    const int d = pdfSpPage[i] ? abs(pdfSpPage[i] - pdf.page) : 1000000;
    if (d > far) { far = d; v = i; }
  }
  LGFX_Sprite& s = *pdfSp[v];
  s.deleteSprite(); s.setPsram(true); pdfSpPage[v] = 0;
  int w = 0, h = 0;
  bool ok = rpPngDims(pdfPng[k].b, pdfPng[k].n, &w, &h) && s.createSprite(w, h);
  if (ok) { s.fillSprite(TFT_WHITE); ok = s.drawPng(pdfPng[k].b, pdfPng[k].n, 0, 0); }
  if (!ok) { s.deleteSprite(); pdfPngDrop(k); pdfPng[k].page = page; return false; }
  pdfSpPage[v] = page; return true;
}

// Halaman yang perlu dirender: yang sedang dibuka dulu, lalu di depan, lalu satu di belakang.
static int pdfWant() {
  auto need = [](int p) { return pdfSpFind(p) < 0 && pdfPngFind(p) < 0; };
  if (need(pdf.page)) return pdf.page;
  if (pdf.zoom != 1 || !pdf.pages) return 0;                   // zoom 2x: gambar besar, tanpa prefetch
  for (int d = 1; d <= PDF_AHEAD; d++) if (pdf.page + d <= pdf.pages && need(pdf.page + d)) return pdf.page + d;
  if (pdf.page > 1 && need(pdf.page - 1)) return pdf.page - 1;
  return 0;
}

static void pdfJobFail(const char* why) {
  const int p = pdfJob.page;
  pdfJobCancel();
  pdfPngStore(p, nullptr, 0);
  if (p == pdf.page) { pdf.msg = why; needRedraw = true; }
}

static void pdfJobStart() {
  char cmd[512];
  snprintf(cmd, sizeof cmd,
    "R=$(cat /userdata/accretion.root 2>/dev/null||echo /userdata/accretion);"
    "M=/tmp/x.mutool;cmp -s \"$R/.bin/mutool\" $M||cp \"$R/.bin/mutool\" $M;chmod +x $M;"
    "F=\"$R$(cat \"$R/.update/pdf.job\")\";"
    "$M show \"$F\" trailer/Root/Pages/Count&&$M draw -q -w %d -h 2000 -o \"$R/.update/pdf.png\" \"$F\" %d",
    SCR_W * pdf.zoom, pdfJob.page);
  lfxSD.remove("/.update/pdf.png");
  const int st = lfxSD.termStart(cmd);
  if (st == FS_OK) pdfJob.started = true;
  else if (st == FS_EBADOP) pdfJobFail("Update Luckfox dulu");
  // selain itu terminal masih sibuk (mis. job yang baru dibatalkan): dicoba lagi
}

static void pdfShow(int page) {                                // pindah halaman
  pdf.page = page; pdf.px = pdf.py = 0; pdf.msg = nullptr; pdf.t0 = millis(); needRedraw = true;
  const int k = pdfPngFind(page);
  if (k >= 0 && !pdfPng[k].b) pdfPngDrop(k);                   // dulu gagal: coba sekali lagi
  if (pdfJob.page && pdfJob.page != page && !pdfJob.b && pdfSpFind(page) < 0 && pdfPngFind(page) < 0) pdfJobCancel();
}

bool pdfOpen(const String& path) {                             // false = bukan jalur Luckfox
  if (expUseFfat) return false;
  if (!lfxSD.exists("/.bin/mutool")) { showToast(RPTR("Jalankan Update Luckfox dulu")); vibWarn(); return true; }
  pdfFlush();
  File j = lfxSD.open("/.update/pdf.job", FILE_WRITE);
  if (!j) { showToast(RPTR("Luckfox tidak menjawab")); return true; }
  j.print(path); j.close();
  pdf.on = true; pdf.path = path; pdf.pages = 0; pdf.zoom = 1;
  pdfShow(1);
  return true;
}

// Ambil pdf.png sedikit demi sedikit (maks ~12 ms per putaran) supaya layar tetap responsif.
static void pdfJobFetch() {
  const unsigned long t = millis();
  do {
    const size_t left = pdfJob.n - pdfJob.got;
    const size_t got = pdfJob.f.read(pdfJob.b + pdfJob.got, left > 4096 ? 4096 : left);
    if (!got) { pdfJobFail("Halaman gagal dimuat"); return; }
    pdfJob.got += got;
  } while (pdfJob.got < pdfJob.n && millis() - t < 12);
  if (pdfJob.got < pdfJob.n) return;
  pdfJob.f.close();
  pdfPngStore(pdfJob.page, pdfJob.b, pdfJob.n);
  pdfJob.b = nullptr; pdfJob.page = 0;
}

void pdfDraw(LGFX_Sprite& s); void pdfPointer(bool touched, bool wasT, int x, int y);
void pdfTick() {                                               // dipanggil tiap loop()
  if (!pdf.on) return;
  const unsigned long now = millis();
  const bool idle = !pdf.down && now - pdf.touchAt > 300;

  if (!pdf.msg && pdfSpFind(pdf.page) < 0) {
    if (now - pdf.spinAt >= 33) { pdf.spinAt = now; needRedraw = true; }   // animasi loader
    if (pdfDecode(pdf.page)) needRedraw = true;
    else if (pdfPngFind(pdf.page) >= 0) { pdf.msg = "Halaman gagal dimuat"; needRedraw = true; }
    else if (now - pdf.t0 > 25000) { pdfJobCancel(); pdfPngStore(pdf.page, nullptr, 0); pdf.msg = "Waktu habis"; needRedraw = true; }
  } else if (idle && pdf.zoom == 1 && pdf.page < pdf.pages && pdfSpFind(pdf.page + 1) < 0) {
    pdfDecode(pdf.page + 1);                                   // siapkan halaman berikutnya
  }

  if (!pdfJob.page) {
    const int p = pdfWant();
    if (p && (p == pdf.page ? !pdf.msg : idle)) { pdfJob.page = p; pdfJob.started = false; pdfJob.t0 = now; pdfJob.poll = now - 250; }
    return;
  }
  if (pdfJob.b) { if (pdfJob.page == pdf.page || idle) pdfJobFetch(); return; }
  if (now - pdfJob.poll < 250) return;
  pdfJob.poll = now;
  if (now - pdfJob.t0 > 25000) { pdfJobFail("Luckfox sibuk, coba lagi"); return; }
  if (!pdfJob.started) { pdfJobStart(); return; }
  uint8_t o[96]; uint16_t n = 0; uint32_t running = 0, code = 0;
  if (lfxSD.termRead(0, o, sizeof o - 1, &n, &running, &code) != FS_OK || running) return;
  o[n] = 0; pdfJob.started = false;
  if (code) { pdfJobFail(code == 124 ? "Halaman terlalu berat" : "PDF rusak / terkunci"); return; }
  if (atoi((const char*)o) > 0) { pdf.pages = atoi((const char*)o); needRedraw = true; }
  pdfJob.f = lfxSD.open("/.update/pdf.png", FILE_READ);
  const size_t sz = pdfJob.f ? pdfJob.f.size() : 0;
  if (sz < 24 || sz > PDF_PNG_MAX) { pdfJobFail("Halaman gagal dimuat"); return; }
  pdfJob.b = (uint8_t*)ps_malloc(sz); pdfJob.n = sz; pdfJob.got = 0;
  if (!pdfJob.b) pdfJobFail("PSRAM tidak cukup");
}

// PDFLFX_GESTUR_V2: tanpa tombol. Geser kiri/kanan = ganti halaman, geser = gulir, ketuk dua kali = zoom,
// geser dari tepi kiri = tutup (gestur sistem, lihat expBackStep).
void pdfDraw(LGFX_Sprite& s) {
  const int top = pdfViewTop(), h = pdfViewH();
  s.fillSprite(TFT_BLACK);
  const int k = pdfSpFind(pdf.page);
  if (k >= 0) {
    LGFX_Sprite& img = *pdfSp[k];
    pdf.px = constrain(pdf.px, 0, max(0, (int)img.width() - SCR_W));
    pdf.py = constrain(pdf.py, 0, max(0, (int)img.height() - h));
    img.pushSprite(&s, -pdf.px, top + max(0, (h - (int)img.height()) / 2) - pdf.py);
  } else if (!pdf.msg) {                                       // loader komet seperti saat boot
    if (pdfSpin.width() == 0) { pdfSpin.setPsram(true); pdfSpin.setColorDepth(16); pdfSpin.createSprite(2 * BL_EXT + 1, 2 * BL_EXT + 1); }
    if (pdfSpin.width() > 0) { vidLoaderDraw(pdfSpin, (millis() - pdf.t0) / 1000.0f, false); pdfSpin.pushSprite(&s, SCR_W / 2 - BL_EXT, top + h / 2 - BL_EXT); }
  }
  if (pdf.msg) { s.setTextColor(T().text, T().surface); s.setCursor(12, top + h / 2); s.print(pdf.msg); }
  if (pdf.pages > 0) {
    char num[16]; snprintf(num, sizeof num, "%d / %d", pdf.page, pdf.pages);
    const int tw = (int)strlen(num) * 6, ny = SCR_H - 34;   // pil di atas home bar
    s.fillRoundRect((SCR_W - tw) / 2 - 8, ny - 5, tw + 16, 18, 9, TFT_BLACK);
    s.setTextColor(TFT_WHITE); s.setCursor((SCR_W - tw) / 2, ny); s.print(num);
  }
}

void pdfPointer(bool touched, bool wasT, int x, int y) {
  if (touched) pdf.touchAt = millis();
  const int k = pdfSpFind(pdf.page);
  if (touched && !wasT) {
    pdf.down = x > 12 && x < SCR_W - 12 && y >= 24 && y < SCR_H - 16;       // tepi kiri & home bar milik sistem
    pdf.sx = pdf.lx = x; pdf.sy = pdf.ly = y; pdf.drag = false;
    const int maxX = (k >= 0 ? (int)pdfSp[k]->width() : 0) - SCR_W;
    pdf.atL = pdf.px <= 0; pdf.atR = pdf.px >= maxX;             // saat zoom: ganti halaman hanya bila mulai dari tepi
  } else if (touched && pdf.down) {
    if (abs(x - pdf.sx) > 8 || abs(y - pdf.sy) > 8) pdf.drag = true;
    if (pdf.drag) { pdf.px -= x - pdf.lx; pdf.py -= y - pdf.ly; needRedraw = true; }
    pdf.lx = x; pdf.ly = y;
  } else if (!touched && wasT && pdf.down) {
    pdf.down = false;
    const int dx = pdf.lx - pdf.sx, dy = pdf.ly - pdf.sy;
    if (!pdf.drag) {
      if (millis() - pdf.tapAt < 350) { pdf.tapAt = 0; pdf.zoom = 3 - pdf.zoom; vibTap(); pdfFlush(); pdfShow(pdf.page); }
      else pdf.tapAt = millis();
    } else if (abs(dx) >= 60 && abs(dx) > abs(dy) * 3 / 2) {
      if (dx < 0 && pdf.atR && pdf.page < pdf.pages) { vibTap(); pdfShow(pdf.page + 1); }
      else if (dx > 0 && pdf.atL && pdf.page > 1) { vibTap(); pdfShow(pdf.page - 1); }
    }
  }
}
// PDFAPP_V1: app "PDF" = daftar semua .pdf (folder utama + dua tingkat subfolder), ketuk untuk membaca.
#define PDFL_MAX 48
static struct { String path[PDFL_MAX]; int n, top, sy, ly, acc; bool down, drag; } pdfl;
static const int PDFL_Y = 44, PDFL_H = 40;
static int pdflRows() { return (SCR_H - 10 - PDFL_Y) / PDFL_H; }

static void pdflScan(const String& dir, int depth) {
  File d = lfxSD.open(dir.c_str());
  if (!d) return;
  for (File f = d.openNextFile(); f && pdfl.n < PDFL_MAX; f = d.openNextFile()) {
    String name = f.name();
    if (name.startsWith(".")) continue;
    String full = (dir == "/" ? dir : dir + "/") + name;
    if (f.isDirectory()) { if (depth < 2) pdflScan(full, depth + 1); continue; }
    String low = name; low.toLowerCase();
    if (low.endsWith(".pdf")) pdfl.path[pdfl.n++] = full;
  }
  d.close();
}

void pdfAppEnter() { expUseFfat = false; pdfl.n = pdfl.top = 0; pdfl.down = false; if (lfxSD.ping()) pdflScan("/", 0); needRedraw = true; }
void pdfAppExit() { pdfClose(); }

void drawPdfApp(LGFX_Sprite& s) {
  if (pdf.on) { pdfDraw(s); drawToast(s); return; }
  s.fillSprite(T().bg); drawStatusBar(s);
  s.setTextColor(T().text); s.setCursor(12, 28); s.print("PDF");
  if (!pdfl.n) { s.setCursor(12, PDFL_Y + 20); s.print("Belum ada file PDF di kartu SD"); }
  for (int i = 0; i < pdflRows() && pdfl.top + i < pdfl.n; i++) {
    const String& p = pdfl.path[pdfl.top + i];
    String name = p.substring(p.lastIndexOf('/') + 1);
    const int maxC = (SCR_W - 40) / 6;
    if ((int)name.length() > maxC) name = name.substring(0, maxC - 2) + "..";
    const int y = PDFL_Y + i * PDFL_H;
    s.fillRoundRect(8, y, SCR_W - 16, PDFL_H - 6, 8, T().surface);
    s.setTextColor(T().text); s.setCursor(20, y + 13); s.print(name.c_str());
  }
  drawBack(s); drawToast(s);
}

void pdfAppTouch(int x, int y, bool held, bool isNew) {
  if (pdf.on) { pdfPointer(held || isNew, !isNew, x, y); return; }
  if (isNew) { pdfl.down = y >= PDFL_Y && y < PDFL_Y + pdflRows() * PDFL_H; pdfl.drag = false; pdfl.sy = pdfl.ly = y; pdfl.acc = 0; }
  else if (held && pdfl.down) {
    if (abs(y - pdfl.sy) > 8) pdfl.drag = true;
    if (pdfl.drag) {
      pdfl.acc += pdfl.ly - y;
      const int step = pdfl.acc / PDFL_H;
      if (step) { pdfl.top = constrain(pdfl.top + step, 0, max(0, pdfl.n - pdflRows())); pdfl.acc -= step * PDFL_H; needRedraw = true; }
    }
    pdfl.ly = y;
  } else if (!held && pdfl.down) {
    pdfl.down = false;
    const int i = pdfl.top + (pdfl.sy - PDFL_Y) / PDFL_H;
    if (!pdfl.drag && i < pdfl.n) {
      if (!pdfOpen(pdfl.path[i])) showToast(RPTR("Butuh SD Luckfox"));
      needRedraw = true;
    }
  }
}
#endif
