// =====================================================================
// wificsi_renphone.ino -- app WiFi CSI (SCR_WCSI)   // WCSI_V1
// =====================================================================
// Membaca Channel State Information (CSI) dari paket yang dikirim router ke ESP32-S3 dan menampilkannya:
//   Amp    amplitudo 52 subcarrier (garis + envelope min/maks ~3 s)
//   Heat   waterfall subcarrier x waktu (mode Delta = selisih dari rata-rata, atau Abs)
//   Fase   fase subcarrier yang sudah disanitasi (unwrap + buang kemiringan linier)
//   Orang  deteksi gerak / kehadiran / napas: kalibrasi 15 s, sensitivitas 1-5, ambang adaptif, grafik 30 s, spektrum napas
//   Info   SSID, BSSID, kanal, lebar kanal, kelas PHY, RSSI, noise, paket/detik, penghitung, pengaturan
// Tambahan: rekam I/Q mentah ke SD (/csi/csi_*.csv), jeda (ketuk grafik), ping gateway agar paket mengalir stabil.
//
// Arsitektur: callback WiFi hanya menyalin buffer ke antrean 64 slot (PSRAM); semua perhitungan di loop utama
// (wcsiPoll). Pemrosesan sinyal ada di wificsi_core.h (teruji di PC: tests/wificsi/run.sh).
// Butuh CONFIG_ESP_WIFI_CSI_ENABLED di core library (input wifi_csi pada Build Arduino Libs). Build firmware
// sudah melewatkan -DWSENSE_FORCE=1, jadi kode selalu ikut dikompilasi; tanpa CSI app menampilkan pesan.
// ATURAN PROYEK: fungsi publik hanya bertipe primitif / LGFX_Sprite& (bug prototype arduino-cli).
// =====================================================================
#include <time.h>
#include <esp_wifi.h>
#include <lwip/sockets.h>
#include "wificsi_core.h"

#if defined(CONFIG_ESP_WIFI_CSI_ENABLED) || defined(WSENSE_FORCE)
#define WCSI_HAVE 1
#else
#define WCSI_HAVE 0
#endif

#define WC_QN        64                     // antrean paket (harus pangkat 2)
#define WC_REC_BUF   8192
#define WC_ORANGE    0xFD20
#define WC_YELLOW    0xFFE0

static WcsiEngine wcE EXT_RAM_BSS_ATTR;   // PSRAM_MOVE_V1
static float   wcRing[WCSI_BINS * WCSI_NSC] EXT_RAM_BSS_ATTR;
static WcsiRaw wcQ[WC_QN]                  EXT_RAM_BSS_ATTR;
static char    wcRecBuf[WC_REC_BUF]        EXT_RAM_BSS_ATTR;
static volatile uint8_t  wcQh = 0, wcQt = 0;
static volatile uint32_t wcQDrop = 0, wcCbCount = 0;
static volatile bool     wcOnlyRouter = true;

static bool    wcRun = false, wcPaused = false;
static uint8_t wcErr = 0;                   // 0 ok, 1 WiFi belum terhubung, 2 CSI tidak didukung, 3 ping gagal, 4 WiFi putus, 5 SD gagal
static uint8_t wcTab = 3;                   // 0 Amp, 1 Heat, 2 Fase, 3 Orang, 4 Info
static bool    wcChanFilter = false, wcHeatDelta = true;
static uint8_t wcPingIdx = 2;               // indeks ke WC_PING_MS
static const uint16_t WC_PING_MS[5] = { 0, 10, 25, 50, 100 };
static uint8_t wcBssid[6] = {0, 0, 0, 0, 0, 0};
static char    wcSsid[33] EXT_RAM_BSS_ATTR = "";
static uint8_t wcCh = 0, wcCwb = 0, wcSig = 0;
static uint16_t wcLen = 0;
static unsigned long wcRedrawMs = 0;
static bool    wcWasCal = false;

static volatile bool     wcPingRun = false;
static volatile uint16_t wcPingMsRun = 25;
static TaskHandle_t      wcPingTask = NULL;

static bool     wcRec = false;
static File     wcRecFile;
static char     wcRecName[40] EXT_RAM_BSS_ATTR = "";
static int      wcRecLen = 0;
static uint32_t wcRecRows = 0, wcRecBytes = 0;
static unsigned long wcRecSyncMs = 0;

static bool  wcDown = false, wcMoved = false;
static int   wcPx = 0, wcPy = 0;

// ---------------------------------------------------------------------
// Penyimpanan WCSI_FFAT_V1: semua pengaturan + kalibrasi/sensitivitas per router (BSSID) di FFat (/wcsi.cfg,
// teks "kunci=nilai"). Isi dijaga di RAM; mengetuk tab/tombol HANYA mengubah RAM. Berkas ditulis ke flash
// sekali, ~1,5 dtk setelah perubahan terakhir (wcsiPoll, loop utama) atau saat keluar app -> tab tidak tersendat.
// NVS "wcsi" lama dibaca sekali untuk migrasi bila berkas belum ada.
// ---------------------------------------------------------------------
#define WC_CFG_FILE "/wcsi.cfg"
#define WC_CFG_TMP  "/wcsi.tmp"
#define WC_CFG_CAP  2048
extern bool ffatReady;
static String        wcCfg;
static bool          wcCfgLoaded = false, wcCfgDirty = false;
static unsigned long wcCfgDirtyMs = 0;

static void wcCfgLoad() {
  if (wcCfgLoaded) return;
  wcCfgLoaded = true;
  if (!ffatReady || !FFat.exists(WC_CFG_FILE)) return;
  File f = FFat.open(WC_CFG_FILE, FILE_READ);
  if (!f) return;
  if (f.size() > 0 && f.size() <= WC_CFG_CAP * 2) wcCfg = f.readString();
  f.close();
}

static int wcCfgFind(const char* k, int* vs, int* ve) {      // posisi baris "k=..."; -1 bila tidak ada
  String key = String(k) + "=";
  int p = 0, L = (int)wcCfg.length();
  while (p < L) {
    int e = wcCfg.indexOf('\n', p); if (e < 0) e = L;
    if (wcCfg.startsWith(key, p)) { *vs = p + (int)key.length(); *ve = e; return p; }
    p = e + 1;
  }
  return -1;
}

static bool wcCfgHas(const char* k) { int a, b; return wcCfgFind(k, &a, &b) >= 0; }

static float wcCfgGetF(const char* k, float def) {
  int a, b; if (wcCfgFind(k, &a, &b) < 0) return def;
  return (float)atof(wcCfg.substring(a, b).c_str());
}

