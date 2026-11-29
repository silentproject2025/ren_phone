// ============================================================
//  s3_link_test.ino -- ESP32-S3 sebagai SPI SLAVE (tes link ke Luckfox)
//  Sketsa mandiri untuk papan S3 polos (bukan firmware Ren Phone penuh).
//  Pin default = pin link Accretion v3 (CLK 39, MOSI 38, MISO 40, CS 9, HS 8; lihat display_conf.h).
//  Bisa diganti dengan -DSL_PIN_*=<pin>. Di S3 polos semua pin ini bebas dipakai.
//
//  Alur: siapkan frame balasan -> arm transaksi (HS naik) -> master clock 4096 B
//        -> HS turun -> verifikasi frame masuk -> ulangi.
// ============================================================
#include <Arduino.h>
#include "driver/spi_slave.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "splink.h"

#ifndef SL_PIN_CLK
#define SL_PIN_CLK   39      // (bekas SD CLK)
#endif
#ifndef SL_PIN_MOSI
#define SL_PIN_MOSI  38      // master -> slave  (bekas SD CMD)
#endif
#ifndef SL_PIN_MISO
#define SL_PIN_MISO  40      // slave -> master  (bekas SD D0)
#endif
#ifndef SL_PIN_CS
#define SL_PIN_CS    9       // bekas CS XPT2046
#endif
#ifndef SL_PIN_HS
#define SL_PIN_HS    8       // data-ready -> pin GPIO input di Luckfox
#endif
// SPI3 di S3 setahuku tidak punya jalur IOMUX langsung (selalu lewat GPIO matrix),
// jadi batas clock slave lebih rendah daripada SPI2. Mulai 10 MHz dari sisi master.
#define SL_HOST      SPI3_HOST

static uint8_t *txb, *rxb;

static void IRAM_ATTR onSetup(spi_slave_transaction_t*) { gpio_set_level((gpio_num_t)SL_PIN_HS, 1); }
static void IRAM_ATTR onDone (spi_slave_transaction_t*) { gpio_set_level((gpio_num_t)SL_PIN_HS, 0); }

static uint16_t txSeq = 0, lastRx = 0;
static bool     haveRx = false;
static uint32_t cOk = 0, cSof = 0, cLen = 0, cCrc = 0, cGap = 0, cAck = 0, cShort = 0, cErr = 0;
static uint64_t bytesOk = 0;
static uint32_t tPrint = 0;

void setup() {
  Serial.begin(115200);
  delay(500);
  sl_crc_init();
  txb = (uint8_t*)heap_caps_calloc(1, SL_FRAME, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  rxb = (uint8_t*)heap_caps_calloc(1, SL_FRAME, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!txb || !rxb) { Serial.println("[SL] alokasi buffer DMA gagal"); while (1) delay(1000); }

  pinMode(SL_PIN_HS, OUTPUT);
  digitalWrite(SL_PIN_HS, LOW);

  spi_bus_config_t bc;  memset(&bc, 0, sizeof bc);
  bc.mosi_io_num = SL_PIN_MOSI; bc.miso_io_num = SL_PIN_MISO; bc.sclk_io_num = SL_PIN_CLK;
  bc.quadwp_io_num = -1; bc.quadhd_io_num = -1; bc.max_transfer_sz = SL_FRAME;

  spi_slave_interface_config_t sc;  memset(&sc, 0, sizeof sc);
  sc.spics_io_num = SL_PIN_CS; sc.flags = 0; sc.queue_size = 1; sc.mode = 0;
  sc.post_setup_cb = onSetup; sc.post_trans_cb = onDone;

  gpio_set_pull_mode((gpio_num_t)SL_PIN_CLK,  GPIO_PULLDOWN_ONLY);   // mode 0: clock diam di 0
  gpio_set_pull_mode((gpio_num_t)SL_PIN_MOSI, GPIO_PULLUP_ONLY);
  gpio_set_pull_mode((gpio_num_t)SL_PIN_CS,   GPIO_PULLUP_ONLY);

  esp_err_t e = spi_slave_initialize(SL_HOST, &bc, &sc, SPI_DMA_CH_AUTO);
  if (e != ESP_OK) { Serial.printf("[SL] spi_slave_initialize gagal: 0x%x\n", e); while (1) delay(1000); }
  Serial.printf("[SL] slave siap. CLK=%d MOSI=%d MISO=%d CS=%d HS=%d frame=%d B\n",
                SL_PIN_CLK, SL_PIN_MOSI, SL_PIN_MISO, SL_PIN_CS, SL_PIN_HS, SL_FRAME);
  tPrint = millis();
}

void loop() {
  // 1) siapkan frame balasan (dikirim bersamaan dengan frame master berikutnya)
  sl_fill_pattern(txb + SL_HDR, SL_PAYLOAD, txSeq, 'S');
  sl_seal(txb, SL_T_TEST, 0, txSeq, lastRx, SL_PAYLOAD);

  // 2) arm + tunggu master (HS naik di onSetup, turun di onDone)
  spi_slave_transaction_t t;  memset(&t, 0, sizeof t);
  t.length = SL_FRAME * 8; t.tx_buffer = txb; t.rx_buffer = rxb;
  esp_err_t e = spi_slave_transmit(SL_HOST, &t, portMAX_DELAY);
  uint16_t sentSeq = txSeq++;
  if (e != ESP_OK) { cErr++; return; }
  if (t.trans_len < (size_t)SL_FRAME * 8) { cShort++; return; }

  // 3) verifikasi frame dari master
  sl_hdr_t h;
  int r = sl_open(rxb, &h);
  if (r == SL_E_SOF) cSof++;
  else if (r == SL_E_LEN) cLen++;
  else if (r == SL_E_CRC) cCrc++;
  else if (h.type == SL_T_TEST) {
    cOk++; bytesOk += h.len;
    if (haveRx && (uint16_t)(h.seq - lastRx) != 1) cGap++;
    if (sentSeq >= 2 && h.ack != (uint16_t)(sentSeq - 1)) cAck++;   // ack telat satu transaksi
    lastRx = h.seq; haveRx = true;
  }

  // 4) laporan tiap 2 dtk (Serial memakan beberapa ms; sedikit mengganggu ukuran throughput)
  uint32_t now = millis();
  if (now - tPrint >= 2000) {
    Serial.printf("[SL] ok=%lu sof=%lu len=%lu crc=%lu gap=%lu ack=%lu short=%lu err=%lu  payload=%.2f MB\n",
                  (unsigned long)cOk, (unsigned long)cSof, (unsigned long)cLen, (unsigned long)cCrc,
                  (unsigned long)cGap, (unsigned long)cAck, (unsigned long)cShort, (unsigned long)cErr,
                  bytesOk / 1048576.0);
    tPrint = now;
  }
}
