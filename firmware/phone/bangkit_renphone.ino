// =====================================================================
// bangkit_renphone.ino -- app HARI BANGKIT (SCR_BANGKIT, ikon '^').   // BANGKIT_V1
// Pelacak kebiasaan harian: centang tiap hari, streak, lencana, kalender 12 minggu. Satu kebiasaan bisa ditautkan ke GitHub:
// hari yang ada push (repo publik) tercentang otomatis.
//   * Inti (format berkas, streak, lencana, pemindai GitHub) = bangkit_core.h, teruji di PC: tests/bangkit/run.sh.
//   * Disimpan di SD (/bangkit.dat; tanpa SD -> FFat) DAN di database Supabase-mu (slot "streak", terenkripsi di perangkat; lihat
//     backup_vault_renphone.ino + supabase/vault.sql). Salinan yang savedAt-nya lebih baru menang.
//   * GitHub: GET https://api.github.com/users/<nama>/events/public?per_page=100 tanpa kunci (batas 60 permintaan/jam per IP).
//     Balasan dibaca sebagai aliran (BgGhScan), tidak pernah ditampung utuh. Hanya PushEvent REPO PUBLIK yang terhitung, dan GitHub
//     hanya menyimpan 90 hari / 300 kejadian terakhir. Zona waktu = GMT_OFFSET firmware.
// ATURAN PROYEK: fungsi publik hanya bertipe primitif; layout dari SCR_W/SCR_H; tidak ada parameter struct (bug prototype arduino-cli).
// =====================================================================
#include "bangkit_core.h"

#define BG_FILE        "/bangkit.dat"
#define BG_GH_DEFAULT_USER "silentproject2025"
#define BG_ROW_H       50
#define BG_ROW_GAP     4
#define BG_STATUS_N    44
#define BG_GH_REFRESH_MS (10UL * 60UL * 1000UL)
#define BG_GH_BODY_MAX (1024UL * 1024UL)    // batas baca balasan GitHub (jaga-jaga)

static BgHabit  bgH[BG_MAX]   EXT_RAM_BSS_ATTR;
static BgHabit  bgTmp[BG_MAX] EXT_RAM_BSS_ATTR;
static uint8_t  bgBuf[20000]  EXT_RAM_BSS_ATTR;
static BgGhScan bgGhS         EXT_RAM_BSS_ATTR;
static int      bgN = 0;
static char     bgUser[BG_USER + 1] = BG_GH_DEFAULT_USER;
static char     bgTmpUser[BG_USER + 1];
static uint32_t bgSavedAt = 0;
static bool     bgLoaded = false, bgDirty = false, bgPushing = false;
static unsigned long bgDirtyMs = 0, bgPullRetryMs = 0, bgTickMs = 0, bgNudgeMs = 0;
static uint8_t  bgPullState = 0;                 // 0 belum | 1 menunggu | 2 selesai
static uint8_t  bgView = 0;                      // 0 daftar | 1 detail | 2 habit baru | 3 GitHub
static int      bgSel = -1;
static String   bgInput;
static bool     bgNewLink = false;               // habit baru ditautkan ke GitHub
static unsigned long bgDelArm = 0;
static float    bgScroll = 0;
static bool     bgDrag = false;
static int      bgLastY = 0;
static int32_t  bgNudgeDay = -1;
static char     bgStatus[BG_STATUS_N] = "";
static char     bgGhMsg[BG_STATUS_N] = "";

// ---- GitHub (task terpisah) ----
static volatile uint8_t bgGhState = 0;           // 0 idle | 1 jalan | 2 selesai ok | 3 selesai gagal
static volatile int     bgGhErr = 0;             // 1 jaringan | 2 pengguna tak ada | 3 batas laju | 4 HTTP lain | 5 RAM
static volatile int     bgGhHttp = 0;
static unsigned long    bgGhLast = 0;
static TaskHandle_t     bgGhTaskHandle = NULL;
static StackType_t*     bgGhTaskStack = nullptr;
static StaticTask_t*    bgGhTaskTCB = nullptr;

static const char* bgPresetName(int i) {
  switch (i) {
    case 0:  return RPTR("Olahraga");
    case 1:  return RPTR("Tidur cukup");
    case 2:  return RPTR("Ngoding");
    case 3:  return RPTR("Baca buku");
    case 4:  return RPTR("Minum air");
    default: return RPTR("Meditasi");
  }
}

static uint32_t bgNow() {
  if (!ntpSynced) return 0;
  time_t t = time(nullptr);
  return t > 1600000000 ? (uint32_t)t : 0;
}
static int32_t bgToday() {                                       // nomor hari lokal, -1 = jam belum sinkron
  uint32_t n = bgNow();
  return n ? dcDayOf((int64_t)n + GMT_OFFSET + DST_OFFSET) : -1;
}
static void bgSetStatus(const char* m) { strlcpy(bgStatus, m ? m : "", sizeof(bgStatus)); needRedraw = true; }
static int bgLinked() { for (int i = 0; i < bgN; i++) if (bgH[i].flags & BG_F_GITHUB) return i; return -1; }

