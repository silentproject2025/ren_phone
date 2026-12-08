// Ren Phone Lite - Cardputer ADV
// Navigasi: ; atas, . bawah, ok pilih, ` (esc) kembali
#include "common.h"
bool sdOk = false;

char readKey() {
  M5Cardputer.update();
  delay(10);
  if (!M5Cardputer.Keyboard.isChange() || !M5Cardputer.Keyboard.isPressed()) return 0;
  auto k = M5Cardputer.Keyboard.keysState();
  if (k.enter) return '\n';
  if (k.del) return '\b';
  if (k.word.empty()) return 0;
  char c = k.word.back();
  return (c == '`' || c == '~') ? K_ESC : c;
}

void header(const String &title) {
  LCD.fillScreen(TFT_BLACK);
  LCD.fillRect(0, 0, LCD.width(), 14, TFT_NAVY);
  LCD.setTextColor(TFT_WHITE);
  LCD.setCursor(4, 3);
  LCD.print(title);
  LCD.setCursor(0, 18);
}

int menu(const String &title, const std::vector<String> &items) {
  int sel = 0, n = items.size();
  while (true) {
    header(title);
    for (int i = sel / 11 * 11; i < n && i < sel / 11 * 11 + 11; i++)
      LCD.printf("%c %.36s\n", i == sel ? '>' : ' ', items[i].c_str());
    char c;
    while (!(c = readKey())) {}
    if (c == K_ESC) return -1;
    if (c == '\n' && n) return sel;
    if (c == ';' && n) sel = (sel + n - 1) % n;
    if (c == '.' && n) sel = (sel + 1) % n;
  }
}

bool input(const String &prompt, String &out) {
  out = "";
  while (true) {
    header(prompt);
    LCD.print(out + "_");
    char c;
    while (!(c = readKey())) {}
    if (c == K_ESC) return false;
    if (c == '\n') return true;
    if (c == '\b') { if (out.length()) out.remove(out.length() - 1); }
    else if (out.length() < 120) out += c;
  }
}

void message(const String &text) {
  header("Info");
  LCD.println(text);
  while (!readKey()) {}
}

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  LCD.setRotation((LCD.getRotation() + 3) & 3);
  SPI.begin(CPA_SD_SCK, CPA_SD_MISO, CPA_SD_MOSI, CPA_SD_CS);
  sdOk = SD.begin(CPA_SD_CS, SPI, 25000000);
  WiFi.mode(WIFI_STA);
  Preferences p;
  p.begin("wifi", false);
  String ssid = p.getString("ssid", ""), pass = p.getString("pass", "");
  p.end();
  if (ssid.length()) WiFi.begin(ssid.c_str(), pass.c_str());
  configTzTime("WIB-7", "pool.ntp.org", "time.google.com");
}

void loop() {
  static void (*const apps[])() = { appClock, appWifi, appNotes, appFiles,
                                    appCalc, appStopwatch, appSnake, appInfo,
                                    appWeather, appMusic, appBrightness };
  int i = menu("Ren Phone Lite", { "Jam", "WiFi", "Catatan", "File SD",
                                   "Kalkulator", "Stopwatch", "Snake", "Info",
                                   "Cuaca", "Musik", "Kecerahan" });
  if (i >= 0) apps[i]();
}
