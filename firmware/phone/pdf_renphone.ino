// PDFLFX_V1: pembaca PDF. Halaman dirender Luckfox (mutool dari Update > Luckfox) jadi PNG, HP hanya menampilkan.
// Ketuk .pdf di File Explorer. Khusus Accretion v3 (SD Luckfox).
#if RP_LFX_LINK
#define PDF_PNG_MAX (1536u * 1024u)
static LGFX_Sprite EXT_RAM_BSS_ATTR pdfImg(&display);
static struct {
  bool on, busy, want, quiet, fresh; int page, pages, zoom, px, py, lx, ly, sx, sy; bool down, drag, atL, atR; unsigned long tapAt; String path; uint32_t key; unsigned long t0, poll; const char* msg;
} pdf;

static int pdfViewTop() { return 0; }                          // PDFAPP_V1: layar penuh
static int pdfViewH() { return SCR_H; }
bool pdfActive() { return pdf.on; }

static void vidLoaderDraw(LGFX_Sprite& g, float t, bool play);   // loader komet, doom_renphone.ino
static LGFX_Sprite EXT_RAM_BSS_ATTR pdfSpin(&display);

void pdfClose() {
  if (pdf.busy) lfxSD.termStop();
  pdf.on = pdf.busy = pdf.want = false; pdfImg.deleteSprite(); pdfSpin.deleteSprite(); pdf.path = ""; needRedraw = true;
}

// PDFLFX_LFXCACHE_V1: cache halaman dibuat dan disimpan Luckfox (.update/pdfc/<buku>/<lebar>_<hal>.png).
// PDFLFX_KEEP_V1: cache tetap ada setelah ditutup. <buku> = hash jalur + ukuran file. Semua cache dihapus
// kalau totalnya lewat 50 MB atau ruang kosong tinggal di bawah 10 MB.
// Sesudah halaman yang diminta jadi, Luckfox sendiri lanjut merender 3 halaman ke depan + 1 ke belakang.
static void pdfCachePath(char* out, size_t n, int page) { snprintf(out, n, "/.update/pdfc/%08lx/%d_%d.png", (unsigned long)pdf.key, SCR_W * pdf.zoom, page); }

static bool pdfStart() {
  char cmd[900];
  snprintf(cmd, sizeof cmd,
    "R=$(cat /userdata/accretion.root 2>/dev/null||echo /userdata/accretion);B=\"$R/.update/pdfc\";C=\"$B/%08lx\";"
    "M=/tmp/x.mutool;cmp -s \"$R/.bin/mutool\" $M||cp \"$R/.bin/mutool\" $M;chmod +x $M;"
    "kill $(cat /tmp/pdf.pid 2>/dev/null) 2>/dev/null;rm -f \"$B\"/*/t*.png;"
    "U=$(du -sk \"$B\" 2>/dev/null|cut -f1);A=$(df -k \"$R\"|awk 'END{print $(NF-2)}');"
    "[ ${U:-0} -gt 51200 -o ${A:-0} -lt 10240 ]&&rm -rf \"$B\";mkdir -p \"$C\";"
    "F=\"$R$(cat \"$R/.update/pdf.job\")\";W=%d;P=%d;"
    "N=$($M show \"$F\" trailer/Root/Pages/Count)||exit 1;echo $N;"
    "r(){ [ -f \"$C/${W}_$1.png\" ]||{ $M draw -q -w $W -h 2000 -o \"$C/t$$.png\" \"$F\" $1&&mv \"$C/t$$.png\" \"$C/${W}_$1.png\";};};"
    "r $P||exit 1;%s",
    (unsigned long)pdf.key, SCR_W * pdf.zoom, pdf.page,
    pdf.zoom == 1 ? "(for i in $((P+1)) $((P+2)) $((P+3)) $((P-1));do [ $i -ge 1 ]&&[ $i -le $N ]&&r $i;done)>/dev/null 2>&1 & echo $! >/tmp/pdf.pid" : ":");
  const int st = lfxSD.termStart(cmd);
  if (st == FS_EBADOP) { pdf.want = false; pdf.msg = "Update Luckfox dulu"; needRedraw = true; }
  if (st != FS_OK) return false;                                 // terminal masih sibuk: dicoba lagi
  pdf.want = pdf.fresh = false; pdf.busy = !pdf.quiet; pdf.poll = millis();
  return true;
}

