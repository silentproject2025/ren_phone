// Accretion Pet: teman meja untuk Accretion Phone. ESP32-C3 / S3 + ILI9341 320x240.
// Pin: SCLK=1 MOSI=7 CS=6 DC=3 RST=4, GPIO0 = lampu latar.
#include <Arduino.h>
#include <SPI.h>
#if CONFIG_IDF_TARGET_ESP32C6
#include <Adafruit_ST7789.h>   // PET_C6_V1: Waveshare ESP32-C6-LCD-1.3
#else
#include <Adafruit_ILI9341.h>
#endif
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include "face.h"
#include "net.h"
#include "lyric.h"   // PETLYRIC_V1

#if CONFIG_IDF_TARGET_ESP32C6
constexpr int SCLK = 7, MOSI_PIN = 6, DC = 15, CS = 14, RST = 21, BL = 22;
#else
constexpr int SCLK = 1, MOSI_PIN = 7, DC = 3, CS = 6, RST = 4, BL = 0;
#endif
constexpr int W = PW, H = 240, ROWS = 8, BYTES = W * ROWS * 2;
#if CONFIG_IDF_TARGET_ESP32C6
Adafruit_ST7789 tft(&SPI, CS, DC, RST);
#else
Adafruit_ILI9341 tft(&SPI, DC, CS, RST);
#endif
static spi_device_handle_t lcd;
static uint16_t* pixels;
static Scene scene;
static uint32_t stripHash[H / ROWS];

static void send(bool data, const void* buf, size_t bytes) {
  digitalWrite(DC, data);
  spi_transaction_t tr{};
  tr.length = bytes * 8;
  if (bytes <= 4) { tr.flags = SPI_TRANS_USE_TXDATA; memcpy(tr.tx_data, buf, bytes); }
  else tr.tx_buffer = buf;
  ESP_ERROR_CHECK(spi_device_transmit(lcd, &tr));
}
static void command(uint8_t c) { send(false, &c, 1); }

// IP ditulis gaya angka digital
static void drawIp(Scene& s, uint32_t ip) {
  static const uint8_t SEG[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
  static const float R[7][4] = {{0, 0, 9, 2}, {7, 0, 2, 9}, {7, 7, 2, 9}, {0, 14, 9, 2}, {0, 7, 2, 9}, {0, 0, 2, 9}, {0, 7, 9, 2}};
  char t[16]; snprintf(t, sizeof t, "%u.%u.%u.%u", unsigned(ip & 255), unsigned((ip >> 8) & 255), unsigned((ip >> 16) & 255), unsigned(ip >> 24));
  float w = 0; for (char* c = t; *c; c++) w += *c == '.' ? 6 : 13;
  float x = (W - w) / 2; const float y = 214; const uint16_t col = rgb(150, 160, 180);
  auto box = [&](float bx, float by, float bw, float bh) { float px[4] = {bx, bx + bw, bx + bw, bx}, py[4] = {by, by, by + bh, by + bh}; s.add(px, py, 4, col); };
  for (char* c = t; *c; c++) {
    if (*c == '.') { box(x, y + 13, 3, 3); x += 6; continue; }
    for (int k = 0; k < 7; k++) if (SEG[*c - '0'] >> k & 1) box(x + R[k][0], y + R[k][1], R[k][2], R[k][3]);
    x += 13;
  }
}

void setup() {
  pinMode(BL, OUTPUT); digitalWrite(BL, LOW);
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
  Serial0.begin(115200);
#endif
  SPI.begin(SCLK, -1, MOSI_PIN, -1);
#if CONFIG_IDF_TARGET_ESP32C6
  tft.init(240, 240); tft.setSPISpeed(20000000); tft.setRotation(2); tft.fillScreen(0);   // rotasi 2 = MADCTL 0, tanpa offset
#else
  tft.begin(20000000); tft.setRotation(1); tft.fillScreen(0);
#endif
  SPI.end();
  spi_bus_config_t bus{};
  bus.mosi_io_num = MOSI_PIN; bus.miso_io_num = -1; bus.sclk_io_num = SCLK;
  bus.quadwp_io_num = -1; bus.quadhd_io_num = -1; bus.max_transfer_sz = BYTES;
  spi_device_interface_config_t dev{};
  dev.clock_speed_hz = 40000000; dev.spics_io_num = CS; dev.queue_size = 1;
  ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
  ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &lcd));
  pixels = (uint16_t*)heap_caps_malloc(BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!pixels) { Serial.println("Alokasi DMA gagal"); while (true) delay(1000); }
  analogWrite(BL, 255);
  if (xTaskCreate(netTask, "renlink", 12288, nullptr, 1, nullptr) != pdPASS) Serial.println("Task jaringan gagal");
}

