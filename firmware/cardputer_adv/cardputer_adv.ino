// NyxOS - Cardputer ADV
// Navigasi: ; . , / arah, ok pilih, ` (esc) kembali/kunci, c Control Center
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
  LCD.setRotation(1);   // landscape 240x135 (rotasi lama +3 membuat layar jadi portrait 135x240, UI terpotong)
  LCD.setBrightness(128);
  SPI.begin(CPA_SD_SCK, CPA_SD_MISO, CPA_SD_MOSI, CPA_SD_CS);
  sdOk = SD.begin(CPA_SD_CS, SPI, 25000000);
  WiFi.mode(WIFI_STA);
  Preferences p;
  p.begin("wifi", false);
  String ssid = p.getString("ssid", ""), pass = p.getString("pass", "");
  p.end();
  if (ssid.length()) WiFi.begin(ssid.c_str(), pass.c_str());
  configTzTime("WIB-7", "pool.ntp.org", "time.google.com");
  nxBoot();
  nxLock();
}

void loop() {
  nxHome();
}
