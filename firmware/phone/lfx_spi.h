#pragma once
// ============================================================
//  lfx_spi.h -- transport SPI slave (SPI3) + objek lfxSD untuk Accretion v3
// ============================================================
#include "driver/spi_slave.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "splfs_client.h"   // fs_client_t harus dikenal sebelum lfxCli

static fs_client_t lfxCli;
static SemaphoreHandle_t lfxMux = nullptr;
static void lfxLock()   { xSemaphoreTakeRecursive(lfxMux, portMAX_DELAY); }
static void lfxUnlock() { xSemaphoreGiveRecursive(lfxMux); }
#include "lfx_fs.h"

static int lfxPinHs = -1, lfxPinAttn = -1;
static bool lfxUp = false;          // transaksi terakhir diambil Luckfox
static bool lfxArmed = false;       // masih ada transaksi menunggu di driver
static uint8_t *lfxDtx = nullptr, *lfxDrx = nullptr;

static void IRAM_ATTR lfxOnSetup(spi_slave_transaction_t*) { gpio_set_level((gpio_num_t)lfxPinHs, 1); }
static void IRAM_ATTR lfxOnDone (spi_slave_transaction_t*) { gpio_set_level((gpio_num_t)lfxPinHs, 0); }

static bool lfxReap(uint32_t ms) {
  spi_slave_transaction_t* done = nullptr;
  if (spi_slave_get_trans_result(SPI3_HOST, &done, pdMS_TO_TICKS(ms)) != ESP_OK) return false;
  lfxArmed = false;
  return true;
}

// Tidak pernah menunggu selamanya: kalau Luckfox mati, gagal cepat dan HP tetap responsif.
static int lfxXfer(void*, const uint8_t* tx, uint8_t* rx) {
  static spi_slave_transaction_t t;
  const uint32_t wait = lfxUp ? 1000 : 40;
  if (lfxPinAttn >= 0) gpio_set_level((gpio_num_t)lfxPinAttn, 1);
  int res = -1;
  if (!lfxArmed || lfxReap(wait)) {                // buang transaksi basi dulu
    memcpy(lfxDtx, tx, SL_FRAME);
    memset(&t, 0, sizeof t);
    t.length = SL_FRAME * 8; t.tx_buffer = lfxDtx; t.rx_buffer = lfxDrx;
    if (spi_slave_queue_trans(SPI3_HOST, &t, 0) == ESP_OK) {
      lfxArmed = true;
      if (lfxReap(wait)) { memcpy(rx, lfxDrx, SL_FRAME); res = 0; }
    }
  }
  if (lfxPinAttn >= 0) gpio_set_level((gpio_num_t)lfxPinAttn, 0);
  lfxUp = res == 0;
  return res;
}

static bool lfxHwInit(int clk, int mosi, int miso, int cs, int hs, int attn) {
  static bool ok = false;
  if (ok) return true;
  if (!lfxMux) lfxMux = xSemaphoreCreateRecursiveMutex();
  if (!lfxDtx) lfxDtx = (uint8_t*)heap_caps_calloc(1, SL_FRAME, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!lfxDrx) lfxDrx = (uint8_t*)heap_caps_calloc(1, SL_FRAME, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!lfxCli.tx) lfxCli.tx = (uint8_t*)ps_malloc(SL_FRAME);
  if (!lfxCli.rx) lfxCli.rx = (uint8_t*)ps_malloc(SL_FRAME);
  if (!lfxMux || !lfxDtx || !lfxDrx || !lfxCli.tx || !lfxCli.rx) return false;
  lfxCli.xfer = lfxXfer; lfxCli.id = (uint16_t)esp_random();
  lfxPinHs = hs; lfxPinAttn = attn;
  pinMode(hs, OUTPUT); digitalWrite(hs, LOW);
  if (attn >= 0) { pinMode(attn, OUTPUT); digitalWrite(attn, LOW); }
  spi_bus_config_t bc; memset(&bc, 0, sizeof bc);
  bc.mosi_io_num = mosi; bc.miso_io_num = miso; bc.sclk_io_num = clk;
  bc.quadwp_io_num = -1; bc.quadhd_io_num = -1; bc.max_transfer_sz = SL_FRAME;
  spi_slave_interface_config_t sc; memset(&sc, 0, sizeof sc);
  sc.spics_io_num = cs; sc.queue_size = 1; sc.mode = 0;
  sc.post_setup_cb = lfxOnSetup; sc.post_trans_cb = lfxOnDone;
  gpio_set_pull_mode((gpio_num_t)clk,  GPIO_PULLDOWN_ONLY);
  gpio_set_pull_mode((gpio_num_t)mosi, GPIO_PULLUP_ONLY);
  gpio_set_pull_mode((gpio_num_t)cs,   GPIO_PULLUP_ONLY);
  ok = spi_slave_initialize(SPI3_HOST, &bc, &sc, SPI_DMA_CH_AUTO) == ESP_OK;
  return ok;
}

// Antarmuka yang dipakai firmware lewat `#define SD_MMC lfxSD`.
class LfxFS : public fs::FS {
public:
  LfxFS() : fs::FS(std::make_shared<LfxFSImpl>()) {}
  bool begin(int clk, int mosi, int miso, int cs, int hs, int attn) {
    return lfxHwInit(clk, mosi, miso, cs, hs, attn) && lfxOp(FS_PING, nullptr, 0, 0, nullptr, 0) == FS_OK;
  }
  bool ping() { return lfxCli.xfer && lfxOp(FS_PING, nullptr, 0, 0, nullptr, 0) == FS_OK; }
  void end() {}
  uint64_t totalBytes() { uint32_t t = 0, f = 0; lfxOp(FS_PING, nullptr, 0, 0, nullptr, 0, &t, &f); return (uint64_t)t * 1024; }
  uint64_t usedBytes()  { uint32_t t = 0, f = 0; lfxOp(FS_PING, nullptr, 0, 0, nullptr, 0, &t, &f); return (uint64_t)(t - f) * 1024; }
};
static LfxFS lfxSD;
