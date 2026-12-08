// Antarmuka NyxOS untuk Cardputer ADV (240x135, tanpa PSRAM: gambar langsung ke LCD)
#include "common.h"
#include "icons_data.h"
#include "boot_logo.h"

// warna tema "Nyx" dari phone.ino
#define NX_BG    0x0842
#define NX_CARD  0x10A3
#define NX_ACC   0x8BFF
#define NX_MUTED 0x8C94
#define NX_DIV   0x2147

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

static lgfx::LovyanGFX *G = &LCD;  // tujuan gambar: layar atau canvas
static int nxOy = 0;             // geser Y saat menggambar ke canvas

static float nxEase(int i, int n) { float r = 1.0f - (float)i / n; return 1.0f - r * r * r; }

static void nxIcon(int x, int y, char sym, uint16_t bg) {
  for (auto &d : nyxIconTbl) {
    if (d.sym != sym) continue;
    for (int i = 0; i < NYX_IC_N * NYX_IC_N; i++) {
      uint8_t b = pgm_read_byte(d.m + i / 2), a = (i & 1) ? (b & 15) : (b >> 4);
      if (!a) continue;
      int r = (bg >> 11) + (31 - (bg >> 11)) * a / 15;
      int g = ((bg >> 5) & 63) + (63 - ((bg >> 5) & 63)) * a / 15;
      int bl = (bg & 31) + (31 - (bg & 31)) * a / 15;
      G->drawPixel(x + i % NYX_IC_N, y + i / NYX_IC_N, (uint16_t)(r << 11 | g << 5 | bl));
    }
    return;
  }
}

static void nxText(const String &s, int cx, int y, uint16_t fg, int size = 1) {
  G->setTextSize(size);
  G->setTextColor(fg);
  G->setCursor(cx - G->textWidth(s) / 2, y);
  G->print(s);
  G->setTextSize(1);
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
  LCD.drawFastHLine(0, 15, 240, NX_DIV);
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
  LCD.setTextColor(TFT_WHITE, NX_BG);
  LCD.setCursor(0, 20);
}

int menu(const String &title, const std::vector<String> &items) {
  int sel = 0, n = items.size();
  while (true) {
    header(title);
    for (int i = sel / 5 * 5, y = 19; i < n && i < sel / 5 * 5 + 5; i++, y += 19) {
      LCD.fillRoundRect(4, y, 232, 17, 6, i == sel ? NX_ACC : NX_CARD);
      LCD.setTextColor(TFT_WHITE);
      LCD.setCursor(12, y + 5);
      LCD.print(items[i].substring(0, 35));
    }
    LCD.fillRoundRect(6, 118, 84, 15, 7, NX_CARD);
    LCD.setTextColor(NX_ACC);
    LCD.setCursor(13, 122);
    LCD.print("< Kembali `");
    char c;
    while (!(c = readKey())) {}
    if (c == K_ESC) return -1;
    if (c == '\n' && n) return sel;
    if (c == ';' && n) sel = (sel + n - 1) % n;
    if (c == '.' && n) sel = (sel + 1) % n;
  }
}

// Port bootStageLogo() NyxOS: wordmark "accretion" naik sambil fade-in, titik oranye meluncur mantul
static uint16_t nxGray(float a) {
  return (uint16_t)((int)(31 * a) << 11 | (int)(63 * a) << 5 | (int)(31 * a));
}
static uint16_t nxOrange(float a) {   // RGB(250,62,4)
  return (uint16_t)((int)(31 * a) << 11 | (int)(15 * a) << 5);
}
static float nxSeg(float p, float a, float b) {
  float t = (p - a) / (b - a);
  return t < 0 ? 0 : t > 1 ? 1 : t;
}