static void wcCfgSet(const char* k, const char* v) {
  int a, b;
  if (wcCfgFind(k, &a, &b) >= 0) {
    if (wcCfg.substring(a, b) == v) return;                  // tidak berubah: tidak perlu menulis
    wcCfg = wcCfg.substring(0, a) + v + wcCfg.substring(b);
  } else wcCfg += String(k) + "=" + v + "\n";
  while ((int)wcCfg.length() > WC_CFG_CAP) { int e = wcCfg.indexOf('\n'); if (e < 0) { wcCfg = ""; break; } wcCfg.remove(0, e + 1); }   // buang entri router tertua
  wcCfgDirty = true; wcCfgDirtyMs = millis();
}
static void wcCfgSetI(const char* k, int v) { char b[16]; snprintf(b, sizeof(b), "%d", v); wcCfgSet(k, b); }
static void wcCfgSetFl(const char* k, float v) { char b[24]; snprintf(b, sizeof(b), "%.6g", (double)v); wcCfgSet(k, b); }

static void wcCfgFlush() {                                   // loop utama saja
  if (!wcCfgDirty) return;
  wcCfgDirty = false;
  if (!ffatReady) return;
  File f = FFat.open(WC_CFG_TMP, FILE_WRITE);
  if (!f) return;
  size_t n = wcCfg.length(), w = f.write((const uint8_t*)wcCfg.c_str(), n);
  f.close();
  if (w != n) { FFat.remove(WC_CFG_TMP); return; }
  FFat.remove(WC_CFG_FILE);
  FFat.rename(WC_CFG_TMP, WC_CFG_FILE);
}

static void wcKey(char* o, char pfx) { snprintf(o, 12, "%c%02x%02x%02x%02x", pfx, wcBssid[2], wcBssid[3], wcBssid[4], wcBssid[5]); }

static void wcLoadPrefs() {
  wcCfgLoad();
  if (wcCfg.length() == 0) {                                 // migrasi sekali dari NVS lama
    Preferences p;
    if (p.begin("wcsi", true)) {
      wcCfgSetI("pi", p.getUChar("pi", 2)); wcCfgSetI("or", p.getBool("or", true) ? 1 : 0);
      wcCfgSetI("cf", p.getBool("cf", false) ? 1 : 0); wcCfgSetI("hd", p.getBool("hd", true) ? 1 : 0);
      wcCfgSetI("tb", p.getUChar("tb", 3));
      p.end();
    }
  }
  wcPingIdx = (uint8_t)wcCfgGetF("pi", 2); if (wcPingIdx > 4) wcPingIdx = 2;
  wcOnlyRouter = wcCfgGetF("or", 1) != 0;
  wcChanFilter = wcCfgGetF("cf", 0) != 0;
  wcHeatDelta = wcCfgGetF("hd", 1) != 0;
  wcTab = (uint8_t)wcCfgGetF("tb", 3); if (wcTab > 4) wcTab = 3;
}

static void wcSavePrefs() {                                  // hanya RAM; flash ditulis tertunda di wcsiPoll
  wcCfgLoad();
  wcCfgSetI("pi", wcPingIdx); wcCfgSetI("or", wcOnlyRouter ? 1 : 0); wcCfgSetI("cf", wcChanFilter ? 1 : 0);
  wcCfgSetI("hd", wcHeatDelta ? 1 : 0); wcCfgSetI("tb", wcTab);
}

static void wcLoadRouter() {                // sensitivitas + kalibrasi router yang sedang terhubung
  wcCfgLoad();
  char kc[12], ks[12];
  wcKey(kc, 'c'); wcKey(ks, 's');
  if (!wcCfgHas(kc) && !wcCfgHas(ks)) {                      // migrasi dari NVS lama
    Preferences p;
    if (p.begin("wcsi", true)) {
      float c0 = p.getFloat(kc, 0); int s0 = p.getUChar(ks, 3);
      p.end();
      if (c0 > 0) wcCfgSetFl(kc, c0);
      if (s0 >= 1 && s0 <= 5 && c0 > 0) wcCfgSetI(ks, s0);
    }
  }
  float cal = wcCfgGetF(kc, 0); int sens = (int)wcCfgGetF(ks, 3);
  wcE.sens = sens < 1 || sens > 5 ? 3 : sens;
  wcE.setCalBase(cal > 0 ? cal : 0);
}

static void wcSaveRouter() {
  wcCfgLoad();
  char k[12];
  wcKey(k, 'c'); wcCfgSetFl(k, wcE.calBase);
  wcKey(k, 's'); wcCfgSetI(k, wcE.sens);
}

// ---------------------------------------------------------------------
// Callback CSI (konteks task WiFi): salin ke antrean, jangan menghitung apa pun di sini
// ---------------------------------------------------------------------
static void wcsiCb(void* ctx, void* infoV) {
#if WCSI_HAVE
  (void)ctx;
  wifi_csi_info_t* info = (wifi_csi_info_t*)infoV;
  if (!info || !info->buf || info->len < WCSI_RAW_LEN) return;
  wcCbCount++;
  if (wcOnlyRouter && memcmp(info->mac, wcBssid, 6) != 0) return;     // hanya paket dari router (MAC sumber = BSSID)
  uint8_t h = wcQh, nx = (uint8_t)((h + 1) & (WC_QN - 1));
  if (nx == wcQt) { wcQDrop++; return; }
  WcsiRaw& r = wcQ[h];
  r.ms = millis();
  r.rssi = (int8_t)info->rx_ctrl.rssi; r.noise = (int8_t)info->rx_ctrl.noise_floor;
  r.sig = (uint8_t)info->rx_ctrl.sig_mode; r.cwb = (uint8_t)info->rx_ctrl.cwb; r.ch = (uint8_t)info->rx_ctrl.channel;
  r.firstInv = info->first_word_invalid ? 1 : 0;
  r.len = (uint16_t)info->len;
  memcpy(r.buf, info->buf, WCSI_RAW_LEN);
  __sync_synchronize();
  wcQh = nx;
#else
  (void)ctx; (void)infoV;
#endif
}

// ---------------------------------------------------------------------
// Ping gateway (ICMP echo lewat socket raw lwIP): memaksa router membalas supaya ada paket CSI stabil
// ---------------------------------------------------------------------
static uint16_t wcCksum(const uint8_t* d, int n) {
  uint32_t s = 0;
  for (int i = 0; i + 1 < n; i += 2) s += ((uint32_t)d[i] << 8) | d[i + 1];
  if (n & 1) s += (uint32_t)d[n - 1] << 8;
  while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
  return (uint16_t)~s;
}