// ---------------------------------------------------------------------
// Penyimpanan lokal
// ---------------------------------------------------------------------
static fs::FS* bgFs() { if (sdReady) return &SD_MMC; if (ffatReady) return &FFat; return nullptr; }
static void bgSaveLocal() {
  fs::FS* fsx = bgFs(); if (!fsx) return;
  size_t L = bgSerialize(bgH, bgN, bgUser, bgSavedAt, bgBuf, sizeof(bgBuf));
  if (!L) return;
  File f = fsx->open(BG_FILE, FILE_WRITE);
  if (f) { f.write(bgBuf, L); f.close(); }
}
static void bgLoadLocal() {
  bgN = 0; bgSavedAt = 0;
  fs::FS* fsx = bgFs(); if (!fsx || !fsx->exists(BG_FILE)) return;
  File f = fsx->open(BG_FILE, FILE_READ); if (!f) return;
  size_t n = f.size();
  if (n == 0 || n > sizeof(bgBuf)) { f.close(); return; }
  size_t got = f.read(bgBuf, n); f.close();
  uint32_t sv = 0; char us[BG_USER + 1];
  int c = bgParse(bgBuf, got, bgH, BG_MAX, us, sizeof(us), &sv);
  if (c >= 0) { bgN = c; bgSavedAt = sv; strlcpy(bgUser, us, sizeof(bgUser)); }
}
static void bgChanged() {
  uint32_t now = bgNow();
  bgSavedAt = (now > bgSavedAt) ? now : bgSavedAt + 1;
  bgSaveLocal();
  bgDirty = true; bgDirtyMs = millis();
  bgSetStatus(RPTR("Menunggu sinkron cloud..."));
}

// ---------------------------------------------------------------------
// Cloud (vault, slot 1)
// ---------------------------------------------------------------------
static void bgCloudPush() {
  size_t L = bgSerialize(bgH, bgN, bgUser, bgSavedAt, bgBuf, sizeof(bgBuf));
  if (L < 5) return;
  if (vaultStart(VT_OP_PUT, 1, bgBuf, L)) { bgDirty = false; bgPushing = true; bgSetStatus(RPTR("Menyimpan ke cloud...")); }
  else bgDirtyMs = millis() + 12000;
}
static void bgOnVault(int op, int code) {
  if (op == VT_OP_PUT) {
    bgPushing = false;
    if (code == VT_OK) bgSetStatus(RPTR("Tersimpan di cloud"));
    else { bgDirty = true; bgDirtyMs = millis() + (code == VT_WAIT ? 2000 : 27000); bgSetStatus(vaultMsg(code)); }
    return;
  }
  if (code == VT_OK) {
    size_t n = 0; const uint8_t* d = vaultResData(&n); uint32_t rs = 0;
    int c = d ? bgParse(d, n, bgTmp, BG_MAX, bgTmpUser, sizeof(bgTmpUser), &rs) : -1;
    if (c >= 0 && bgRemoteWins(bgSavedAt, rs)) {
      memcpy(bgH, bgTmp, sizeof(BgHabit) * (size_t)BG_MAX);
      bgN = c; bgSavedAt = rs; strlcpy(bgUser, bgTmpUser, sizeof(bgUser)); bgSaveLocal();
      bgSetStatus(RPTR("Disinkronkan dari cloud"));
    } else if (c >= 0 && bgSavedAt != rs) { bgDirty = true; bgDirtyMs = millis(); }
    else if (c >= 0) bgSetStatus(RPTR("Sinkron dengan cloud"));
    else bgSetStatus(RPTR("Data cloud rusak, diabaikan"));
    bgPullState = 2;
  } else if (code == VT_NONE) {
    bgPullState = 2;
    if (bgN > 0) { bgDirty = true; bgDirtyMs = millis(); }
  } else {
    bgPullState = 0; bgPullRetryMs = millis() + 30000; bgSetStatus(vaultMsg(code));
  }
  vaultResFree();
}

