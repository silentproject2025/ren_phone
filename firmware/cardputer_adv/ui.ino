// Antarmuka NyxOS untuk Cardputer ADV (240x135, tanpa PSRAM: gambar langsung ke LCD)
#include "common.h"
#include "icons_data.h"

#define NX_BG    0x0000
#define NX_CARD  0x18C5
#define NX_ACC   0x8AFF
#define NX_MUTED 0x8C74

struct NxApp { const char *name; char icon; uint16_t color; void (*run)(); };
static const NxApp nxApps[] = {
  {"Jam",'J',0x52BF,appClock},       {"WiFi",'u',0x055F,appWifi},
  {"Catatan",'N',0xFD20,appNotes},   {"File",'F',0x2D7F,appFiles},
  {"Kalkulator",'+',0x6B6D,appCalc}, {"Stopwatch",'t',0xF9A6,appStopwatch},
  {"Snake",'S',0x2E6A,appSnake},     {"Info",'i',0x7BEF,appInfo},
  {"Cuaca",'x',0x24BE,appWeather},   {"Musik",'m',0xF8D2,appMusic},
  {"Layar",'@',0x5ACB,appBrightness}
};
static const int NX_N = sizeof(nxApps) / sizeof(nxApps[0]);

static void nxIcon(int x, int y, char sym, uint16_t bg) {
  for (auto &d : nyxIconTbl) {
    if (d.sym != sym) continue;
    for (int i = 0; i < NYX_IC_N * NYX_IC_N; i++) {
      uint8_t b = pgm_read_byte(d.m + i / 2), a = (i & 1) ? (b & 15) : (b >> 4);
      if (!a) continue;
      int r = (bg >> 11) + (31 - (bg >> 11)) * a / 15;
      int g = ((bg >> 5) & 63) + (63 - ((bg >> 5) & 63)) * a / 15;
      int bl = (bg & 31) + (31 - (bg & 31)) * a / 15;
      LCD.drawPixel(x + i % NYX_IC_N, y + i / NYX_IC_N, (uint16_t)(r << 11 | g << 5 | bl));
    }
    return;
  }
}

static void nxText(const String &s, int cx, int y, uint16_t fg, int size = 1) {
  LCD.setTextSize(size);
  LCD.setTextColor(fg);
  LCD.setCursor(cx - LCD.textWidth(s) / 2, y);
  LCD.print(s);
  LCD.setTextSize(1);
}

static String nxTime() {
  struct tm t;
  if (!getLocalTime(&t, 5)) return "--:--";
  char b[6];
  strftime(b, sizeof b, "%H:%M", &t);
  return b;
}

static void nxStatus(const String &title) {
  LCD.fillRect(0, 0, 240, 15, NX_CARD);
  LCD.setTextColor(TFT_WHITE);
  LCD.setCursor(5, 4);
  LCD.print(title.substring(0, 24));
  LCD.setTextColor(WiFi.status() == WL_CONNECTED ? NX_ACC : NX_MUTED);
  LCD.setCursor(158, 4);
  LCD.print("WiFi");
  LCD.setTextColor(TFT_WHITE);
  LCD.setCursor(190, 4);
  LCD.printf("%d%%", (int)M5Cardputer.Power.getBatteryLevel());
}

void header(const String &title) {
  LCD.fillScreen(NX_BG);
  nxStatus(title);
  LCD.setTextColor(TFT_WHITE);
  LCD.setCursor(0, 20);
}

int menu(const String &title, const std::vector<String> &items) {
  int sel = 0, n = items.size();
  while (true) {
    header(title);
    for (int i = sel / 6 * 6, y = 19; i < n && i < sel / 6 * 6 + 6; i++, y += 19) {
      LCD.fillRoundRect(4, y, 232, 17, 6, i == sel ? NX_ACC : NX_CARD);
      LCD.setTextColor(TFT_WHITE);
      LCD.setCursor(12, y + 5);
      LCD.print(items[i].substring(0, 35));
    }
    char c;
    while (!(c = readKey())) {}
    if (c == K_ESC) return -1;
    if (c == '\n' && n) return sel;
    if (c == ';' && n) sel = (sel + n - 1) % n;
    if (c == '.' && n) sel = (sel + 1) % n;
  }
}