void loop() {
  static uint32_t last = 0, plugAt = 0; static bool wasCharging = false;
  static Face face = target(IDLE, 0);
  const uint32_t now = millis();
  if (now - last < 33) { delay(1); return; }
  const float dt = last ? fminf((now - last) / 1000.0f, 0.1f) : 0.033f, t = now / 1000.0f;
  last = now;

  const unsigned st = renStatus.load();
  const int bat = int(st >> 8) - 1; const bool charging = st & 8;
  static uint32_t playAt = 0; static int playing = -1, bright = 100;
  if (charging && !wasCharging) plugAt = now;
  if (!charging && wasCharging && (st & 2)) { playing = 40; playAt = now; }   // charger dicabut: kaget
  wasCharging = charging;
  const int req = playReq.exchange(-1); if (req >= 0) { playing = req; playAt = now; }
  if (playing >= 0 && now - playAt > 3000) playing = -1;
  gMask = cfgMask.load(); gColor = cfgColor.load(); gMusColor = renMusColor.load(); gSec = cfgSec.load();
  gPlay = playing; gPlayK = (now - playAt) / 1000.0f;
  if (bright != cfgBright.load()) { bright = cfgBright.load(); analogWrite(BL, bright * 255 / 100); }
  Mood m = IDLE;
  const int prog = renProg.load();
  static float shown = 0;
  if (prog >= 0) m = UPDATING;
  else if (!(st & 2)) m = SEARCH;
  else if (charging && now - plugAt < 20000) m = HAPPY;      // senang 20 dtk sesudah dicolok
  else if (st & 64) m = MUSIC;                              // tetap joget walau HP terkunci
  else if (st & 16) m = ASLEEP;
  else if (!charging && bat >= 0 && bat <= 15) m = TIRED;
  if (playing >= 0 && m != UPDATING) m = IDLE;             // tombol mainkan menang atas suasana lain
  Face want = target(m, t);
  if (m == IDLE && playing < 0 && (st & 32)) lookUpdate(want, t);          // mata bolak-balik: user <-> tanda update
  if (m == UPDATING) watchProgress(want, shown, t);
  ease(face, want, dt);
  buildFace(scene, face, m == ASLEEP ? 0 : blinkAt(t), t);
  static uint32_t seenIp = 0, ipAt = 0;
  const uint32_t ip = renIp.load();
  if (ip != seenIp) { seenIp = ip; ipAt = now; }
  if (prog >= 0) { shown += (prog - shown) * fminf(1.0f, dt * 6); updateBar(scene, shown, t); }
  else if (ip && now - ipAt < 15000) { shown = 0; drawIp(scene, ip); }      // IP tampil 15 dtk tiap baru tersambung
  // baterai kecil di kiri atas
  if (bat >= 0) {
    const uint16_t c = bat <= 15 && !charging ? rgb(255, 80, 60) : charging ? rgb(90, 255, 170) : rgb(110, 120, 140);
    line(scene, 12, 12, 40, 12, 7, rgb(50, 55, 70));
    if (bat > 0) line(scene, 12, 12, 12 + 28 * bat / 100.0f, 12, 5, c);
  }

  if (st & 32) updateBadge(scene, t);
  // PETLYRIC_V1: lirik hanya saat joget; disembunyikan kalau IP / progress update sedang tampil
  static LyricView ly; static uint32_t lySeen = 0, lyEl = 0, lyDur = 0, lyAt = 0;
  char lyNew[sizeof(lyRx)]; bool lyChanged = false;
  portENTER_CRITICAL(&lyMux);
  if (lyRxSeq != lySeen) { lySeen = lyRxSeq; memcpy(lyNew, lyRx, sizeof(lyNew)); lyChanged = true; }
  lyEl = lyRxEl; lyDur = lyRxDur; lyAt = lyRxAt;
  portEXIT_CRITICAL(&lyMux);
  if (lyChanged) lyLayout(ly, lyNew, W - 16);
  const uint32_t lyAge = millis() - lyAt;
  const bool lyOn = m == MUSIC && lyAt && lyAge < 3000 && prog < 0 && !(ip && now - ipAt < 15000);
  const float lyAtPos = lyOn ? lyPos(ly, lyEl + lyAge, lyDur) : 0;
  const uint16_t lyLit = rgb(face.r, face.g, face.b), lyDim = rgb(125, 130, 150);
  for (int y = 0, s = 0; y < H; y += ROWS, s++) {
    uint32_t h = 2166136261u;
    for (int j = 0; j < ROWS; j++) {
      uint16_t* r = pixels + j * W;
      scene.row(y + j, r);
      if (lyOn) lyRow(ly, y + j, r, W, H, lyAtPos, lyLit, lyDim);   // PETLYRIC_V1
      for (int x = 0; x < W; x++) { h = (h ^ r[x]) * 16777619u; r[x] = __builtin_bswap16(r[x]); }
    }
    if (h == stripHash[s]) continue;                          // strip tak berubah: tak usah dikirim
    stripHash[s] = h;
    const uint8_t cols[] = {0, 0, uint8_t((W - 1) >> 8), uint8_t((W - 1) & 255)}, rows[] = {0, uint8_t(y), 0, uint8_t(y + ROWS - 1)};
    command(0x2A); send(true, cols, 4); command(0x2B); send(true, rows, 4); command(0x2C); send(true, pixels, BYTES);
  }
}
