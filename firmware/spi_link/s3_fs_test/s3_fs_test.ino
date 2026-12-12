// ============================================================
//  s3_fs_test.ino -- tes RPC file Accretion v3 (S3 = SPI slave + klien file)
//  Pasangan: splfsd di Luckfox. Kirim huruf apa saja di Serial Monitor untuk mengulang.
// ============================================================
#include <Arduino.h>
#include "driver/spi_slave.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "splfs_client.h"

#define PIN_CLK  39
#define PIN_MOSI 38
#define PIN_MISO 40
#define PIN_CS   9
#define PIN_HS   8
#define PIN_ATTN 1       // tinggi = ada permintaan yang menunggu
#define TEST_BYTES (64u * 1024u)

static fs_client_t cli;
static uint8_t chunk[FS_CHUNK];

static void IRAM_ATTR onSetup(spi_slave_transaction_t*) { gpio_set_level((gpio_num_t)PIN_HS, 1); }
static void IRAM_ATTR onDone (spi_slave_transaction_t*) { gpio_set_level((gpio_num_t)PIN_HS, 0); }

static int spiXfer(void*, const uint8_t* tx, uint8_t* rx) {
  static spi_slave_transaction_t t;
  memset(&t, 0, sizeof t);
  t.length = SL_FRAME * 8; t.tx_buffer = tx; t.rx_buffer = rx;
  if (spi_slave_queue_trans(SPI3_HOST, &t, portMAX_DELAY) != ESP_OK) return -1;
  spi_slave_transaction_t* done = nullptr;
  // Transaksi yang sudah di-arm tidak bisa dibatalkan, jadi tunggu sampai Luckfox mengambilnya.
  while (spi_slave_get_trans_result(SPI3_HOST, &done, pdMS_TO_TICKS(3000)) != ESP_OK)
    Serial.println("menunggu splfsd di Luckfox... (daemon jalan? kabel HS/ATTN?)");
  return 0;
}

static int rpc(uint8_t op, const char* path, uint32_t off, uint32_t arg,
               const uint8_t* data, uint16_t dlen, fs_msg_t* r) {
  fs_msg_t q; memset(&q, 0, sizeof q);
  q.op = op; q.off = off; q.arg = arg;
  q.path = (const uint8_t*)path; q.plen = path ? strlen(path) : 0;
  q.data = data; q.dlen = dlen;
  gpio_set_level((gpio_num_t)PIN_ATTN, 1);
  int s = fs_call(&cli, &q, r);
  gpio_set_level((gpio_num_t)PIN_ATTN, 0);
  return s;
}

#define CHECK(x) do { int s_ = (x); if (s_ != FS_OK) { Serial.printf("GAGAL baris %d, status %d\n", __LINE__, s_); return; } } while (0)

static void runTest() {
  fs_msg_t r;
  CHECK(rpc(FS_PING, nullptr, 0, 0, nullptr, 0, &r));
  Serial.printf("PING ok: total %lu KB, kosong %lu KB\n", (unsigned long)r.off, (unsigned long)r.arg);
  if (r.arg < TEST_BYTES / 1024 + 256) { Serial.println("Ruang terlalu sempit untuk tes tulis."); return; }
  CHECK(rpc(FS_MKDIR, "/tes", 0, 0, nullptr, 0, &r));

  uint32_t crcW = 0xFFFFFFFFu, crcR = 0xFFFFFFFFu, t0 = millis();
  for (uint32_t off = 0; off < TEST_BYTES; ) {
    uint16_t n = min((uint32_t)FS_CHUNK, TEST_BYTES - off);
    sl_fill_pattern(chunk, n, (uint16_t)off, 'F');
    crcW = sl_crc_upd(crcW, chunk, n);
    CHECK(rpc(FS_WRITE, "/tes/a.bin", off, off == 0, chunk, n, &r));
    off += n;
  }
  uint32_t tw = millis() - t0; t0 = millis();
  uint32_t got = 0;
  while (got < TEST_BYTES) {
    CHECK(rpc(FS_READ, "/tes/a.bin", got, FS_CHUNK, nullptr, 0, &r));
    if (!r.dlen) break;
    crcR = sl_crc_upd(crcR, r.data, r.dlen);
    got += r.dlen;
  }
  uint32_t tr = millis() - t0;
  Serial.printf("tulis %lu ms, baca %lu ms (%.0f KB/s), CRC %s\n", (unsigned long)tw, (unsigned long)tr,
                got / 1.024f / (tr ? tr : 1), (got == TEST_BYTES && crcR == crcW) ? "COCOK" : "BEDA");

  CHECK(rpc(FS_RENAME, "/tes/a.bin", 0, 0, (const uint8_t*)"/tes/b.bin", 10, &r));
  uint32_t idx = 0;
  do {
    CHECK(rpc(FS_LIST, "/tes", idx, 0, nullptr, 0, &r));
    for (uint16_t i = 0; i + 6 <= r.dlen; i += 6 + r.data[i + 5])
      Serial.printf("  %s %.*s  %lu B\n", r.data[i] ? "[dir]" : "     ", r.data[i + 5], (const char*)r.data + i + 6,
                    (unsigned long)sl_get32(r.data + i + 1));
    idx = r.arg;
  } while (idx != FS_END);
  CHECK(rpc(FS_REMOVE, "/tes/b.bin", 0, 0, nullptr, 0, &r));
  CHECK(rpc(FS_REMOVE, "/tes", 0, 0, nullptr, 0, &r));
  Serial.printf("SELESAI, frame diulang: %lu\n", (unsigned long)cli.retries);
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  sl_crc_init();
  cli.xfer = spiXfer;
  cli.tx = (uint8_t*)heap_caps_calloc(1, SL_FRAME, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  cli.rx = (uint8_t*)heap_caps_calloc(1, SL_FRAME, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  cli.id = (uint16_t)esp_random();
  if (!cli.tx || !cli.rx) { Serial.println("alokasi DMA gagal"); while (1) delay(1000); }

  pinMode(PIN_HS, OUTPUT);   digitalWrite(PIN_HS, LOW);
  pinMode(PIN_ATTN, OUTPUT); digitalWrite(PIN_ATTN, LOW);

  spi_bus_config_t bc;  memset(&bc, 0, sizeof bc);
  bc.mosi_io_num = PIN_MOSI; bc.miso_io_num = PIN_MISO; bc.sclk_io_num = PIN_CLK;
  bc.quadwp_io_num = -1; bc.quadhd_io_num = -1; bc.max_transfer_sz = SL_FRAME;
  spi_slave_interface_config_t sc;  memset(&sc, 0, sizeof sc);
  sc.spics_io_num = PIN_CS; sc.queue_size = 1; sc.mode = 0;
  sc.post_setup_cb = onSetup; sc.post_trans_cb = onDone;
  gpio_set_pull_mode((gpio_num_t)PIN_CLK,  GPIO_PULLDOWN_ONLY);
  gpio_set_pull_mode((gpio_num_t)PIN_MOSI, GPIO_PULLUP_ONLY);
  gpio_set_pull_mode((gpio_num_t)PIN_CS,   GPIO_PULLUP_ONLY);
  if (spi_slave_initialize(SPI3_HOST, &bc, &sc, SPI_DMA_CH_AUTO) != ESP_OK) {
    Serial.println("spi_slave_initialize gagal"); while (1) delay(1000);
  }
  runTest();
}

void loop() {
  if (Serial.available()) { while (Serial.available()) Serial.read(); runTest(); }
  delay(50);
}