static void wcPingFunc(void* parameter) {
  (void)parameter;
  int sock = lwip_socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
  if (sock < 0) { wcErr = 3; wcPingTask = NULL; vTaskDelete(NULL); return; }
  struct sockaddr_in to; memset(&to, 0, sizeof(to));
  to.sin_family = AF_INET; to.sin_addr.s_addr = (uint32_t)WiFi.gatewayIP();
  uint8_t pkt[16], rx[64]; uint16_t seq = 0;
  while (wcPingRun) {
    if (WiFi.status() == WL_CONNECTED) {
      memset(pkt, 0, sizeof(pkt));
      pkt[0] = 8; pkt[1] = 0; pkt[4] = 0x57; pkt[5] = 0x43; pkt[6] = (uint8_t)(seq >> 8); pkt[7] = (uint8_t)seq; seq++;
      for (int i = 8; i < 16; i++) pkt[i] = (uint8_t)(0x30 + i);
      uint16_t c = wcCksum(pkt, 16); pkt[2] = (uint8_t)(c >> 8); pkt[3] = (uint8_t)c;
      lwip_sendto(sock, pkt, sizeof(pkt), 0, (struct sockaddr*)&to, sizeof(to));
      for (int i = 0; i < 3; i++) { if (lwip_recvfrom(sock, rx, sizeof(rx), MSG_DONTWAIT, NULL, NULL) <= 0) break; }   // kuras balasan
    }
    uint32_t t = pdMS_TO_TICKS(wcPingMsRun); if (t < 1) t = 1;
    vTaskDelay(t);
  }
  lwip_close(sock);
  wcPingTask = NULL;
  vTaskDelete(NULL);
}

static void wcPingStart() {
  if (WC_PING_MS[wcPingIdx] == 0 || wcPingTask != NULL) return;
  wcPingMsRun = WC_PING_MS[wcPingIdx]; wcPingRun = true;
  if (xTaskCreate(wcPingFunc, "wcPing", 3072, NULL, 1, &wcPingTask) != pdPASS) { wcPingRun = false; wcPingTask = NULL; wcErr = 3; }
}

static void wcPingStop() {
  wcPingRun = false;
  for (int i = 0; i < 40 && wcPingTask != NULL; i++) delay(5);          // tunggu task keluar sendiri (maks 200 ms)
}

// ---------------------------------------------------------------------
// Rekam ke SD: I/Q mentah 52 subcarrier per paket (urutan -26..-1, +1..+26)
// ---------------------------------------------------------------------
static void wcRecFlush(bool sync) {
  if (!wcRecFile) { wcRecLen = 0; return; }
  if (wcRecLen > 0) {
    size_t w = wcRecFile.write((const uint8_t*)wcRecBuf, (size_t)wcRecLen);
    if (w != (size_t)wcRecLen) { wcErr = 5; wcRec = false; wcRecFile.close(); wcRecLen = 0; showToast(RPTR("SD gagal menulis")); return; }
    wcRecBytes += (uint32_t)wcRecLen; wcRecLen = 0;
  }
  if (sync) wcRecFile.flush();
}