void nxBoot() {
  const BootLogo *L = &BOOT_LOGO_S;
  const int w = 240, h = 60, top = 38;
  const int cx = w / 2, cy = h / 2;
  M5Canvas c(&LCD);
  c.setColorDepth(16);
  if (!c.createSprite(w, h)) return;
  LCD.fillScreen(0x0000);
  const int fx = cx - L->tw / 2 + L->dx, fy = cy - L->h / 2 + L->dy;
  const uint32_t t0 = millis();
  float p = 0;
  while (p < 1.0f) {
    p = (millis() - t0) / 1200.0f;
    if (p > 1.0f) p = 1.0f;
    c.fillScreen(0x0000);
    float s = nxSeg(p, 0.30f, 0.72f);
    float wp = s >= 1 ? 1.0f : 1.0f - powf(2.0f, -10.0f * s);
    if (wp > 0.01f) {
      const int x0 = cx - L->tw / 2, y0 = cy - L->h / 2 + (int)((1 - wp) * 6 + 0.5f);
      for (int i = 0; i < L->w * L->h; i++) {
        uint8_t px = L->px[i >> 1];
        int v = (i & 1) ? (px & 15) : (px >> 4);
        if (v) c.drawPixel(x0 + i % L->w, y0 + i / L->w, nxGray(wp * v / 15.0f));
      }
    }
    float tp = nxSeg(p, 0.40f, 0.86f), u = tp - 1.0f;
    float e = tp <= 0 ? 0 : 1.0f + 2.70158f * u * u * u + 1.70158f * u * u;
    int dx = cx + (int)((fx - cx) * e), dy = cy + (int)((fy - cy) * e);
    int dr = 3 + (int)((L->dr - 3) * min(1.0f, tp * 1.6f) + 0.5f);
    float da = nxSeg(p, 0.0f, 0.14f), glow = sinf(3.14159f * tp);
    if (da > 0.01f) {
      if (glow > 0.02f) c.fillCircle(dx, dy, dr + 3, nxOrange(0.16f * glow * da));
      c.fillCircle(dx, dy, dr, nxOrange(da));
    }
    c.pushSprite(0, top);
    delay(1);
  }
  delay(250);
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
    if (readKey() == '\n') break;
  }
  M5Canvas c(&LCD);
  c.setColorDepth(8);
  if (!c.createSprite(240, 135)) return;
  c.fillScreen(NX_BG);
  G = &c;
  nxText(last, 120, 45, TFT_WHITE, 5);
  G = &LCD;
  for (int f = 1; f <= 10; f++) {
    int off = 135 * nxEase(f, 10);
    c.pushSprite(0, -off);
    LCD.fillRect(0, 135 - off, 240, off, NX_BG);
    delay(14);
  }
}

static void nxControl() {
  for (int f = 1; f <= 8; f++) {
    LCD.fillRoundRect(0, -10, 240, 10 + 135 * nxEase(f, 8), 10, NX_CARD);
    delay(14);
  }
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

static void nxZoom(int i, uint16_t color, bool open) {
  const int cx = (i % 4) * 60 + 30, cy = 38 + (i / 4 % 2) * 55;
  for (int f = 1; f <= 9; f++) {
    float k = nxEase(f, 9);
    if (!open) k = 1.0f - k;
    int w = 38 + 202 * k, h = 38 + 97 * k;
    int x = (cx - 19) * (1 - k), y = (cy - 19) * (1 - k);
    if (!open) LCD.fillScreen(NX_BG);
    LCD.fillRoundRect(x, y, w, h, 10, color);
    delay(14);
  }
}

static void nxCell(int i, bool sel) {
  int x = (i % 4) * 60, y = 17 + (i / 4 % 2) * 55 - nxOy;
  const NxApp &a = nxApps[i];
  G->fillRect(x, y, 60, 55, NX_BG);
  if (sel) G->fillRoundRect(x + 9, y, 42, 42, 12, TFT_WHITE);
  G->fillRoundRect(x + 11, y + 2, 38, 38, 10, a.color);
  nxIcon(x + 14, y + 5, a.icon, a.color);
  nxText(a.name, x + 30, y + 45, sel ? TFT_WHITE : NX_MUTED);
}

static void nxPage(int sel) {
  for (int i = sel / 8 * 8; i < NX_N && i < sel / 8 * 8 + 8; i++) nxCell(i, i == sel);
}

// geser halaman Home; kalau RAM tidak cukup, langsung gambar biasa
static void nxSlide(int sel, int dir) {
  M5Canvas c(&LCD);
  c.setColorDepth(8);
  if (!c.createSprite(240, 110)) return;
  c.fillScreen(NX_BG);
  G = &c; nxOy = 17;
  nxPage(sel);
  G = &LCD; nxOy = 0;
  for (int f = 1; f <= 10; f++) {
    c.pushSprite(dir * (int)(240 * (1.0f - nxEase(f, 10))), 17);
    delay(12);
  }
}

void nxHome() {
  static int sel = 0;
  int old = -1;
  while (true) {
    if (old < 0 || old / 8 != sel / 8) {
      LCD.fillScreen(NX_BG);
      nxStatus(nxTime() + "  c:kontrol");
      if (old >= 0) nxSlide(sel, sel / 8 > old / 8 ? 1 : -1);
      nxPage(sel);
      for (int p = 0; p < (NX_N + 7) / 8; p++)
        LCD.fillCircle(114 + p * 12, 131, 2, p == sel / 8 ? TFT_WHITE : NX_CARD);
    } else if (old != sel) {
      nxCell(old, false);
      int x = (sel % 4) * 60, y = 17 + (sel / 4 % 2) * 55;
      for (int r = 15; r <= 21; r += 2) {
        LCD.fillRoundRect(x + 30 - r, y + 21 - r, r * 2, r * 2, 12, TFT_WHITE);
        delay(10);
      }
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
    else if (c == '\n') {
      nxZoom(sel, nxApps[sel].color, true);
      nxApps[sel].run();
      nxZoom(sel, nxApps[sel].color, false);
      old = -1;
    }
    else if (c == 'c') { nxControl(); old = -1; }
    else if (c == K_ESC) { nxLock(); old = -1; }
  }
}
