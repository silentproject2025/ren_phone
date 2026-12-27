// Ren Pet: teman meja untuk Accretion Phone. ESP32-C3 / S3 + ILI9341 320x240.
// Pin: SCLK=1 MOSI=7 CS=6 DC=3 RST=4, GPIO0 = lampu latar.
#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_ILI9341.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include "face.h"
#include "net.h"

constexpr int W = 320, H = 240, DC = 3, CS = 6, ROWS = 8, BYTES = W * ROWS * 2;
Adafruit_ILI9341 tft(&SPI, DC, CS, 4);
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

void setup() {
  pinMode(0, OUTPUT); digitalWrite(0, LOW);
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
  Serial0.begin(115200);
#endif
  SPI.begin(1, -1, 7, -1);
  tft.begin(20000000); tft.setRotation(1); tft.fillScreen(0);
  SPI.end();
  spi_bus_config_t bus{};
  bus.mosi_io_num = 7; bus.miso_io_num = -1; bus.sclk_io_num = 1;
  bus.quadwp_io_num = -1; bus.quadhd_io_num = -1; bus.max_transfer_sz = BYTES;
  spi_device_interface_config_t dev{};
  dev.clock_speed_hz = 40000000; dev.spics_io_num = CS; dev.queue_size = 1;
  ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
  ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &lcd));
  pixels = (uint16_t*)heap_caps_malloc(BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!pixels) { Serial.println("Alokasi DMA gagal"); while (true) delay(1000); }
  digitalWrite(0, HIGH);
  if (xTaskCreate(netTask, "renlink", 8192, nullptr, 1, nullptr) != pdPASS) Serial.println("Task jaringan gagal");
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
  if (charging && !wasCharging) plugAt = now; wasCharging = charging;
  Mood m = IDLE;
  if (!(st & 2)) m = SEARCH;
  else if (st & 16) m = ASLEEP;
  else if (charging && now - plugAt < 20000) m = HAPPY;      // senang 20 dtk sesudah dicolok
  else if (!charging && bat >= 0 && bat <= 15) m = TIRED;
  ease(face, target(m, t), dt);
  buildFace(scene, face, m == ASLEEP ? 0 : blinkAt(t), t);
  // baterai kecil di kiri atas
  if (bat >= 0) {
    const uint16_t c = bat <= 15 && !charging ? rgb(255, 80, 60) : charging ? rgb(90, 255, 170) : rgb(110, 120, 140);
    line(scene, 12, 12, 40, 12, 7, rgb(50, 55, 70));
    if (bat > 0) line(scene, 12, 12, 12 + 28 * bat / 100.0f, 12, 5, c);
  }

  for (int y = 0, s = 0; y < H; y += ROWS, s++) {
    uint32_t h = 2166136261u;
    for (int j = 0; j < ROWS; j++) {
      uint16_t* r = pixels + j * W;
      scene.row(y + j, r);
      for (int x = 0; x < W; x++) { h = (h ^ r[x]) * 16777619u; r[x] = __builtin_bswap16(r[x]); }
    }
    if (h == stripHash[s]) continue;                          // strip tak berubah: tak usah dikirim
    stripHash[s] = h;
    const uint8_t cols[] = {0, 0, 1, 63}, rows[] = {0, uint8_t(y), 0, uint8_t(y + ROWS - 1)};
    command(0x2A); send(true, cols, 4); command(0x2B); send(true, rows, 4); command(0x2C); send(true, pixels, BYTES);
  }
}