void nxBoot() {
  LCD.fillScreen(NX_BG);
  nxText("NyxOS", 120, 48, TFT_WHITE, 4);
  nxText("Cardputer ADV", 120, 90, NX_MUTED);
  for (int w = 0; w <= 100; w += 5) {
    LCD.fillRoundRect(70, 110, w, 4, 2, NX_ACC);
    delay(35);
  }
}

void nxLock() {
  LCD.fillScreen(NX_BG);
  String last;
  while (true) {
    String now = nxTime();
    if (now != last) {
      last = now;
      LCD.fillScreen(NX_BG);
      nxStatus("Terkunci");
      nxText(now, 120, 45, TFT_WHITE, 5);
      nxText("tekan ok untuk membuka", 120, 112, NX_MUTED);
    }
    if (readKey() == '\n') return;
  }
}

static void nxControl() {
  while (true) {
    header("Control Center");
    const int v[2] = { LCD.getBrightness(), M5Cardputer.Speaker.getVolume() };
    const char *label[2] = { "Kecerahan  , /", "Volume  ; ." };
    for (int i = 0; i < 2; i++) {
      int y = 22 + i * 35;
      LCD.setCursor(10, y);
      LCD.print(label[i]);
      LCD.fillRoundRect(10, y + 12, 220, 14, 7, NX_CARD);
      LCD.fillRoundRect(10, y + 12, 14 + 206 * v[i] / 255, 14, 7, NX_ACC);
    }
    bool on = WiFi.getMode() != WIFI_OFF;
    LCD.fillRoundRect(10, 96, 220, 22, 8, on ? NX_ACC : NX_CARD);
    nxText(on ? "WiFi aktif  (w)" : "WiFi mati  (w)", 120, 103, TFT_WHITE);
    char c;
    while (!(c = readKey())) {}
    if (c == K_ESC || c == '\n') return;
    if (c == ',') LCD.setBrightness(max(15, v[0] - 24));
    if (c == '/') LCD.setBrightness(min(255, v[0] + 24));
    if (c == '.') M5Cardputer.Speaker.setVolume(max(0, v[1] - 24));
    if (c == ';') M5Cardputer.Speaker.setVolume(min(255, v[1] + 24));
    if (c == 'w') {
      if (on) WiFi.mode(WIFI_OFF);
      else { WiFi.mode(WIFI_STA); WiFi.begin(); }
    }
  }
}

static void nxCell(int i, bool sel) {
  int x = (i % 4) * 60, y = 17 + (i / 4 % 2) * 55;
  const NxApp &a = nxApps[i];
  LCD.fillRect(x, y, 60, 55, NX_BG);
  if (sel) LCD.fillRoundRect(x + 9, y, 42, 42, 12, TFT_WHITE);
  LCD.fillRoundRect(x + 11, y + 2, 38, 38, 10, a.color);
  nxIcon(x + 14, y + 5, a.icon, a.color);
  nxText(a.name, x + 30, y + 45, sel ? TFT_WHITE : NX_MUTED);
}

void nxHome() {
  static int sel = 0;
  int old = -1;
  while (true) {
    if (old < 0 || old / 8 != sel / 8) {
      LCD.fillScreen(NX_BG);
      nxStatus(nxTime() + "  c:kontrol");
      for (int i = sel / 8 * 8; i < NX_N && i < sel / 8 * 8 + 8; i++) nxCell(i, i == sel);
      for (int p = 0; p < (NX_N + 7) / 8; p++)
        LCD.fillCircle(114 + p * 12, 131, 2, p == sel / 8 ? TFT_WHITE : NX_CARD);
    } else if (old != sel) {
      nxCell(old, false);
      nxCell(sel, true);
    }
    old = sel;
    char c;
    uint32_t t0 = millis();
    while (!(c = readKey()) && millis() - t0 < 20000) {}
    if (!c) { nxStatus(nxTime() + "  c:kontrol"); continue; }
    if (c == ',') sel = (sel + NX_N - 1) % NX_N;
    else if (c == '/') sel = (sel + 1) % NX_N;
    else if (c == ';' && sel >= 4) sel -= 4;
    else if (c == '.') sel = min(NX_N - 1, sel + 4);
    else if (c == '\n') { nxApps[sel].run(); old = -1; }
    else if (c == 'c') { nxControl(); old = -1; }
    else if (c == K_ESC) { nxLock(); old = -1; }
  }
}