// ---------------------------------------------------------------------
// GitHub
// ---------------------------------------------------------------------
struct BgSink : public Stream {                                   // memberi makan pemindai per potongan, tanpa menampung balasan
  size_t total = 0; bool over = false;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* p, size_t l) override {
    total += l;
    if (total > BG_GH_BODY_MAX) { over = true; return l; }
    bgGhFeedBuf(&bgGhS, p, l);
    return l;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

static void bgGhTaskFunc(void* parameter) {
  (void)parameter;
  int err = 1, httpCode = 0;
  if (WiFi.status() == WL_CONNECTED) {
    nasaWaitForHeap();
    WiFiClientSecure client; client.setInsecure(); client.setTimeout(15000);
    HTTPClient http; http.setTimeout(20000); http.setConnectTimeout(10000);
    char url[160]; snprintf(url, sizeof(url), "https://api.github.com/users/%s/events/public?per_page=100", bgUser);
    if (http.begin(client, url)) {
      http.setUserAgent("RenPhone-ESP32S3 (Hari Bangkit)");
      http.addHeader("Accept", "application/vnd.github+json");
      http.addHeader("X-GitHub-Api-Version", "2022-11-28");
      bgGhInit(&bgGhS, GMT_OFFSET + DST_OFFSET);
      int code = http.GET(); httpCode = code;
      if (code == HTTP_CODE_OK) {
        BgSink sk; http.writeToStream(&sk);
        err = sk.over ? 5 : 0;
      } else if (code == 404) err = 2;
      else if (code == 403 || code == 429) err = 3;
      else if (code <= 0) err = 1;
      else err = 4;
      http.end();
    }
  }
  bgGhErr = err; bgGhHttp = httpCode;
  bgGhState = (err == 0) ? 2 : 3;
  bgGhTaskHandle = NULL;
  vTaskDelete(NULL);
}
static void bgGhStart() {
  if (bgGhState == 1 || bgGhTaskHandle != NULL) return;
  if (!wifiConnected) { strlcpy(bgGhMsg, RPTR("WiFi belum terhubung"), sizeof(bgGhMsg)); needRedraw = true; return; }
  if (!bgUserOk(bgUser)) { strlcpy(bgGhMsg, RPTR("Isi nama pengguna GitHub dulu"), sizeof(bgGhMsg)); needRedraw = true; return; }
  bgGhLast = millis();
  if (!nasaHeapReadyForTask()) { bgGhErr = 5; bgGhState = 3; return; }
  bgGhState = 1;
  strlcpy(bgGhMsg, RPTR("Mengambil dari GitHub..."), sizeof(bgGhMsg));
  BaseType_t res = createTaskPsramStack(bgGhTaskFunc, "bgGhTask", 12288, NULL, &bgGhTaskStack, &bgGhTaskTCB, &bgGhTaskHandle, 1);
  if (res != pdPASS) { bgGhState = 3; bgGhErr = 5; bgGhTaskHandle = NULL; }
  needRedraw = true;
}
static void bgGhApply() {                                         // dipanggil dari bgPoll bila bgGhState 2/3
  if (bgGhState == 2) {
    int li = bgLinked(); int add = 0;
    if (li >= 0) {
      for (int k = 0; k < bgGhS.nd; k++) if (bgSet(bgH[li], bgGhS.days[k])) add++;
      if (add > 0) bgChanged();
    }
    int32_t td = bgToday();
    int rec = 0; if (td >= 0) for (int k = 0; k < bgGhS.nd; k++) if (bgGhS.days[k] > td - 30 && bgGhS.days[k] <= td) rec++;
    snprintf(bgGhMsg, sizeof(bgGhMsg), "%s: %d %s", RPTR("GitHub"), rec, RPTR("hari aktif (30 hari)"));
  } else {
    switch ((int)bgGhErr) {
      case 2:  strlcpy(bgGhMsg, RPTR("Pengguna GitHub tidak ditemukan"), sizeof(bgGhMsg)); break;
      case 3:  strlcpy(bgGhMsg, RPTR("Batas GitHub tercapai, coba nanti"), sizeof(bgGhMsg)); break;
      case 4:  snprintf(bgGhMsg, sizeof(bgGhMsg), "GitHub HTTP %d", (int)bgGhHttp); break;
      case 5:  strlcpy(bgGhMsg, RPTR("RAM kurang, coba lagi nanti"), sizeof(bgGhMsg)); break;
      default: strlcpy(bgGhMsg, RPTR("Gagal tersambung ke GitHub"), sizeof(bgGhMsg)); break;
    }
  }
  bgGhState = 0; needRedraw = true;
}

// dipanggil tiap putaran loop dari featuresLoopPoll()
void bgPoll() {
  unsigned long ms = millis();
  if (!bgLoaded) {
    if (sdReady || ffatReady || ms > 20000UL) { bgLoadLocal(); bgLoaded = true; }
    return;
  }
  { int op = 0, code = 0; if (vaultTake(1, &op, &code)) bgOnVault(op, code); }
  if (bgGhState >= 2) bgGhApply();
  if (locked || gameModeActive) return;

  if (wifiConnected && ntpSynced && !vaultBusy()) {
    if (bgPullState == 0 && ms > 9000UL && ms >= bgPullRetryMs) {
      if (vaultStart(VT_OP_GET, 1, nullptr, 0)) bgPullState = 1; else bgPullRetryMs = ms + 15000UL;
    } else if (bgPullState == 2 && bgDirty && !bgPushing && ms >= bgDirtyMs + 3000UL) bgCloudPush();
  }
  if (curScreen() == SCR_BANGKIT) {
    if (bgView < 2 && ms - bgTickMs >= 5000UL) { bgTickMs = ms; needRedraw = true; }
    if (bgGhState == 0 && bgLinked() >= 0 && wifiConnected && ntpSynced && bgPullState != 1 && (bgGhLast == 0 || ms - bgGhLast > BG_GH_REFRESH_MS)) bgGhStart();
  }
  if (ms - bgNudgeMs >= 60000UL) {                                // pengingat lembut jam 20:00: streak >= 2 yang belum dicentang hari ini
    bgNudgeMs = ms;
    uint32_t now = bgNow();
    if (now) {
      int64_t loc = (int64_t)now + GMT_OFFSET + DST_OFFSET;
      int32_t td = dcDayOf(loc); int hr = (int)((loc - (int64_t)td * 86400) / 3600);
      if (hr >= 20 && bgNudgeDay != td) {
        bgNudgeDay = td;
        bool risk = false;
        for (int i = 0; i < bgN; i++) if (!(bgH[i].flags & BG_F_GITHUB) && !bgHas(bgH[i], td) && bgStreak(bgH[i], td) >= 2) risk = true;
        if (risk) { diNotify('^', String(RPTR("Jangan putus streak-mu hari ini!")), T().accent, 4500, false, "", SCR_BANGKIT, true); notifAdd(SCR_BANGKIT, 1); }
      }
    }
  }
}

// ---------------------------------------------------------------------
// Aksi
// ---------------------------------------------------------------------
static void bgToggleToday(int i) {
  if (i < 0 || i >= bgN) return;
  int32_t td = bgToday();
  if (td < 0) { showToast(RPTR("Jam belum sinkron, sambungkan WiFi dulu")); return; }
  BgHabit& h = bgH[i];
  if (h.flags & BG_F_GITHUB) { showToast(RPTR("Otomatis dari GitHub")); return; }
  if (bgHas(h, td)) bgClear(h, td);
  else {
    int before = bgBadge(bgStreak(h, td));
    bgSet(h, td);
    int after = bgBadge(bgStreak(h, td));
    if (after > before) { char m[48]; snprintf(m, sizeof(m), "%s %d %s", RPTR("Lencana"), BG_BADGE_AT[after - 1], RPTR("hari!")); showToast(m); }
  }
  bgChanged();
  needRedraw = true;
}
static void bgAddHabit() {
  String nm = bgInput; nm.trim();
  if (nm.length() == 0) { showToast(RPTR("Beri nama kebiasaannya")); return; }
  if (bgN >= BG_MAX) { showToast(RPTR("Kebiasaan penuh")); return; }
  BgHabit& h = bgH[bgN];
  memset(&h, 0, sizeof(h));
  strlcpy(h.name, nm.c_str(), sizeof(h.name));
  bgCleanName(h.name);
  if (h.name[0] == 0) { showToast(RPTR("Beri nama kebiasaannya")); return; }
  if (bgNewLink && bgLinked() < 0) h.flags |= BG_F_GITHUB;
  bgN++;
  bgInput = ""; kbVisible = false; kbTarget = nullptr;
  bgChanged();
  bgView = 0; bgScroll = 0;
  if (bgH[bgN - 1].flags & BG_F_GITHUB) { bgGhLast = 0; }
  showToast(RPTR("Kebiasaan ditambahkan"));
}
static void bgDeleteHabit(int i) {
  if (i < 0 || i >= bgN) return;
  for (int k = i; k < bgN - 1; k++) bgH[k] = bgH[k + 1];
  bgN--;
  bgChanged();
  bgSel = -1; bgView = 0; bgDelArm = 0;
  showToast(RPTR("Dihapus"));
}
static void bgSaveUser() {
  String u = bgInput; u.trim();
  if (u.length() > 0 && !bgUserOk(u.c_str())) { showToast(RPTR("Nama pengguna GitHub tidak valid")); return; }
  strlcpy(bgUser, u.c_str(), sizeof(bgUser));
  kbVisible = false; kbTarget = nullptr;
  bgChanged();
  bgGhLast = 0; bgGhMsg[0] = 0;
  if (bgLinked() >= 0 && bgUser[0]) bgGhStart();
  showToast(RPTR("Tersimpan"));
}

// ---------------------------------------------------------------------
// Gambar
// ---------------------------------------------------------------------
static int bgListTop() { return 62; }
static int bgListBot() { return SCR_H - 20; }
static float bgMaxScroll(int listH) { float m = (float)(bgN * (BG_ROW_H + BG_ROW_GAP) - listH); return m > 0 ? m : 0; }

static void bgDrawBtn(LGFX_Sprite& s, int x, int w, const char* t, bool filled) {
  nyxAaRR(s, x, 29, w, 20, 10, filled ? T().accent : blend565(T().bg, T().text, 28));
  s.setTextColor(filled ? T().bg : T().text);
  s.setCursor(x + (w - (int)s.textWidth(t)) / 2, 35); s.print(t);
}
static int bgBtnW(LGFX_Sprite& s, const char* t) { return (int)s.textWidth(t) + 20; }

static void bgDrawHeader(LGFX_Sprite& s, const char* title, const char* b1, const char* b2) {
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  iosTitle(s, 10, 26, title);
  int w2 = bgBtnW(s, b2), x2 = SCR_W - 10 - w2;
  bgDrawBtn(s, x2, w2, b2, true);
  if (b1) { int w1 = bgBtnW(s, b1); bgDrawBtn(s, x2 - 6 - w1, w1, b1, false); }
}
static void bgCheck(LGFX_Sprite& s, int cx, int cy, bool on, bool dim) {
  uint16_t c = dim ? T().subtext : T().accent;
  if (on) {
    nyxAaCircle(s, cx, cy, 13, c);
    s.drawLine(cx - 6, cy, cx - 2, cy + 5, T().bg); s.drawLine(cx - 6, cy + 1, cx - 2, cy + 6, T().bg);
    s.drawLine(cx - 2, cy + 5, cx + 6, cy - 5, T().bg); s.drawLine(cx - 2, cy + 6, cx + 6, cy - 4, T().bg);
  } else nyxAaCircleRing(s, cx, cy, 13, c);
}

static void bgDrawList(LGFX_Sprite& s) {
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  int32_t td = bgToday();
  int top = bgListTop(), bot = bgListBot(), lh = bot - top;
  if (td < 0) {
    s.setTextColor(T().danger);
    const char* m = RPTR("Menunggu jam sinkron (WiFi)...");
    s.setCursor((SCR_W - (int)s.textWidth(m)) / 2, top + 2); s.print(m);
    top += 14; lh -= 14;
  }
  if (bgN == 0) {
    s.setTextColor(T().text);
    const char* a = RPTR("Belum ada kebiasaan");
    s.setCursor((SCR_W - (int)s.textWidth(a)) / 2, top + lh / 2 - 14); s.print(a);
    s.setTextColor(T().subtext);
    const char* b = RPTR("Mulai dari satu hal kecil setiap hari.");
    s.setCursor((SCR_W - (int)s.textWidth(b)) / 2, top + lh / 2); s.print(b);
    const char* c = RPTR("Ketuk + Habit untuk menambah.");
    s.setCursor((SCR_W - (int)s.textWidth(c)) / 2, top + lh / 2 + 14); s.print(c);
    return;
  }
  float mx = bgMaxScroll(lh); if (bgScroll > mx) bgScroll = mx; if (bgScroll < 0) bgScroll = 0;
  s.setClipRect(4, top, SCR_W - 8, lh);
  for (int i = 0; i < bgN; i++) {
    int y = top + i * (BG_ROW_H + BG_ROW_GAP) - (int)bgScroll;
    if (y + BG_ROW_H < top || y > top + lh) continue;
    const BgHabit& h = bgH[i];
    bool linked = (h.flags & BG_F_GITHUB) != 0;
    bool done = td >= 0 && bgHas(h, td);
    drawGlassPanel(s, 8, y, SCR_W - 16, BG_ROW_H, 12, T().surface, 190);
    bgCheck(s, 28, y + BG_ROW_H / 2, done, linked);
    int tx = 50;
    s.setTextColor(T().text); s.setCursor(tx, y + 10); s.print(h.name);
    char sub[64]; int st = td >= 0 ? bgStreak(h, td) : 0;
    snprintf(sub, sizeof(sub), "%s %d | %s %d%s", RPTR("Streak"), st, RPTR("terbaik"), bgBest(h), linked ? " | GitHub" : "");
    s.setTextColor(st > 0 ? T().accent : T().subtext); s.setCursor(tx, y + 28); s.print(sub);
    // 7 hari terakhir
    int dx = SCR_W - 16 - 7 * 9;
    for (int k = 0; k < 7; k++) {
      int32_t d = td - 6 + k; bool on = td >= 0 && bgHas(h, d);
      int cx = dx + k * 9 + 4, cy = y + 14;
      if (on) s.fillCircle(cx, cy, 3, T().accent); else s.drawCircle(cx, cy, 3, blend565(T().surface, T().subtext, 150));
    }
  }
  s.clearClipRect();
}

static void bgDrawDetail(LGFX_Sprite& s) {
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (bgSel < 0 || bgSel >= bgN) return;
  const BgHabit& h = bgH[bgSel];
  int32_t td = bgToday();
  int px = 8, py = 62, pw = SCR_W - 16, ph = backY() - 44 - py;
  drawGlassPanel(s, px, py, pw, ph, 14, T().surface, 190);
  int st = td >= 0 ? bgStreak(h, td) : 0, best = bgBest(h);
  s.setTextColor(T().text); s.setCursor(px + 12, py + 10); s.print(h.name);
  // streak besar
  char nb[12]; snprintf(nb, sizeof(nb), "%d", st);
  s.setTextSize(4); s.setTextColor(st > 0 ? T().accent : T().subtext);
  s.setCursor(px + 12, py + 26); s.print(nb);
  int nw = (int)s.textWidth(nb);
  s.setTextSize(1); s.setTextColor(T().subtext);
  s.setCursor(px + 12 + nw + 8, py + 36); s.print(RPTR("hari berturut-turut"));
  char l2[64]; snprintf(l2, sizeof(l2), "%s %d  |  %s %d/30", RPTR("Terbaik"), best, RPTR("30 hari"), td >= 0 ? bgCountRecent(h, td, 30) : 0);
  s.setCursor(px + 12 + nw + 8, py + 48); s.print(l2);
  // lencana
  int by = py + 66; int top = bgBadge(best >= st ? best : st);
  for (int i = 0; i < 7; i++) {
    int cx = px + 22 + i * ((pw - 44) / 6), on = (i < top);
    if (on) nyxAaCircle(s, cx, by + 8, 8, T().accent); else nyxAaCircleRing(s, cx, by + 8, 8, blend565(T().surface, T().subtext, 150));
    char b[6]; snprintf(b, sizeof(b), "%d", BG_BADGE_AT[i]);
    s.setTextColor(on ? T().bg : T().subtext);
    s.setCursor(cx - (int)s.textWidth(b) / 2, by + 5); s.print(b);
  }
  int nx = bgNextBadgeAt(st);
  if (nx > 0) { char nbb[64]; snprintf(nbb, sizeof(nbb), "%s %d %s", RPTR("Lencana berikutnya:"), nx - st, RPTR("hari lagi")); s.setTextColor(T().subtext); s.setCursor(px + 12, by + 22); s.print(nbb); }
  // kalender 12 minggu (kolom = minggu, baris = Min..Sab)
  int gy = by + 38, availH = (py + ph) - gy - 6, gap = 2;
  int cell = availH / 7 - gap; if (cell > 14) cell = 14; if (cell < 5) cell = 5;
  int gw = 12 * (cell + gap);
  int gx = px + (pw - gw) / 2;
  if (td >= 0) {
    int wd = dcWeekday(td);                                       // 0 = Minggu
    int32_t weekStart = td - wd;                                  // hari Minggu minggu ini
    for (int w = 0; w < 12; w++) for (int r = 0; r < 7; r++) {
      int32_t d = weekStart - (11 - w) * 7 + r;
      if (d > td) continue;
      bool on = bgHas(h, d);
      int cx = gx + w * (cell + gap), cy = gy + r * (cell + gap);
      nyxAaRR(s, cx, cy, cell, cell, 3, on ? T().accent : blend565(T().surface, T().subtext, 70));
      if (d == td) nyxAaRRRing(s, cx - 1, cy - 1, cell + 2, cell + 2, 4, T().text);
    }
  }
  // tombol
  int bty = backY() - 36, bh = 28, hw = (pw - 6) / 2;
  bool linked = (h.flags & BG_F_GITHUB) != 0, done = td >= 0 && bgHas(h, td);
  nyxAaRR(s, px, bty, hw, bh, 14, linked ? blend565(T().bg, T().text, 28) : (done ? blend565(T().bg, T().accent, 90) : T().accent));
  const char* tl = linked ? RPTR("Otomatis (GitHub)") : (done ? RPTR("Batalkan centang") : RPTR("Centang hari ini"));
  s.setTextColor(linked ? T().subtext : (done ? T().accent : T().bg));
  s.setCursor(px + (hw - (int)s.textWidth(tl)) / 2, bty + 10); s.print(tl);
  bool armed = bgDelArm && millis() - bgDelArm < 3000UL;
  nyxAaRR(s, px + hw + 6, bty, hw, bh, 14, armed ? T().danger : blend565(T().bg, T().danger, 60));
  const char* dl = armed ? RPTR("Yakin? Ketuk lagi") : RPTR("Hapus");
  s.setTextColor(armed ? (uint16_t)0xFFFF : T().danger);
  s.setCursor(px + hw + 6 + (hw - (int)s.textWidth(dl)) / 2, bty + 10); s.print(dl);
}

static int bgChipW() { return (SCR_W - 16 - 12) / 3; }
static void bgDrawField(LGFX_Sprite& s, int y, int h, const char* hint) {
  drawGlassPanel(s, 8, y, SCR_W - 16, h, 12, T().surface, 190);
  s.setTextColor(T().text); s.setCursor(16, y + (h - 8) / 2);
  if (bgInput.length() == 0 && !kbVisible) { s.setTextColor(T().subtext); s.print(hint); }
  else s.print((bgInput + "|").c_str());
}
static void bgDrawAdd(LGFX_Sprite& s) {
  bgDrawHeader(s, RPTR("Kebiasaan baru"), nullptr, RPTR("Batal"));
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  bgDrawField(s, 62, 34, RPTR("Nama kebiasaan..."));
  if (kbVisible) { drawKb(s); return; }
  int cw = bgChipW(), top = 106;
  for (int i = 0; i < 6; i++) {
    int cx = 8 + (i % 3) * (cw + 6), cy = top + (i / 3) * 26;
    nyxAaRR(s, cx, cy, cw, 22, 11, blend565(T().bg, T().text, 28));
    const char* nm = bgPresetName(i);
    s.setTextColor(T().text); s.setCursor(cx + (cw - (int)s.textWidth(nm)) / 2, cy + 7); s.print(nm);
  }
  int ty = top + 60;
  bool canLink = bgLinked() < 0;
  if (canLink) {
    nyxAaRR(s, 8, ty, SCR_W - 16, 26, 13, blend565(T().bg, T().text, 20));
    bgCheck(s, 26, ty + 13, bgNewLink, false);
    s.setTextColor(T().text); s.setCursor(46, ty + 9); s.print(RPTR("Centang otomatis dari GitHub"));
  }
  int by = backY() - 36;
  nyxAaRR(s, 8, by, SCR_W - 16, 30, 15, T().accent);
  const char* sl = RPTR("Simpan");
  s.setTextColor(T().bg); s.setCursor((SCR_W - (int)s.textWidth(sl)) / 2, by + 11); s.print(sl);
}
static void bgDrawGh(LGFX_Sprite& s) {
  bgDrawHeader(s, "GitHub", nullptr, RPTR("Daftar"));
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  s.setTextColor(T().subtext); s.setCursor(12, 64); s.print(RPTR("Nama pengguna GitHub"));
  bgDrawField(s, 76, 34, "nama-pengguna");
  if (kbVisible) { drawKb(s); return; }
  int y = 120;
  s.setTextColor(T().subtext);
  const char* n1 = RPTR("Kebiasaan yang ditautkan terisi otomatis dari");
  const char* n2 = RPTR("push ke repo publik (90 hari terakhir).");
  s.setCursor(12, y); s.print(n1); s.setCursor(12, y + 12); s.print(n2);
  s.setTextColor(bgGhState == 1 ? T().accent : T().text);
  s.setCursor(12, y + 32); s.print(bgGhMsg[0] ? bgGhMsg : (bgUser[0] ? bgUser : RPTR("Belum ada nama pengguna")));
  int by = backY() - 36;
  nyxAaRR(s, 8, by, SCR_W - 16, 30, 15, T().accent);
  const char* sl = RPTR("Simpan & sinkron");
  s.setTextColor(T().bg); s.setCursor((SCR_W - (int)s.textWidth(sl)) / 2, by + 11); s.print(sl);
}
static void bgDrawFooter(LGFX_Sprite& s) {
  if (!bgStatus[0]) return;
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  s.setTextColor(T().subtext);
  s.setCursor((SCR_W - (int)s.textWidth(bgStatus)) / 2, SCR_H - 12); s.print(bgStatus);
}

// ---------------------------------------------------------------------
// Antarmuka app (dipanggil dari tabel apps[])
// ---------------------------------------------------------------------
void bgEnter() {
  if (!bgLoaded) { bgLoadLocal(); bgLoaded = true; }
  bgView = 0; bgSel = -1; bgScroll = 0; bgDrag = false; bgDelArm = 0;
  kbVisible = false; kbTarget = nullptr;
  bgGhLast = 0;                                                    // segarkan GitHub begitu app dibuka
  needRedraw = true;
}
void bgExit() { bgDrag = false; kbVisible = false; kbTarget = nullptr; }

void drawBg(LGFX_Sprite& s) {
  if (wallpaperReady) wallpaperImg.pushSprite(&s, 0, 0); else iosBackdrop(s);
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  if (bgView == 2) bgDrawAdd(s);
  else if (bgView == 3) bgDrawGh(s);
  else if (bgView == 1) { bgDrawHeader(s, RPTR("Hari Bangkit"), nullptr, RPTR("Daftar")); bgDrawDetail(s); }
  else { bgDrawHeader(s, RPTR("Hari Bangkit"), "GitHub", RPTR("+ Habit")); bgDrawList(s); bgDrawFooter(s); }
  if (!((bgView == 2 || bgView == 3) && kbVisible)) drawBack(s);
  drawToast(s);
}

void bgTouch(int x, int y, bool held, bool isNew) {
  if ((bgView == 2 || bgView == 3) && kbVisible) {
    if (!isNew) return;
    if (y < kbY() - 2) { kbVisible = false; kbTarget = nullptr; }
    else { kbTouch(x, y); { unsigned lim = (bgView == 2) ? BG_NAME : BG_USER; if (bgInput.length() > lim) bgInput.remove(lim); } }
    needRedraw = true;
    return;
  }
  if (bgView == 0 && !isNew) {
    if (held && bgDrag) { bgScroll += (float)(bgLastY - y); bgLastY = y; needRedraw = true; }
    return;
  }
  if (!isNew) return;
  bgDrag = false;
  if (isBack(x, y)) { navBack(); return; }

  if (y >= 22 && y < 56) {                                         // tombol header (lebar = 6 px/huruf + 20, sama dgn saat digambar)
    vibTap();
    const char* b2 = (bgView == 0) ? RPTR("+ Habit") : (bgView == 2 ? RPTR("Batal") : RPTR("Daftar"));
    int w2 = (int)strlen(b2) * 6 + 20, x2 = SCR_W - 10 - w2;
    if (bgView == 0) {
      if (x >= x2) { bgInput = ""; bgNewLink = false; bgView = 2; }
      else if (x >= x2 - 6 - ((int)strlen("GitHub") * 6 + 20)) { bgInput = String(bgUser); bgView = 3; }
    } else { bgView = 0; bgSel = -1; bgDelArm = 0; kbVisible = false; kbTarget = nullptr; }
    needRedraw = true;
    return;
  }

  if (bgView == 0) {
    if (y >= SCR_H - 22) {                                         // ketuk baris status = sinkron ulang
      if (wifiConnected) { bgPullState = 0; bgPullRetryMs = 0; bgSetStatus(RPTR("Menyinkronkan...")); }
      return;
    }
    int top = bgListTop() + (bgToday() >= 0 ? 0 : 14);
    if (y >= top && y < bgListBot()) {
      int rel = y - top + (int)bgScroll;
      int i = rel / (BG_ROW_H + BG_ROW_GAP);
      if (i >= 0 && i < bgN && (rel % (BG_ROW_H + BG_ROW_GAP)) < BG_ROW_H) {
        vibTap();
        if (x < 46) bgToggleToday(i);
        else { bgSel = i; bgView = 1; bgDelArm = 0; }
        needRedraw = true;
        return;
      }
      bgDrag = true; bgLastY = y;
    }
    return;
  }

  if (bgView == 1) {
    int pw = SCR_W - 16, bty = backY() - 36, hw = (pw - 6) / 2;
    if (y >= bty && y < bty + 28) {
      vibTap();
      if (x < 8 + hw) bgToggleToday(bgSel);
      else if (bgDelArm && millis() - bgDelArm < 3000UL) bgDeleteHabit(bgSel);
      else bgDelArm = millis();
      needRedraw = true;
    }
    return;
  }

  if (bgView == 2) {
    int by = backY() - 36;
    if (y >= by && y < by + 30) { vibTap(); bgAddHabit(); needRedraw = true; return; }
    if (y >= 62 && y < 96) { kbTarget = &bgInput; kbVisible = true; kbMode = KB_LOWER; needRedraw = true; return; }
    int cw = bgChipW(), top = 106;
    if (y >= top && y < top + 52) {
      for (int i = 0; i < 6; i++) {
        int cx = 8 + (i % 3) * (cw + 6), cy = top + (i / 3) * 26;
        if (x >= cx && x < cx + cw && y >= cy && y < cy + 22) { vibTap(); bgInput = String(bgPresetName(i)); needRedraw = true; return; }
      }
    }
    if (bgLinked() < 0 && y >= top + 60 && y < top + 86) { vibTap(); bgNewLink = !bgNewLink; needRedraw = true; }
    return;
  }

  // bgView == 3 (GitHub)
  int by = backY() - 36;
  if (y >= by && y < by + 30) { vibTap(); bgSaveUser(); needRedraw = true; return; }
  if (y >= 76 && y < 110) { kbTarget = &bgInput; kbVisible = true; kbMode = KB_LOWER; needRedraw = true; }
}
