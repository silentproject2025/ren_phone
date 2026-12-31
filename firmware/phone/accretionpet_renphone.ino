// =====================================================================
// accretionpet_renphone.ino -- app Accretion Pet (SCR_ACPET)   // ACPET_V1
// Semua lewat siaran UDP 4210 di jaringan yang sama: tidak perlu tahu IP pet.
// =====================================================================
#include <WiFiUdp.h>

static const uint32_t ACP_RGB[6] = {0x3CEBFF, 0x5AFFAA, 0xFFDC3C, 0xFF9640, 0xFF5A8C, 0xF0F4FF};
static const char* const ACP_ID[27] = {"Lirik","Genit","Kaget","Ketawa","Cinta","Melongo","Intip","Keren","Bintang","Pusing","Melet","Marah","Nangis","Nyanyi","Cilukba","Joget","Nguap","Makan","Ngopi","Bersin","Hujan","Bola","Mikir","Siul","Busa","Kupu","Pesta"};
static const char* const ACP_EN[27] = {"Look","Wink","Wow","Laugh","Love","Stare","Around","Cool","Stars","Dizzy","Tongue","Angry","Cry","Sing","Peek","Dance","Yawn","Eat","Coffee","Sneeze","Rain","Ball","Think","Whistle","Bubble","Fly","Party"};
static int acpColor = -1, acpBright = 100;

static void acpBroadcast(const char* msg) {
  static WiFiUDP udp;
  IPAddress to[2]; int n = 0;
  if (wifiConnected) to[n++] = WiFi.broadcastIP();
  if (rcApIsUp()) to[n++] = WiFi.softAPBroadcastIP();
  for (int i = 0; i < n; i++)
    if (udp.beginPacket(to[i], 4210)) { udp.write((const uint8_t*)msg, strlen(msg)); udp.endPacket(); }
}
// PETLYRIC_V1: chip "Lirik" di app ini (NVS "acpet"/"ly", bawaan mati)
bool acpLyricOn = false;
int acpLyricShift = 0;   // PETLYRIC_V2: ms, NVS "acpet"/"lys"
bool musPetLyric(char* out, int cap, uint32_t* el, uint32_t* dur);   // musicbt_renphone.ino
static void acpLyricSend(bool mus) {
  static bool loaded = false;
  if (!loaded) { loaded = true; Preferences p; if (p.begin("acpet", true)) { acpLyricOn = p.getBool("ly", false); acpLyricShift = p.getInt("lys", 0); p.end(); } }
  EXT_RAM_BSS_ATTR static char prev[150] = ""; static uint32_t last = 0;
  if (!acpLyricOn || !mus) return;                        // pet menyembunyikan sendiri
  char t[150]; uint32_t el = 0, dur = 0;
  if (!musPetLyric(t, sizeof(t), &el, &dur)) t[0] = 0;
  if (!strcmp(t, prev) && millis() - last < 1000) return;
  strcpy(prev, t); last = millis();
  char b[200];
  snprintf(b, sizeof(b), "ACPET1L %u %u %s", (unsigned)el, (unsigned)dur, t);
  acpBroadcast(b);
}
bool homeMusPlaying(); uint16_t homeMusAccent(uint16_t fallback);
// kabar status tiap 2 detik, langsung kalau musik mulai/berhenti/ganti warna (dipanggil dari rcLoopPoll)
void acPetBeacon() {   // ACPET_MUS_V1
  static uint32_t last = 0;
  static bool lastMus = false; static uint16_t lastCol = 0;
  const bool mus = homeMusPlaying();
  acpLyricSend(mus);   // PETLYRIC_V1
  const uint16_t c = mus ? homeMusAccent(0) : 0;          // 0 = tidak ada sampul
  if (mus == lastMus && c == lastCol && millis() - last < 2000) return;
  if (millis() - last < 250) return;
  last = millis(); lastMus = mus; lastCol = c;
  const uint32_t rgb = ((uint32_t)((c >> 11) * 255 / 31) << 16) | ((uint32_t)(((c >> 5) & 63) * 255 / 63) << 8) | ((c & 31) * 255 / 31);
  char b[128];
  snprintf(b, sizeof(b), "ACPET1 {\"batteryPct\":%d,\"charging\":%d,\"lk\":%d,\"upd\":%d,\"mus\":%d,\"col\":%u}",
           (int)battPercent, battCharging ? 1 : 0, locked ? 1 : 0, otaState() == 2 ? 1 : 0, mus ? 1 : 0, (unsigned)rgb);
  acpBroadcast(b);
}
static void acpCmd(char key, uint32_t v) {
  char b[24];
  snprintf(b, sizeof(b), key == 'c' ? "ACPET1C %c=%06X" : "ACPET1C %c=%u", key, (unsigned)v);
  acpBroadcast(b); acpBroadcast(b);              // UDP bisa hilang: kirim dua kali
}
static void acpSave() {
  Preferences p; if (!p.begin("acpet", false)) return;
  p.putInt("color", acpColor); p.putInt("bright", acpBright); p.end();
}
void acpEnter() {
  Preferences p; if (p.begin("acpet", true)) { acpColor = p.getInt("color", -1); acpBright = p.getInt("bright", 100); p.end(); }
  needRedraw = true;
}
void acpExit() {}

