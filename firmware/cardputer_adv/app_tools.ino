#include "common.h"
void appClock() {
  header("Jam (WIB)");
  uint32_t last = 0;
  while (readKey() != K_ESC) {
    if (millis() - last < 500) continue;
    last = millis();
    struct tm t;
    LCD.fillRect(0, 30, LCD.width(), 80, TFT_BLACK);
    LCD.setCursor(20, 45);
    if (getLocalTime(&t, 10)) {
      LCD.setTextSize(4);
      LCD.printf("%02d:%02d:%02d\n", t.tm_hour, t.tm_min, t.tm_sec);
      LCD.setTextSize(1);
      LCD.printf("\n      %02d-%02d-%04d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
    } else LCD.print("Belum sinkron. Sambungkan WiFi.");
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