static void pdfLoad(const char* file);

static void pdfRender(int page) {
  pdf.page = page; pdf.px = pdf.py = 0; pdf.msg = nullptr; pdf.t0 = pdf.poll = millis(); needRedraw = true;
  char c[48]; pdfCachePath(c, sizeof c, page);
  pdf.quiet = !pdf.fresh && lfxSD.exists(c);                     // sudah dirender Luckfox: tampilkan langsung
  if (pdf.quiet) pdfLoad(c); else pdfImg.deleteSprite();
  pdf.want = true;                                               // tetap jalankan: Luckfox lanjut menyiapkan halaman
  pdfStart();
}

bool pdfOpen(const String& path) {                               // false = bukan jalur Luckfox
  if (expUseFfat) return false;
  if (!lfxSD.exists("/.bin/mutool")) { showToast(RPTR("Jalankan Update Luckfox dulu")); vibWarn(); return true; }
  File j = lfxSD.open("/.update/pdf.job", FILE_WRITE);
  if (!j) { showToast(RPTR("Luckfox tidak menjawab")); return true; }
  j.print(path); j.close();
  uint32_t key = 2166136261u;                                    // FNV-1a: jalur + ukuran
  for (size_t i = 0; i < path.length(); i++) key = (key ^ (uint8_t)path[i]) * 16777619u;
  File src = lfxSD.open(path, FILE_READ);
  if (src) { key = (key ^ (uint32_t)src.size()) * 16777619u; src.close(); }
  pdf.key = key;
  pdf.on = true; pdf.path = path; pdf.pages = 0; pdf.zoom = 1; pdf.busy = false; pdf.fresh = true;
  pdfRender(1);
  return true;
}