static bool wcRecStart() {
  if (!sdReady) { showToast(RPTR("SD tidak ada")); vibWarn(); return false; }
  if (!SD_MMC.exists("/csi")) SD_MMC.mkdir("/csi");
  if (ntpSynced && time(nullptr) > 1700000000) {
    time_t tt = time(nullptr); struct tm tm; localtime_r(&tt, &tm);
    snprintf(wcRecName, sizeof(wcRecName), "/csi/csi_%04d%02d%02d_%02d%02d%02d.csv", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
  } else snprintf(wcRecName, sizeof(wcRecName), "/csi/csi_%lu.csv", (unsigned long)(millis() / 1000));
  wcRecFile = SD_MMC.open(wcRecName, FILE_WRITE);
  if (!wcRecFile) { showToast(RPTR("SD gagal menulis")); vibWarn(); return false; }
  int n = snprintf(wcRecBuf, WC_REC_BUF, "ms,rssi,noise,sig,cwb,ch,len");
  for (int k = 0; k < WCSI_NSC; k++) n += snprintf(wcRecBuf + n, WC_REC_BUF - n, ",re%d,im%d", k < 26 ? k - 26 : k - 25, k < 26 ? k - 26 : k - 25);
  wcRecBuf[n++] = '\n'; wcRecLen = n;
  wcRecRows = 0; wcRecBytes = 0; wcRecSyncMs = millis();
  wcRec = true;
  return true;
}

static void wcRecStop() {
  if (!wcRec && !wcRecFile) return;
  wcRecFlush(true);
  if (wcRecFile) wcRecFile.close();
  wcRec = false;
}

static void wcRecAppend(const int8_t* b, uint32_t ms, int rssi, int noise, int sig, int cwb, int ch, int len) {
  if (wcRecLen > WC_REC_BUF - 900) wcRecFlush(false);
  if (!wcRec) return;
  char* p = wcRecBuf + wcRecLen; int cap = WC_REC_BUF - wcRecLen;
  int n = snprintf(p, cap, "%lu,%d,%d,%d,%d,%d,%d", (unsigned long)ms, rssi, noise, sig, cwb, ch, len);
  for (int k = 0; k < WCSI_NSC; k++) { int i = wcsiIdx(k); n += snprintf(p + n, cap - n, ",%d,%d", (int)b[2 * i + 1], (int)b[2 * i]); }
  p[n++] = '\n'; wcRecLen += n; wcRecRows++;
}

// ---------------------------------------------------------------------
// Mulai / henti
// ---------------------------------------------------------------------
static void wcsiStop() {
#if WCSI_HAVE
  if (wcRun) { esp_wifi_set_csi(false); esp_wifi_set_csi_rx_cb(NULL, NULL); }
#endif
  wcRun = false;
  wcPingStop();
  wcRecStop();
}

static bool wcsiStart() {
  wcErr = 0;
  if (WiFi.status() != WL_CONNECTED) { wcErr = 1; return false; }
#if WCSI_HAVE
  WiFi.BSSID(wcBssid);
  strlcpy(wcSsid, WiFi.SSID().c_str(), sizeof(wcSsid));
  wcCh = (uint8_t)WiFi.channel();
  wcLoadRouter();
  wcE.reset();
  wcQh = 0; wcQt = 0; wcQDrop = 0; wcCbCount = 0; wcPaused = false; wcWasCal = false;
  wifi_csi_config_t cfg; memset(&cfg, 0, sizeof(cfg));
  cfg.lltf_en = true; cfg.htltf_en = false; cfg.stbc_htltf2_en = false; cfg.ltf_merge_en = true;
  cfg.channel_filter_en = wcChanFilter; cfg.manu_scale = false; cfg.shift = 0; cfg.dump_ack_en = false;
  if (esp_wifi_set_csi_config(&cfg) != ESP_OK) { wcErr = 2; return false; }
  if (esp_wifi_set_csi_rx_cb(reinterpret_cast<wifi_csi_cb_t>(wcsiCb), NULL) != ESP_OK) { wcErr = 2; return false; }
  if (esp_wifi_set_csi(true) != ESP_OK) { wcErr = 2; return false; }
  wcRun = true;
  wcPingStart();
  return true;
#else
  wcErr = 2;
  return false;
#endif
}

static void wcErrText(char* o, size_t cap) {
  switch (wcErr) {
    case 1: snprintf(o, cap, "%s", RPTR("WiFi belum terhubung")); break;
    case 2: snprintf(o, cap, "%s", RPTR("CSI belum aktif di build ini")); break;
    case 3: snprintf(o, cap, "%s", RPTR("Ping gateway gagal")); break;
    case 4: snprintf(o, cap, "%s", RPTR("WiFi terputus")); break;
    case 5: snprintf(o, cap, "%s", RPTR("SD gagal menulis")); break;
    default: o[0] = 0; break;
  }
}

// ---------------------------------------------------------------------
// Poll (dipanggil tiap putaran loop dari featuresLoopPoll)
// ---------------------------------------------------------------------
void wcsiPoll() {
  if (wcCfgDirty && !wcDown && millis() - wcCfgDirtyMs >= 1500) wcCfgFlush();   // WCSI_FFAT_V1: tulis tertunda, jari tidak sedang menyentuh
  if (!wcRun) return;
  if (WiFi.status() != WL_CONNECTED) { wcsiStop(); wcErr = 4; needRedraw = true; return; }
  unsigned long now = millis();
  int n = 0;
  while (wcQt != wcQh && n < 40) {                                   // batasi kerja per putaran supaya UI tetap lancar
    WcsiRaw& r = wcQ[wcQt];
    if (!wcPaused) {
      float amp[WCSI_NSC], ph[WCSI_NSC];
      if (wcsiParse(r.buf, r.len, r.firstInv != 0, amp, ph) > 0) {
        if (wcE.pushPacket(amp, ph, r.sig, r.rssi, r.noise, r.ms)) {
          wcCh = r.ch; wcCwb = r.cwb; wcSig = r.sig; wcLen = r.len;
          if (wcRec) wcRecAppend(r.buf, r.ms, r.rssi, r.noise, r.sig, r.cwb, r.ch, r.len);
        }
      }
    }
    __sync_synchronize();
    wcQt = (uint8_t)((wcQt + 1) & (WC_QN - 1));
    n++;
  }
  if (!wcPaused) wcE.tick((uint32_t)now);
  if (wcRec && now - wcRecSyncMs >= 2000) { wcRecSyncMs = now; wcRecFlush(true); }
  if (wcWasCal && !wcE.calibrating) {                                // kalibrasi baru selesai -> simpan per router
    wcWasCal = false;
    if (wcE.calibrated) { wcSaveRouter(); showToast(RPTR("Kalibrasi tersimpan")); }
  }
  wcWasCal = wcE.calibrating;
  if (curScreen() == SCR_WCSI && !locked && !gameModeActive) {
    unsigned long iv = wcTab == 1 ? 200UL : 100UL;
    if (now - wcRedrawMs >= iv) { wcRedrawMs = now; needRedraw = true; }
  }
}

// ---------------------------------------------------------------------
// Tampilan: bagian umum
// ---------------------------------------------------------------------
// WCSI_FLAT_V1: panel datar polos (satu warna tema + garis tepi), tanpa sampling wallpaper / gradasi / bayangan -> paling ringan.
// Wallpaper di latar layar tetap digambar penuh oleh drawWcsi().
static void wcPanel(LGFX_Sprite& s, int x, int y, int w, int h, int r, uint16_t tint, uint8_t a) {
  if (w <= 2 || h <= 2) return;
  nyxAaRR(s, x, y, w, h, r, T().divider);
  nyxAaRR(s, x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : r, blend565(T().bg, tint, a));
}
static int wcPillX2() { return SCR_W - 10 - 38; }                    // Rek
static int wcPillX1() { return wcPillX2() - 6 - 52; }                // Mulai / Henti
static int wcTabY()   { return 60; }
static int wcBodyTop() { return 82; }
static int wcBodyBot() { return SCR_H - 18; }

static void wcPill(LGFX_Sprite& s, int x, int w, const char* t, uint16_t bg, uint16_t fg) {
  nyxAaRR(s, x, 29, w, 20, 10, bg);
  s.setTextColor(fg);
  s.setCursor(x + (w - (int)s.textWidth(t)) / 2, 35); s.print(t);
}

static void wcText(LGFX_Sprite& s, int x, int y, const char* t, uint16_t col) { s.setTextColor(col); s.setCursor(x, y); s.print(t); }
static void wcTextC(LGFX_Sprite& s, int cx, int y, const char* t, uint16_t col) { s.setTextColor(col); s.setCursor(cx - (int)s.textWidth(t) / 2, y); s.print(t); }
static void wcTextR(LGFX_Sprite& s, int rx, int y, const char* t, uint16_t col) { s.setTextColor(col); s.setCursor(rx - (int)s.textWidth(t), y); s.print(t); }

static void wcDrawHeader(LGFX_Sprite& s) {
  wcPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  char tb[24]; strlcpy(tb, "WiFi CSI", sizeof(tb));
  ccFitLabel(s, tb, sizeof(tb), wcPillX1() - 14 - 10);
  iosTitle(s, 10, 26, tb);
  wcPill(s, wcPillX1(), 52, wcRun ? RPTR("Henti") : RPTR("Mulai"), wcRun ? T().danger : T().accent, T().bg);
  wcPill(s, wcPillX2(), 38, wcRec ? "REC" : RPTR("Rek"), wcRec ? T().danger : blend565(T().bg, T().text, 28), wcRec ? T().bg : T().text);
}

static const char* const WC_TAB_N[5] = { "Amp", "Heat", "Fase", "Orang", "Info" };

static void wcDrawTabs(LGFX_Sprite& s) {
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  int tw = (SCR_W - 16) / 5;
  for (int i = 0; i < 5; i++) {
    int x = 8 + tw * i;
    bool sel = i == wcTab;
    nyxAaRR(s, x, wcTabY(), tw - 3, 18, 9, sel ? T().accent : blend565(T().bg, T().text, 28));
    wcTextC(s, x + (tw - 3) / 2, wcTabY() + 5, WC_TAB_N[i], sel ? T().bg : T().text);
  }
}

static void wcDrawFooter(LGFX_Sprite& s) {
  char ft[72]; uint16_t col = T().subtext;
  if (wcErr != 0 && !wcRun) { char eb[40]; wcErrText(eb, sizeof(eb)); snprintf(ft, sizeof(ft), "%s", eb); col = T().danger; }
  else if (wcRun) {
    const char* bw = wcCwb ? "HT40" : "HT20";
    snprintf(ft, sizeof(ft), "CH %d | %s | %d dBm | %d pkt/s%s", (int)wcCh, bw, (int)lroundf(wcE.rssiAvg), (int)lroundf(wcE.rate), wcRec ? " | REC" : "");
  } else snprintf(ft, sizeof(ft), "WiFi CSI");
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  ccFitLabel(s, ft, sizeof(ft), SCR_W - 12);
  wcTextC(s, SCR_W / 2, SCR_H - 12, ft, col);
}

static void wcMsgPanel(LGFX_Sprite& s, int x, int y, int w, int h, const char* l1, const char* l2, uint16_t c1) {
  wcPanel(s, x, y, w, h, 12, T().surface, 190);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  int my = y + h / 2 - (l2 ? 10 : 4);
  wcTextC(s, x + w / 2, my, l1, c1);
  if (l2) wcTextC(s, x + w / 2, my + 14, l2, T().subtext);
}

// garis dari larik nilai ke koordinat plot
static void wcPlotLine(LGFX_Sprite& s, const float* v, float lo, float hi, int ix, int iy, int iw, int ih, uint16_t col, bool thick) {
  float span = hi - lo; if (span <= 0) span = 1;
  int lx = 0, ly = 0;
  for (int k = 0; k < WCSI_NSC; k++) {
    float f = (v[k] - lo) / span; if (f < 0) f = 0; if (f > 1) f = 1;
    int x = ix + iw * k / (WCSI_NSC - 1), y = iy + ih - (int)(f * ih);
    if (k) { s.drawLine(lx, ly, x, y, col); if (thick) s.drawLine(lx, ly + 1, x, y + 1, col); }
    lx = x; ly = y;
  }
}

static void wcPauseBadge(LGFX_Sprite& s, int x, int y) {
  if (!wcPaused) return;
  nyxAaRR(s, x, y, 38, 14, 7, WC_YELLOW);
  s.setTextColor(T().bg); s.setCursor(x + 5, y + 3); s.print(RPTR("JEDA"));
}

// ---------------------------------------------------------------------
// Tab Amp
// ---------------------------------------------------------------------
static void wcDrawAmp(LGFX_Sprite& s, int x, int y, int w, int h) {
  wcPanel(s, x, y, w, h, 12, T().surface, 190);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (wcE.nAccepted == 0) { wcTextC(s, x + w / 2, y + h / 2 - 4, wcRun ? RPTR("Menunggu paket CSI...") : RPTR("Ketuk Mulai"), T().subtext); return; }
  int ix = x + 28, iy = y + 8, iw = w - 36, ih = h - 24;
  float mx = 1; for (int k = 0; k < WCSI_NSC; k++) if (wcE.envMax[k] > mx) mx = wcE.envMax[k];
  float step = mx < 20 ? 5.0f : (mx < 50 ? 10.0f : (mx < 100 ? 20.0f : 50.0f));
  float top = ceilf(mx * 1.05f / step) * step;
  uint16_t dim = blend565(T().surface, T().subtext, 110);
  for (int g = 0; g <= 4; g++) {
    int yy = iy + ih - ih * g / 4;
    s.drawFastHLine(ix, yy, iw, dim);
    char lb[8]; snprintf(lb, sizeof(lb), "%d", (int)(top * g / 4 + 0.5f));
    wcTextR(s, ix - 3, yy - 3, lb, T().subtext);
  }
  wcPlotLine(s, wcE.envMax, 0, top, ix, iy, iw, ih, blend565(T().surface, T().accent, 120), false);
  wcPlotLine(s, wcE.envMin, 0, top, ix, iy, iw, ih, blend565(T().surface, T().accent, 120), false);
  wcPlotLine(s, wcE.ampNow, 0, top, ix, iy, iw, ih, T().accent, true);
  wcText(s, ix, iy + ih + 5, "-26", T().subtext);
  wcTextC(s, ix + iw / 2, iy + ih + 5, "sub-carrier", T().subtext);
  wcTextR(s, ix + iw, iy + ih + 5, "+26", T().subtext);
  wcPauseBadge(s, x + w - 46, y + 4);
}

// ---------------------------------------------------------------------
// Tab Heat (waterfall)
// ---------------------------------------------------------------------
static void wcDrawHeat(LGFX_Sprite& s, int x, int y, int w, int h) {
  wcPanel(s, x, y, w, h, 12, T().surface, 190);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (wcE.count < 5) { wcTextC(s, x + w / 2, y + h / 2 - 4, wcRun ? RPTR("Menunggu paket CSI...") : RPTR("Ketuk Mulai"), T().subtext); return; }
  int ix = x + 6, iy = y + 6, iw = w - 12, ih = h - 22;
  int cw = iw / WCSI_NSC; if (cw < 1) cw = 1;
  int offx = ix + (iw - cw * WCSI_NSC) / 2;
  int rh = ih >= 110 ? 2 : 1;
  int rows = ih / rh; if (rows > wcE.count) rows = wcE.count;
  float mean[WCSI_NSC], lo = 1e9f, hi = 0;
  for (int k = 0; k < WCSI_NSC; k++) {
    float m = 0; for (int r = 0; r < rows; r++) { float v = wcE.binAt(r)[k]; m += v; if (v < lo) lo = v; if (v > hi) hi = v; }
    mean[k] = m / rows;
  }
  if (hi - lo < 1) hi = lo + 1;
  for (int r = 0; r < rows; r++) {                                   // baris teratas = paling baru
    const float* b = wcE.binAt(r);
    for (int k = 0; k < WCSI_NSC; k++) {
      float t;
      if (wcHeatDelta) { float m = mean[k] > 1 ? mean[k] : 1; t = 0.5f + (b[k] - mean[k]) / (m * 0.3f); }
      else t = (b[k] - lo) / (hi - lo);
      s.fillRect(offx + k * cw, iy + r * rh, cw, rh, wcsiColorMap(t));
    }
  }
  s.drawRect(offx - 1, iy - 1, cw * WCSI_NSC + 2, rows * rh + 2, T().subtext);
  int ly = y + h - 14;
  char lb[20]; snprintf(lb, sizeof(lb), "0s .. -%.0fs", rows * WCSI_BIN_MS / 1000.0f);
  wcText(s, x + 8, ly, lb, T().subtext);
  nyxAaRR(s, x + w - 8 - 52, ly - 3, 52, 14, 7, blend565(T().bg, T().text, 28));
  wcTextC(s, x + w - 8 - 26, ly, wcHeatDelta ? "Delta" : "Abs", T().text);
  wcPauseBadge(s, x + w / 2 - 19, ly - 3);
}

// ---------------------------------------------------------------------
// Tab Fase
// ---------------------------------------------------------------------
static void wcDrawPhase(LGFX_Sprite& s, int x, int y, int w, int h) {
  wcPanel(s, x, y, w, h, 12, T().surface, 190);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  if (wcE.nAccepted == 0) { wcTextC(s, x + w / 2, y + h / 2 - 4, wcRun ? RPTR("Menunggu paket CSI...") : RPTR("Ketuk Mulai"), T().subtext); return; }
  int ix = x + 28, iy = y + 8, iw = w - 36, ih = h - 24;
  uint16_t dim = blend565(T().surface, T().subtext, 110);
  const float LIM = 3.2f;
  static const char* const lab[3] = { "3.1", "0", "-3.1" };
  for (int g = 0; g < 3; g++) {
    int yy = iy + ih * g / 2;
    s.drawFastHLine(ix, yy, iw, g == 1 ? T().subtext : dim);
    wcTextR(s, ix - 3, yy - 3, lab[g], T().subtext);
  }
  wcPlotLine(s, wcE.phNow, -LIM, LIM, ix, iy, iw, ih, blend565(T().surface, T().text, 110), false);
  wcPlotLine(s, wcE.phAvg, -LIM, LIM, ix, iy, iw, ih, T().accent, true);
  wcText(s, ix, iy + ih + 5, "-26", T().subtext);
  wcTextC(s, ix + iw / 2, iy + ih + 5, RPTR("fase (rad)"), T().subtext);
  wcTextR(s, ix + iw, iy + ih + 5, "+26", T().subtext);
  wcPauseBadge(s, x + w - 46, y + 4);
}

// ---------------------------------------------------------------------
// Tab Orang (gerak / kehadiran / napas)
// ---------------------------------------------------------------------
static const char* wcStateText(int st) {
  switch (st) {
    case WCSI_ST_MOTION:  return RPTR("Ada gerak");
    case WCSI_ST_SETTLE:  return RPTR("Baru ada gerak");
    case WCSI_ST_STILL:   return RPTR("Ada orang (diam)");
    case WCSI_ST_EMPTY:   return RPTR("Kosong");
    case WCSI_ST_ANALYZE: return RPTR("Menganalisis...");
    default:              return RPTR("Menunggu paket");
  }
}
static uint16_t wcStateColor(int st) {
  switch (st) {
    case WCSI_ST_MOTION: return WC_ORANGE;
    case WCSI_ST_SETTLE: return WC_YELLOW;
    case WCSI_ST_STILL:  return T().good;
    case WCSI_ST_EMPTY:  return T().accent;
    case WCSI_ST_ANALYZE: return T().subtext;
    default:             return T().danger;
  }
}

// L: 0..3 kartu, 4..5 bar gerak, 6..7 napas, 8..9 tombol, 10..13 area grafik, 14..15 kolom kiri (x, lebar)
static void wcLayoutPerson(int* L) {
  int bx = 8, by = wcBodyTop(), bw = SCR_W - 16, bh = wcBodyBot() - by;
  bool land = SCR_W > SCR_H;
  int colW = land ? bw * 52 / 100 : bw;
  L[0] = bx; L[1] = by; L[2] = colW; L[3] = 32;
  L[4] = by + 36; L[5] = 22;
  L[6] = by + 62; L[7] = 22;
  L[8] = by + bh - 24; L[9] = 24;
  L[14] = bx; L[15] = colW;
  if (land) { L[10] = bx + colW + 6; L[11] = by; L[12] = bw - colW - 6; L[13] = bh; }
  else      { L[10] = bx; L[11] = by + 88; L[12] = bw; L[13] = (L[8] - 4) - (by + 88); }
}

static void wcDrawGraphs(LGFX_Sprite& s, int gx, int gy, int gw, int gh) {
  if (gh < 30) return;
  bool both = gh >= 80;
  int h1 = both ? gh * 58 / 100 : gh, h2 = gh - h1 - 4;
  // --- riwayat gerak 30 s ---
  wcPanel(s, gx, gy, gw, h1, 10, T().surface, 190);
  int ix = gx + 6, iy = gy + 14, iw = gw - 12, ih = h1 - 20;
  wcText(s, gx + 8, gy + 3, RPTR("Gerak 30 dtk"), T().subtext);
  if (iw > 10 && ih > 6) {
    float ymax = wcE.thr * 3.0f;
    for (int i = 0; i < WCSI_BINS; i++) if (wcE.histScore[i] > ymax) ymax = wcE.histScore[i];
    if (ymax <= 0) ymax = 1;
    for (int c = 0; c < iw; c++) {
      int i0 = c * WCSI_BINS / iw, i1 = (c + 1) * WCSI_BINS / iw; if (i1 <= i0) i1 = i0 + 1;
      float v = 0; for (int i = i0; i < i1 && i < WCSI_BINS; i++) if (wcE.histScore[i] > v) v = wcE.histScore[i];
      int bh = (int)(v / ymax * ih); if (bh < 1 && v > 0) bh = 1;
      s.drawFastVLine(ix + c, iy + ih - bh, bh, v > wcE.thr ? (uint16_t)WC_ORANGE : (uint16_t)T().accent);
    }
    int ty = iy + ih - (int)(wcE.thr / ymax * ih);
    for (int xx = ix; xx < ix + iw; xx += 6) s.drawFastHLine(xx, ty, 3, T().text);
  }
  // --- spektrum napas ---
  if (both && h2 > 24) {
    int y2 = gy + h1 + 4;
    wcPanel(s, gx, y2, gw, h2, 10, T().surface, 190);
    wcText(s, gx + 8, y2 + 3, RPTR("Spektrum napas"), T().subtext);
    int jx = gx + 6, jy = y2 + 14, jw = gw - 12, jh = h2 - 28;
    if (jh > 4) {
      int pk = 0; for (int i = 1; i < WCSI_BR_N; i++) if (wcE.spec[i] > wcE.spec[pk]) pk = i;
      for (int i = 0; i < WCSI_BR_N; i++) {
        int x0 = jx + jw * i / WCSI_BR_N, x1 = jx + jw * (i + 1) / WCSI_BR_N - 1; if (x1 < x0) x1 = x0;
        int bh = (int)(wcE.spec[i] * jh);
        uint16_t col = (wcE.breathValid && i == pk) ? (uint16_t)T().good : blend565(T().surface, T().accent, 150);
        s.fillRect(x0, jy + jh - bh, x1 - x0 + 1, bh, col);
      }
      wcText(s, jx, jy + jh + 3, "6", T().subtext);
      wcTextC(s, jx + jw * 15 / WCSI_BR_N, jy + jh + 3, "15", T().subtext);
      wcTextR(s, jx + jw, jy + jh + 3, "30/mnt", T().subtext);
    }
  }
}

static void wcDrawPerson(LGFX_Sprite& s) {
  int L[16]; wcLayoutPerson(L);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  int st = wcRun ? wcE.state : (int)WCSI_ST_NODATA;
  if (!wcRun) {                                                      // belum jalan: pesan saja
    char eb[40]; wcErrText(eb, sizeof(eb));
    wcMsgPanel(s, 8, wcBodyTop(), SCR_W - 16, wcBodyBot() - wcBodyTop(), eb[0] ? eb : RPTR("Ketuk Mulai untuk membaca CSI"),
               wcErr == 2 ? RPTR("Aktifkan wifi_csi di Build Arduino Libs") : (wcErr == 1 ? RPTR("Sambungkan WiFi dulu") : nullptr), eb[0] ? T().danger : T().subtext);
    return;
  }
  // --- kartu status ---
  wcPanel(s, L[0], L[1], L[2], L[3], 10, T().surface, 190);
  uint16_t sc = wcStateColor(st);
  nyxAaCircle(s, L[0] + 14, L[1] + L[3] / 2, 5, sc);
  const char* stx = wcStateText(st);
  s.setTextSize(2);
  int avail = L[2] - 30;
  if ((int)s.textWidth(stx) > avail) s.setTextSize(1);
  int th = s.fontHeight();
  wcText(s, L[0] + 26, L[1] + (L[3] - th) / 2, stx, T().text);
  s.setTextSize(1);
  // --- bar gerak ---
  wcPanel(s, L[0], L[4], L[2], L[5], 8, T().surface, 190);
  wcText(s, L[0] + 8, L[4] + 7, RPTR("Gerak"), T().subtext);
  int bx0 = L[0] + 8 + (int)s.textWidth(RPTR("Gerak")) + 8, bx1 = L[0] + L[2] - 50, by0 = L[4] + 7, bhh = 8;
  s.drawRect(bx0, by0, bx1 - bx0, bhh, T().subtext);
  float ratio = wcE.thr > 0 ? wcE.score / (wcE.thr * 2.0f) : 0; if (ratio > 1) ratio = 1;
  if (bx1 - bx0 > 4) {
    s.fillRect(bx0 + 1, by0 + 1, (int)((bx1 - bx0 - 2) * ratio), bhh - 2, wcE.score > wcE.thr ? (uint16_t)WC_ORANGE : (uint16_t)T().accent);
    int mxk = bx0 + (bx1 - bx0) / 2; s.drawFastVLine(mxk, by0 - 2, bhh + 4, T().text);
  }
  char ln[32]; snprintf(ln, sizeof(ln), "x%.1f", wcE.thr > 0 ? wcE.score / wcE.thr : 0.0f);
  wcTextR(s, L[0] + L[2] - 8, L[4] + 7, ln, T().text);
  // --- napas ---
  wcPanel(s, L[0], L[6], L[2], L[7], 8, T().surface, 190);
  wcText(s, L[0] + 8, L[6] + 7, RPTR("Napas"), T().subtext);
  if (wcE.breathValid) snprintf(ln, sizeof(ln), "%.1f /mnt", wcE.breathBpm);
  else if (wcE.stillBins < WCSI_STILL_NEED && wcE.state != WCSI_ST_NODATA) snprintf(ln, sizeof(ln), "%s %ds", RPTR("diam"), (int)((WCSI_STILL_NEED - wcE.stillBins) / 10));
  else snprintf(ln, sizeof(ln), "-");
  wcTextR(s, L[0] + L[2] - 8, L[6] + 7, ln, wcE.breathValid ? (uint16_t)T().good : (uint16_t)T().subtext);
  // --- tombol ---
  int cw = L[15], bx = L[14], by = L[8];
  bool calIng = wcE.calibrating;
  nyxAaRR(s, bx, by, cw * 45 / 100, L[9], 12, calIng ? (uint16_t)T().danger : (uint16_t)T().accent);
  if (calIng) snprintf(ln, sizeof(ln), "%s %ds", RPTR("Batal"), (int)((WCSI_CAL_BINS - wcE.calDone) / 10));
  else snprintf(ln, sizeof(ln), "%s", RPTR("Kalibrasi"));
  wcTextC(s, bx + cw * 45 / 200, by + (L[9] - 8) / 2, ln, T().bg);
  int mx0 = bx + cw * 52 / 100, plx = bx + cw - 26;
  nyxAaRR(s, mx0, by, 26, L[9], 12, blend565(T().bg, T().text, 28));
  wcTextC(s, mx0 + 13, by + (L[9] - 8) / 2, "-", T().text);
  nyxAaRR(s, plx, by, 26, L[9], 12, blend565(T().bg, T().text, 28));
  wcTextC(s, plx + 13, by + (L[9] - 8) / 2, "+", T().text);
  snprintf(ln, sizeof(ln), "%s %d/5", RPTR("Sens"), wcE.sens);
  wcTextC(s, (mx0 + 26 + plx) / 2, by + (L[9] - 8) / 2, ln, T().text);
  if (!wcE.calibrated && !calIng) wcTextC(s, bx + cw / 2, by - 12, RPTR("Kalibrasi saat ruangan kosong"), WC_YELLOW);
  wcDrawGraphs(s, L[10], L[11], L[12], L[13]);
}

// ---------------------------------------------------------------------
// Tab Info
// ---------------------------------------------------------------------
#define WC_INFO_ROWS 11

static int wcInfoRowH(int h) { int rh = (h - 12) / WC_INFO_ROWS; return rh > 13 ? 13 : (rh < 10 ? 10 : rh); }

static void wcDrawInfo(LGFX_Sprite& s, int x, int y, int w, int h) {
  wcPanel(s, x, y, w, h, 12, T().surface, 190);
  s.setFont(emjF(&lgfx::fonts::Font0)); s.setTextSize(1);
  char k[WC_INFO_ROWS][16], v[WC_INFO_ROWS][44];
  const char* phy = wcSig == 0 ? "11b/g" : (wcSig == 1 ? "11n (HT)" : "11ac (VHT)");
  snprintf(k[0], 16, "SSID");      snprintf(v[0], 44, "%s", wcSsid[0] ? wcSsid : "-");
  snprintf(k[1], 16, "BSSID");     snprintf(v[1], 44, "%02X:%02X:%02X:%02X:%02X:%02X", wcBssid[0], wcBssid[1], wcBssid[2], wcBssid[3], wcBssid[4], wcBssid[5]);
  snprintf(k[2], 16, "%s", RPTR("Kanal")); snprintf(v[2], 44, "%d | %s", (int)wcCh, wcCwb ? "40 MHz" : "20 MHz");
  snprintf(k[3], 16, "PHY");       snprintf(v[3], 44, "%s | CSI %d B", phy, (int)wcLen);
  snprintf(k[4], 16, "RSSI");      snprintf(v[4], 44, "%.0f dBm | noise %.0f", wcE.rssiAvg, wcE.noiseAvg);
  snprintf(k[5], 16, "%s", RPTR("Paket/dtk")); snprintf(v[5], 44, "%.1f", wcE.rate);
  snprintf(k[6], 16, "%s", RPTR("Paket")); snprintf(v[6], 44, "%lu / %lu / %lu", (unsigned long)wcE.nAccepted, (unsigned long)wcE.nDropped, (unsigned long)wcQDrop);
  if (WC_PING_MS[wcPingIdx] == 0) snprintf(v[7], 44, "%s", RPTR("mati (hanya beacon)")); else snprintf(v[7], 44, "%d ms", (int)WC_PING_MS[wcPingIdx]);
  snprintf(k[7], 16, "Ping");
  snprintf(k[8], 16, "%s", RPTR("Sumber")); snprintf(v[8], 44, "%s", wcOnlyRouter ? RPTR("hanya router") : RPTR("semua pengirim"));
  snprintf(k[9], 16, "%s", RPTR("Filter CSI")); snprintf(v[9], 44, "%s", wcChanFilter ? RPTR("halus (aktif)") : RPTR("mentah"));
  snprintf(k[10], 16, "REC");
  if (wcRec) snprintf(v[10], 44, "%lu %s | %lu KB", (unsigned long)wcRecRows, RPTR("baris"), (unsigned long)(wcRecBytes / 1024));
  else snprintf(v[10], 44, "%s", sdReady ? "/csi/*.csv" : RPTR("SD tidak ada"));
  int rh = wcInfoRowH(h), yy = y + 6, half = w * 38 / 100;
  for (int i = 0; i < WC_INFO_ROWS; i++, yy += rh) {
    wcText(s, x + 10, yy, k[i], T().subtext);
    char vb[44]; strlcpy(vb, v[i], sizeof(vb));
    ccFitLabel(s, vb, sizeof(vb), w - half - 22);
    bool tap = i == 7 || i == 8 || i == 9;
    wcText(s, x + half, yy, vb, tap ? (uint16_t)T().accent : (uint16_t)T().text);
    if (tap) wcTextR(s, x + w - 8, yy, ">", T().accent);
  }
}

// ---------------------------------------------------------------------
// Antarmuka app (dipanggil dari tabel apps[])
// ---------------------------------------------------------------------
void wcsiEnter() {
  wcLoadPrefs();
  wcDown = false; wcMoved = false; wcPaused = false; wcErr = 0; wcRedrawMs = 0;
  wcE.init(wcRing);
  if (WiFi.status() == WL_CONNECTED) wcsiStart(); else wcErr = 1;
  needRedraw = true;
}

void wcsiExit() {
  wcDown = false;
  wcsiStop();
  wcSavePrefs();
  wcCfgFlush();                                                      // WCSI_FFAT_V1
}

void drawWcsi(LGFX_Sprite& s) {
  if (wallpaperReady) wallpaperImg.pushSprite(&s, 0, 0); else iosBackdrop(s);
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  wcDrawHeader(s);
  wcDrawTabs(s);
  int bx = 8, by = wcBodyTop(), bw = SCR_W - 16, bh = wcBodyBot() - by;
  if (!wcRun && wcTab != 3 && wcTab != 4) {
    char eb[40]; wcErrText(eb, sizeof(eb));
    wcMsgPanel(s, bx, by, bw, bh, eb[0] ? eb : RPTR("Ketuk Mulai untuk membaca CSI"), nullptr, eb[0] ? (uint16_t)T().danger : (uint16_t)T().subtext);
  } else {
    switch (wcTab) {
      case 0: wcDrawAmp(s, bx, by, bw, bh); break;
      case 1: wcDrawHeat(s, bx, by, bw, bh); break;
      case 2: wcDrawPhase(s, bx, by, bw, bh); break;
      case 3: wcDrawPerson(s); break;
      default: wcDrawInfo(s, bx, by, bw, bh); break;
    }
  }
  wcDrawFooter(s);
  drawBack(s); drawToast(s);
}

static void wcToggleRun() {
  vibTap();
  if (wcRun) { wcsiStop(); wcErr = 0; }
  else if (!wcsiStart()) { char eb[40]; wcErrText(eb, sizeof(eb)); showToast(eb); vibWarn(); }
  needRedraw = true;
}

static void wcToggleRec() {
  if (!wcRun) { showToast(RPTR("Mulai dulu")); vibWarn(); return; }
  vibTap();
  if (wcRec) { wcRecStop(); showToast(RPTR("Rekaman disimpan")); }
  else if (wcRecStart()) showToast(wcRecName);
  needRedraw = true;
}

static void wcTap(int x, int y) {
  if (y >= 22 && y < 56) {                                          // header
    if (x >= wcPillX2()) wcToggleRec();
    else if (x >= wcPillX1()) wcToggleRun();
    return;
  }
  if (y >= wcTabY() && y < wcTabY() + 18) {                         // tab
    int tw = (SCR_W - 16) / 5, i = (x - 8) / tw;
    if (i < 0) i = 0;
    if (i > 4) i = 4;
    if (i != wcTab) { vibTap(); wcTab = (uint8_t)i; wcSavePrefs(); needRedraw = true; }
    return;
  }
  if (y < wcBodyTop() || y >= wcBodyBot()) return;
  if (wcTab <= 2) {
    if (wcTab == 1 && y >= wcBodyBot() - 20 && x >= SCR_W - 8 - 60) { vibTap(); wcHeatDelta = !wcHeatDelta; wcSavePrefs(); needRedraw = true; return; }
    if (wcRun) { vibTap(); wcPaused = !wcPaused; needRedraw = true; }   // ketuk grafik = jeda / lanjut
    return;
  }
  if (wcTab == 3) {
    if (!wcRun) return;
    int L[16]; wcLayoutPerson(L);
    if (y >= L[8] && y < L[8] + L[9]) {
      int cw = L[15], bx = L[14], mx0 = bx + cw * 52 / 100, plx = bx + cw - 26;
      if (x >= bx && x < bx + cw * 45 / 100) {
        vibTap();
        if (wcE.calibrating) wcE.calibCancel(); else { wcE.calibStart(); showToast(RPTR("Kosongkan ruangan 15 dtk")); }
        needRedraw = true;
      } else if (x >= mx0 && x < mx0 + 30) { if (wcE.sens > 1) { vibTap(); wcE.setSens(wcE.sens - 1); wcSaveRouter(); needRedraw = true; } }
      else if (x >= plx - 4) { if (wcE.sens < 5) { vibTap(); wcE.setSens(wcE.sens + 1); wcSaveRouter(); needRedraw = true; } }
    }
    return;
  }
  // Info: baris Ping / Sumber / Filter CSI bisa diketuk
  int h = wcBodyBot() - wcBodyTop(), rh = wcInfoRowH(h), row = (y - (wcBodyTop() + 6)) / rh;
  if (row == 7) {
    vibTap();
    wcPingIdx = (uint8_t)((wcPingIdx + 1) % 5);
    if (wcRun) { wcPingStop(); wcPingStart(); }
    wcSavePrefs(); needRedraw = true;
  } else if (row == 8) {
    vibTap(); wcOnlyRouter = !wcOnlyRouter; wcSavePrefs(); needRedraw = true;
  } else if (row == 9) {
    vibTap(); wcChanFilter = !wcChanFilter; wcSavePrefs();
    if (wcRun) { wcsiStop(); wcsiStart(); }                         // konfigurasi CSI berlaku saat dimulai ulang
    needRedraw = true;
  }
}

void wcsiTouch(int x, int y, bool held, bool isNew) {
  if (isNew) {
    if (isBack(x, y)) { wcDown = false; navBack(); return; }
    wcDown = true; wcMoved = false; wcPx = x; wcPy = y;
    return;
  }
  if (held) {
    if (!wcDown) return;
    if (!wcMoved && (abs(x - wcPx) > 10 || abs(y - wcPy) > 10)) wcMoved = true;
    return;
  }
  if (!wcDown) return;                                              // jari dilepas
  wcDown = false;
  if (!wcMoved) wcTap(wcPx, wcPy);
}
