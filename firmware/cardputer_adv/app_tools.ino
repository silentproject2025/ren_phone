#include "common.h"
// Port drawClock() NyxOS (phone.ino) ke 240x135, warna tema "Nyx"
static void jamGlow(M5Canvas &s, int x, int y, int r, uint16_t col, int alpha) {
  for (int i = 6; i >= 1; i--) {
    int a = alpha * (7 - i) / 6;
    int rr = (2 * (255 - a) + (col >> 11) * a) / 255 ;
    int g = (2 * 4 * (255 - a) / 4 + ((col >> 5) & 63) * a) / 255;
    int bl = (2 * (255 - a) + (col & 31) * a) / 255;
    s.fillCircle(x, y, r * i / 6, (uint16_t)(rr << 11 | g << 5 | bl));
  }
}

static void jamDraw(M5Canvas &s) {
  const uint16_t BG = 0x0842, SURF = 0x10A3, ACC = 0x8BFF, ACC2 = 0x3E98;
  const uint16_t TXT = 0xF7BF, SUB = 0x8C94, DIV = 0x2147, GOOD = 0x3EF2, BAD = 0xFAEF;
  struct tm t;
  bool ok = getLocalTime(&t, 5);
  s.fillScreen(BG);
  jamGlow(s, 13, -7, 128, ACC, 44);
  jamGlow(s, 240, 135, 81, ACC2, 30);
  s.setFont(&fonts::Font0);
  s.setTextSize(1);
  s.fillRect(0, 0, 240, 14, SURF);
  s.drawFastHLine(0, 14, 240, DIV);
  s.setTextColor(TXT);
  s.setCursor(6, 3);
  if (ok) s.printf("%02d:%02d", t.tm_hour, t.tm_min); else s.print("--:--");
  s.setCursor(205, 3);
  s.printf("%d%%", (int)M5Cardputer.Power.getBatteryLevel());
  s.setCursor(8, 19);
  s.print("Jam");

  const int cx = 52, cy = 73, R = 42;
  s.fillCircle(cx, cy, R, SURF);
  s.drawCircle(cx, cy, R, DIV);
  s.drawCircle(cx, cy, R - 1, DIV);
  for (int i = 0; i < 12; i++) {
    float a = i * 30.0f * DEG_TO_RAD;
    int r1 = (i % 3 == 0) ? R - 8 : R - 5, r2 = R - 3;
    s.drawLine(cx + sinf(a) * r1, cy - cosf(a) * r1, cx + sinf(a) * r2, cy - cosf(a) * r2, (i % 3 == 0) ? TXT : SUB);
  }
  const int x0 = 104;
  if (ok) {
    auto hand = [&](float deg, int len, int thick, uint16_t col) {
      float a = deg * DEG_TO_RAD;
      int ex = cx + sinf(a) * len, ey = cy - cosf(a) * len;
      for (int o = 0; o < thick; o++) {
        s.drawLine(cx + o, cy, ex + o, ey, col);
        s.drawLine(cx, cy + o, ex, ey + o, col);
      }
    };
    hand((t.tm_hour % 12 + t.tm_min / 60.0f) * 30, R / 2, 3, TXT);
    hand((t.tm_min + t.tm_sec / 60.0f) * 6, R * 75 / 100, 2, TXT);
    hand(t.tm_sec * 6, R * 86 / 100, 1, ACC);
    s.fillCircle(cx, cy, 3, ACC);
    s.fillCircle(cx, cy, 1, BG);

    s.setFont(&fonts::FreeSansBold9pt7b);
    s.setTextSize(2);
    s.setTextColor(TXT);
    s.setCursor(x0, 36);
    s.printf("%02d:%02d", t.tm_hour, t.tm_min);
    s.setFont(&fonts::Font0);
    s.setTextSize(1);
    s.setTextColor(ACC);
    s.setCursor(212, 56);
    s.printf(":%02d", t.tm_sec);
    static const char *const days[] = {"Minggu","Senin","Selasa","Rabu","Kamis","Jumat","Sabtu"};
    static const char *const mons[] = {"Jan","Feb","Mar","Apr","Mei","Jun","Jul","Agu","Sep","Okt","Nov","Des"};
    s.setTextColor(SUB);
    s.setCursor(x0, 76);
    s.printf("%s, %d %s %04d", days[t.tm_wday], t.tm_mday, mons[t.tm_mon], t.tm_year + 1900);
    s.setTextColor(GOOD);
    s.setCursor(x0, 90);
    s.print("NTP sinkron");
  } else {
    s.setTextColor(BAD);
    s.setCursor(x0, 68);
    s.print("Tidak sync");
  }
  s.fillRoundRect(6, 118, 84, 15, 7, 0x1906);
  s.setTextColor(ACC);
  s.setCursor(13, 122);
  s.print("< Kembali `");
  s.fillRoundRect(96, 129, 48, 3, 1, SUB);
}

void appClock() {
  M5Canvas s(&LCD);
  s.setColorDepth(16);
  if (!s.createSprite(240, 135)) {
    s.setColorDepth(8);
    if (!s.createSprite(240, 135)) { message("RAM tidak cukup"); return; }
  }
  uint32_t last = 0;
  while (readKey() != K_ESC) {
    if (last && millis() - last < 250) continue;
    last = millis();
    jamDraw(s);
    s.pushSprite(0, 0);
  }
}

static const char *cp;
static bool bad;
static double num() {
  char *end;
  double v = strtod(cp, &end);
  if (end == cp) bad = true;
  cp = end;
  return v;
}
static double term() {
  double v = num();
  while (*cp == '*' || *cp == '/') {
    char op = *cp++;
    double b = num();
    if (op == '*') v *= b;
    else if (b != 0) v /= b;
    else bad = true;
  }
  return v;
}
void appCalc() {
  String e;
  while (input("Hitung (+ - * /)", e)) {
    cp = e.c_str();
    bad = false;
    double v = term();
    while (*cp == '+' || *cp == '-') {
      char op = *cp++;
      double b = term();
      v += op == '+' ? b : -b;
    }
    message(bad || *cp ? String("Input salah") : e + " = " + String(v, 4));
  }
}

void appStopwatch() {
  bool run = false;
  uint32_t total = 0, start = 0, last = 0;
  header("Stopwatch: ok mulai/jeda, del reset");
  while (true) {
    char c = readKey();
    if (c == K_ESC) return;
    if (c == '\n') {
      if (run) total += millis() - start;
      else start = millis();
      run = !run;
    }
    if (c == '\b') { total = 0; run = false; }
    if (!c && millis() - last < 100) continue;
    last = millis();
    uint32_t ms = total + (run ? millis() - start : 0);
    LCD.fillRect(0, 40, LCD.width(), 40, TFT_BLACK);
    LCD.setCursor(30, 45);
    LCD.setTextSize(3);
    LCD.printf("%02lu:%02lu.%lu", ms / 60000, ms / 1000 % 60, ms / 100 % 10);
    LCD.setTextSize(1);
  }
}

void appInfo() {
  header("Info");
  LCD.printf("Baterai : %d%%\n", (int)M5Cardputer.Power.getBatteryLevel());
  LCD.printf("RAM     : %u KB bebas\n", (unsigned)(ESP.getFreeHeap() / 1024));
  if (sdOk) LCD.printf("SD      : %llu MB\n", SD.cardSize() / 1048576ULL);
  else LCD.println("SD      : tidak terbaca");
  LCD.println("WiFi    : " + (WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String("putus")));
  while (readKey() != K_ESC) {}
}
