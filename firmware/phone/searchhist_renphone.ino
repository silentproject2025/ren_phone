// SEARCH_HIST_V1: riwayat pencarian bersama (Browser, Peta, Cuaca, Musik Online, Gutenberg).
// Panel muncul di antara kotak cari dan keyboard: ketuk baris = cari lagi, x = hapus satu,
// "Hapus semua" diketuk 2x. Disimpan di Preferences "srchhist" (ikut Backup/Restore).
// Semua akses dari loop utama (bukan dari task).

static const char* const SH_KEY[SH_APPS] = { "brw", "map", "wxa", "jam", "gut", "wik" };
static ShList   shL EXT_RAM_BSS_ATTR;
static char     shPk[SH_MAX * SH_LEN] EXT_RAM_BSS_ATTR;
static int      shCur = -1;        // app yang daftarnya sedang ada di shL
static uint32_t shArmMs = 0;       // ketukan pertama "Hapus semua"
static const int SH_HDR = 18, SH_ROW = 24, SH_X_W = 36, SH_CLR_W = 110;

static void shLoad(int id) {
  if (shCur == id) return;
  Preferences p;
  p.begin("srchhist", true);
  String v = p.getString(SH_KEY[id], "");
  p.end();
  shUnpack(shL, v.c_str());
  shCur = id; shArmMs = 0;
}

static void shSave() {
  shPack(shL, shPk);
  Preferences p;
  p.begin("srchhist", false);
  if (shL.n) p.putString(SH_KEY[shCur], shPk);
  else       p.remove(SH_KEY[shCur]);
  p.end();
}

void shRecord(int id, const char* q) {
  shLoad(id);
  if (shL.n && q && !strcmp(shL.it[0], q)) return;   // sudah teratas: hemat tulis flash
  if (shAdd(shL, q)) shSave();
}

// Jumlah baris yang muat & cocok; hdr = tinggi judul
static int shLayout(int id, const char* filter, int top, int* idx, int* hdr) {
  shLoad(id);
  int m = shMatch(shL, filter, idx);
  int avail = kbY() - 2 - top;
  *hdr = (avail >= SH_HDR + SH_ROW) ? SH_HDR : 0;
  int fit = (avail - *hdr) / SH_ROW;
  if (fit < 0) fit = 0;
  return m < fit ? m : fit;
}

bool shShown(int id, const char* filter, int top) {
  int idx[SH_MAX], hdr;
  return shLayout(id, filter, top, idx, &hdr) > 0;
}

void shDraw(LGFX_Sprite& s, int id, const char* filter, int top) {
  int idx[SH_MAX], hdr;
  int rows = shLayout(id, filter, top, idx, &hdr);
  if (rows <= 0) return;
  if (id == SH_JAM) s.fillRectAlpha(0, top, SCR_W, kbY() - 2 - top, 150, T().bg);   // SH_GLASS_V1: isi di belakang tembus samar
  else              s.fillRect(0, top, SCR_W, kbY() - 2 - top, T().bg);             // tutup isi di belakang
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (hdr) {
    s.setTextColor(T().subtext); s.setCursor(12, top + 5); s.print(RPTR("Riwayat"));
    bool armed = shArmMs && millis() - shArmMs < 3000;
    const char* c = armed ? RPTR("Ketuk lagi") : RPTR("Hapus semua");
    s.setTextColor(armed ? T().danger : T().accent);
    s.setCursor(SCR_W - 12 - (int)s.textWidth(c), top + 5); s.print(c);
  }
  for (int r = 0; r < rows; r++) {
    int y = top + hdr + r * SH_ROW;
    if (id == SH_JAM) s.fillRectAlpha(8, y + 1, SCR_W - 16, SH_ROW - 3, 90, T().surface);   // SH_GLASS_V1
    else              nyxAaRR(s, 8, y + 1, SCR_W - 16, SH_ROW - 3, 8, T().surface);
    char b[SH_LEN];
    strlcpy(b, shL.it[idx[r]], sizeof b);
    ccFitLabel(s, b, sizeof b, SCR_W - 24 - SH_X_W);
    s.setTextColor(T().text); s.setCursor(16, y + 7); s.print(b);
    int cx = SCR_W - 8 - SH_X_W / 2, cy = y + SH_ROW / 2;
    s.drawLine(cx - 3, cy - 4, cx + 3, cy + 2, T().subtext);
    s.drawLine(cx + 3, cy - 4, cx - 3, cy + 2, T().subtext);
  }
}

// 0 = bukan untuk panel, 1 = sudah ditangani, 2 = item dipilih (sudah disalin ke text)
int shTouch(int id, const char* filter, String& text, int x, int y, int top) {
  int idx[SH_MAX], hdr;
  int rows = shLayout(id, filter, top, idx, &hdr);
  if (rows <= 0 || y < top || y >= kbY() - 2) return 0;
  if (y < top + hdr) {
    if (x >= SCR_W - SH_CLR_W) {
      vibTap();
      if (shArmMs && millis() - shArmMs < 3000) { shL.n = 0; shSave(); shArmMs = 0; }
      else shArmMs = millis() | 1;
      needRedraw = true;
    }
    return 1;
  }
  int r = (y - top - hdr) / SH_ROW;
  if (r >= rows) return 1;
  vibTap(); needRedraw = true; shArmMs = 0;
  if (x >= SCR_W - 8 - SH_X_W) { shRemove(shL, idx[r]); shSave(); return 1; }
  text = shL.it[idx[r]];
  return 2;
}
