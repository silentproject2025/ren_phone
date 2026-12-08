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

// Port tata letak drawCalc() NyxOS: tombol pil, operator warna aksen
static String calcFmt(double v) {
  String s = String(v, 4);
  while (s.endsWith("0")) s.remove(s.length() - 1);
  if (s.endsWith(".")) s.remove(s.length() - 1);
  return s;
}

void appCalc() {
  static const char *const L[5][4] = {{"C","+/-","%","/"},{"7","8","9","x"},{"4","5","6","-"},{"1","2","3","+"},{"0",".","<","="}};
  String in = "0";
  double a = 0;
  char op = 0;
  bool fresh = true;
  header("Kalkulator");
  while (true) {
    LCD.fillRoundRect(4, 18, 232, 22, 6, 0x10A3);
    LCD.setTextColor(0x8C94);
    LCD.setCursor(10, 25);
    if (op) { LCD.print(calcFmt(a).substring(0, 14)); LCD.print(' '); LCD.print(op); }
    LCD.setTextSize(2);
    LCD.setTextColor(0xF7BF);
    LCD.setCursor(230 - LCD.textWidth(in), 22);
    LCD.print(in);
    LCD.setTextSize(1);
    for (int r = 0; r < 5; r++)
      for (int c = 0; c < 4; c++) {
        bool accent = c == 3;
        int x = 4 + c * 59, y = 43 + r * 18;
        LCD.fillRoundRect(x, y, 55, 16, 8, accent ? 0x8BFF : 0x10A3);
        LCD.setTextColor(0xF7BF);
        LCD.setCursor(x + 28 - LCD.textWidth(L[r][c]) / 2, y + 4);
        LCD.print(L[r][c]);
      }
    char k;
    while (!(k = readKey())) {}
    if (k == K_ESC) return;
    if (k == '*') k = 'x';
    if (k == '\n') k = '=';
    if ((k >= '0' && k <= '9') || k == '.') {
      if (fresh) { in = "0"; fresh = false; }
      if (k == '.') { if (in.indexOf('.') < 0) in += k; }
      else if (in == "0") in = String(k);
      else if (in.length() < 14) in += k;
    } else if (k == '\b') {
      in.remove(in.length() - 1);
      if (!in.length() || in == "-") in = "0";
    } else if (k == 'c') { in = "0"; a = 0; op = 0; fresh = true; }
    else if (k == 'n') in = calcFmt(-in.toDouble());
    else if (k == '%') in = calcFmt(in.toDouble() / 100);
    else if (k == '+' || k == '-' || k == 'x' || k == '/' || k == '=') {
      double b = in.toDouble();
      if (op && !fresh) {
        if (op == '+') a += b;
        else if (op == '-') a -= b;
        else if (op == 'x') a *= b;
        else a = b != 0 ? a / b : 0;
      } else if (!op) a = b;
      in = calcFmt(a);
      op = k == '=' ? 0 : k;
      fresh = true;
    }
  }
}

void appStopwatch() {
  bool run = false;
  uint32_t total = 0, start = 0, last = 0;
  header("Stopwatch");
  LCD.setTextColor(0x8C94);
  LCD.setCursor(36, 106);
  LCD.print("ok: mulai/jeda   del: reset");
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
    LCD.fillRoundRect(16, 36, 208, 56, 12, 0x10A3);
    LCD.setTextColor(0xF7BF);
    LCD.setCursor(48, 53);
    LCD.setTextSize(3);
    LCD.printf("%02lu:%02lu.%lu", ms / 60000, ms / 1000 % 60, ms / 100 % 10);
    LCD.setTextSize(1);
  }
}

void appInfo() {
  header("Tentang");
  LCD.fillRoundRect(0, 20, 240, 52, 8, 0x10A3);
  LCD.setTextColor(0xF7BF);
  LCD.setCursor(0, 28);
  LCD.printf("Baterai : %d%%\n", (int)M5Cardputer.Power.getBatteryLevel());
  LCD.printf("RAM     : %u KB bebas\n", (unsigned)(ESP.getFreeHeap() / 1024));
  if (sdOk) LCD.printf("SD      : %llu MB\n", SD.cardSize() / 1048576ULL);
  else LCD.println("SD      : tidak terbaca");
  LCD.println("WiFi    : " + (WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String("putus")));
  while (readKey() != K_ESC) {}
}