static int acpCols() { return SCR_W > SCR_H ? 6 : 4; }
static void acpButton(LGFX_Sprite& s, int x, int y, int w, int h, const char* label, uint16_t bg, uint16_t fg) {
  s.fillRoundRect(x, y, w, h, 6, bg);
  s.setTextColor(fg); s.setCursor(x + (w - s.textWidth(label)) / 2, y + (h - 8) / 2); s.print(label);
}
void drawAcp(LGFX_Sprite& s) {
  if (!wallpaperBackdrop(s)) iosBackdrop(s);
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  const bool id = uiLang == LANG_ID;
  s.setTextColor((uint16_t)T().text); s.setCursor((SCR_W - s.textWidth("Accretion Pet")) / 2, 30); s.print("Accretion Pet");
  char lyl[16];                                            // PETLYRIC_V2
  if (!acpLyricOn) snprintf(lyl, sizeof(lyl), "%s", id ? "Lirik" : "Lyrics");
  else snprintf(lyl, sizeof(lyl), "Sync %+.1f", acpLyricShift / 1000.0f);
  acpButton(s, SCR_W - 66, 23, 58, 18, lyl, acpLyricOn ? (uint16_t)T().accent : (uint16_t)T().surface2, (uint16_t)T().text);   // PETLYRIC_V1
  const int cw = (SCR_W - 16) / 6;
  for (int i = 0; i < 6; i++) {
    const int cx = 8 + cw * i + cw / 2;
    if ((int)ACP_RGB[i] == acpColor) s.fillCircle(cx, 58, 14, (uint16_t)T().text);
    s.fillCircle(cx, 58, 11, s.color565(ACP_RGB[i] >> 16, (ACP_RGB[i] >> 8) & 255, ACP_RGB[i] & 255));
  }
  const uint16_t bg = (uint16_t)T().surface2, fg = (uint16_t)T().text;
  acpButton(s, 8, 76, 44, 24, "-", bg, fg);
  acpButton(s, SCR_W - 52, 76, 44, 24, "+", bg, fg);
  char t[32]; snprintf(t, sizeof(t), id ? "Kecerahan %d%%" : "Brightness %d%%", acpBright);
  s.setTextColor(fg); s.setCursor((SCR_W - s.textWidth(t)) / 2, 84); s.print(t);
  const int cols = acpCols(), rows = (27 + cols - 1) / cols, bw = (SCR_W - 16) / cols, bh = (SCR_H - 20 - 106) / rows;
  for (int i = 0; i < 27; i++)
    acpButton(s, 8 + (i % cols) * bw + 2, 106 + (i / cols) * bh + 2, bw - 4, bh - 4, id ? ACP_ID[i] : ACP_EN[i], bg, fg);
  drawBack(s); drawToast(s);
}
void acpTouch(int x, int y, bool held, bool isNew) {
  (void)held;
  if (!isNew) return;
  if (isBack(x, y)) { navBack(); return; }
  if (y >= 20 && y < 44 && x >= SCR_W - 70) {             // PETLYRIC_V1
    vibTap();
    // PETLYRIC_V2: mati -> 0 -> -0,2 -> -0,4 -> -0,6 -> +0,2 -> +0,4 -> mati
    static const int SH[6] = {0, -200, -400, -600, 200, 400};
    if (!acpLyricOn) { acpLyricOn = true; acpLyricShift = SH[0]; }
    else {
      int k = 0; while (k < 6 && SH[k] != acpLyricShift) k++;
      if (k >= 5) { acpLyricOn = false; acpLyricShift = 0; } else acpLyricShift = SH[k + 1];
    }
    Preferences p; if (p.begin("acpet", false)) { p.putBool("ly", acpLyricOn); p.putInt("lys", acpLyricShift); p.end(); }
    needRedraw = true;
  } else if (y >= 44 && y < 74) {
    const int i = (x - 8) / ((SCR_W - 16) / 6);
    if (i >= 0 && i < 6) { vibTap(); acpColor = ACP_RGB[i]; acpSave(); acpCmd('c', ACP_RGB[i]); needRedraw = true; }
  } else if (y >= 74 && y < 104) {
    const int d = x < 64 ? -10 : (x > SCR_W - 64 ? 10 : 0);
    if (d) { vibTap(); acpBright = constrain(acpBright + d, 10, 100); acpSave(); acpCmd('b', acpBright); needRedraw = true; }
  } else if (y >= 106) {
    const int cols = acpCols(), rows = (27 + cols - 1) / cols, bw = (SCR_W - 16) / cols, bh = (SCR_H - 20 - 106) / rows;
    const int c = (x - 8) / bw, r = (y - 106) / bh, i = r * cols + c;
    if (c >= 0 && c < cols && r >= 0 && r < rows && i < 27) { vibTap(); acpCmd('p', i + 1); }
  }
}