static void pdfLoad(const char* file) {
  File f = lfxSD.open(file, FILE_READ);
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

void pdfDraw(LGFX_Sprite& s); void pdfPointer(bool touched, bool wasT, int x, int y);
void pdfTick() {                                                 // dipanggil tiap loop()
  if (!pdf.on) return;
  {                                                              // PDFDIAG2: sentuhan mentah + siapa yang menahannya
    static unsigned long at = 0; lgfx::touch_point_t p; const bool t = display.getTouch(&p);
    if (millis() - at >= (t ? 200UL : 2000UL)) {
      at = millis();
      Serial.printf("[PDFT] sentuh=%d x=%d y=%d was=%d scr=%d lock=%d cc=%d notif=%d sw=%d di=%d kb=%d pwr=%d lc=%d pull=%d drag=%d va=%d call=%d\n",
        t, t ? (int)p.x : -1, t ? (int)p.y : -1, (int)wasTouched, (int)curScreen(), (int)locked, (int)controlCenterOpen, (int)notifShadeOpen, (int)appSwitcherOpen,
        (int)diMenuOpen, (int)kbVisible, (int)powerMenuOpen, (int)lcOpen, (int)panelPullActive, (int)dragCloseActive, (int)vaOvActive(), (int)callOverlayActive());
#if !RP_TOUCH_ST77922
      Wire.beginTransmission(RP_TOUCH_ADDR); Wire.write((uint8_t)0x02);   // PDFDIAG3: tanya chip sentuh langsung
      const int err = Wire.endTransmission(false);
      const int got = err ? 0 : (int)Wire.requestFrom((int)RP_TOUCH_ADDR, 1);
      const int jari = got == 1 ? (Wire.read() & 0x0F) : -1;
      Serial.printf("[PDFI] ok=%d err=%d jari=%d sda=%d scl=%d\n", (int)display.touchOk(), err, jari, digitalRead(rpPinV[DP_TCH_SDA]), digitalRead(rpPinV[DP_TCH_SCL]));
#endif
    }
  }
  static unsigned long hb = 0;                                   // PDFDIAG
  if (millis() - hb >= 1000) { hb = millis(); Serial.printf("[PDF] hidup busy=%d want=%d hal=%d img=%dx%d psram=%u\n", pdf.busy, pdf.want, pdf.page, (int)pdfImg.width(), (int)pdfImg.height(), (unsigned)ESP.getFreePsram()); }
  static unsigned long spinAt = 0;
  if ((pdf.busy || (pdf.want && !pdf.quiet)) && millis() - spinAt >= 33) { spinAt = millis(); needRedraw = true; }
  if (pdf.want) {
    if (millis() - pdf.poll < 250) return;
    pdf.poll = millis();
    if (!pdfStart() && millis() - pdf.t0 > 25000) { pdf.want = false; if (!pdf.quiet) pdf.msg = "Luckfox sibuk, coba lagi"; needRedraw = true; }
    return;
  }
  if (!pdf.busy || millis() - pdf.poll < 250) return;
  pdf.poll = millis();
  uint8_t o[96]; uint16_t n = 0; uint32_t running = 0, code = 0;
  if (lfxSD.termRead(0, o, sizeof o - 1, &n, &running, &code) != FS_OK || running) {
    if (millis() - pdf.t0 > 25000) { lfxSD.termStop(); pdf.busy = false; pdf.msg = "Waktu habis"; needRedraw = true; }
    return;
  }
  o[n] = 0; pdf.busy = false; needRedraw = true;
  if (code) { pdf.msg = code == 124 ? "Halaman terlalu berat" : "PDF rusak / terkunci"; return; }
  pdf.pages = atoi((const char*)o);
  char c[48]; pdfCachePath(c, sizeof c, pdf.page);
  pdfLoad(c);
}

// PDFLFX_GESTUR_V2: tanpa tombol. Geser kiri/kanan = ganti halaman, geser = gulir, ketuk dua kali = zoom,
// geser dari tepi kiri = tutup (gestur sistem, lihat expBackStep).
void pdfDraw(LGFX_Sprite& s) {
  const int top = pdfViewTop(), h = pdfViewH();
  s.fillSprite(TFT_BLACK);
  if (pdfImg.width() > 0) {
    pdf.px = constrain(pdf.px, 0, max(0, (int)pdfImg.width() - SCR_W));
    pdf.py = constrain(pdf.py, 0, max(0, (int)pdfImg.height() - h));
    pdfImg.pushSprite(&s, -pdf.px, top + max(0, (h - (int)pdfImg.height()) / 2) - pdf.py);
  }
  if (pdf.busy || (pdf.want && !pdf.quiet)) {                    // loader komet seperti saat boot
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
  if (touched != wasT) Serial.printf("[PDF] %s x=%d y=%d down=%d drag=%d py=%d\n", touched ? "tekan" : "lepas", x, y, pdf.down, pdf.drag, pdf.py);   // PDFDIAG
  if (touched && !wasT) {
    pdf.down = x > 12 && x < SCR_W - 12 && y >= 24 && y < SCR_H - 16;       // tepi kiri & home bar milik sistem
    pdf.sx = pdf.lx = x; pdf.sy = pdf.ly = y; pdf.drag = false;
    const int maxX = pdfImg.width() - SCR_W;
    pdf.atL = pdf.px <= 0; pdf.atR = pdf.px >= maxX;             // saat zoom: ganti halaman hanya bila mulai dari tepi
  } else if (touched && pdf.down) {
    if (abs(x - pdf.sx) > 8 || abs(y - pdf.sy) > 8) pdf.drag = true;
    if (pdf.drag) { pdf.px -= x - pdf.lx; pdf.py -= y - pdf.ly; needRedraw = true; }
    pdf.lx = x; pdf.ly = y;
  } else if (!touched && wasT && pdf.down) {
    pdf.down = false;
    if (pdf.busy || (pdf.want && !pdf.quiet)) return;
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
