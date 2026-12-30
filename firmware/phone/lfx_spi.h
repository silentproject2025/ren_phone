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
// DOOM_LFX_TOUCHFIX_V1: kunci dengan batas waktu. false = link sedang dipegang task lain (mis. DOOM) -> jangan menggantung loop().
static bool lfxLockMs(uint32_t ms) { return xSemaphoreTakeRecursive(lfxMux, pdMS_TO_TICKS(ms)) == pdTRUE; }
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
  const uint32_t wait = lfxUp ? lfxWaitMs : 40;   // SAFEWRITE_V1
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

// PING_NB_V1: ping berkala di task sendiri; UI cukup baca lfxAlive() (tidak pernah menunggu).
static void lfxWatchTask(void*) {
  for (;;) {
    if (lfxLockMs(0)) { lfxOp(FS_PING, nullptr, 0, 0, nullptr, 0); lfxUnlock(); }   // link sedang dipakai (DOOM dll): lewati
    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}
static bool lfxAlive() { return lfxUp; }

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
  if (ok) xTaskCreatePinnedToCore(lfxWatchTask, "lfxWatch", 4096, nullptr, 1, nullptr, 0);   // PING_NB_V1
  return ok;
}

// LFX_HWMON_V1: statistik Luckfox (balasan FS_SYSINFO). Nilai yang tidak tersedia: cpuPct/tempC10 = -1000, sisanya 0.
struct LfxSysInfo {
  int cpuPct;                  // 0..100, -1000 = belum ada pembanding (panggilan pertama)
  int tempC10;                 // suhu x10 derajat C, -1000 = tanpa sensor
  uint32_t memTotKB, memFreeKB, uptimeS;
  int load100;                 // load 1 menit x100
  uint32_t diskTotKB, diskFreeKB;
};

// Antarmuka yang dipakai firmware lewat `#define SD_MMC lfxSD`.
class LfxFS : public fs::FS {
public:
  LfxFS() : fs::FS(std::make_shared<LfxFSImpl>()) {}
  bool begin(int clk, int mosi, int miso, int cs, int hs, int attn) {
    return lfxHwInit(clk, mosi, miso, cs, hs, attn) && lfxOp(FS_PING, nullptr, 0, 0, nullptr, 0) == FS_OK;
  }
  bool ping() { return lfxCli.xfer && lfxOp(FS_PING, nullptr, 0, 0, nullptr, 0) == FS_OK; }
  // LFX_POWER_V1: minta Luckfox shutdown (balasan OK dikirim dulu, lalu sync + poweroff di sana). true = permintaan diterima.
  bool poweroff() { return lfxCli.xfer && lfxOp(FS_POWEROFF, nullptr, 0, 0, nullptr, 0) == FS_OK; }
  // LFX_HWMON_V1: true bila Luckfox menjawab dan o terisi.
  bool sysinfo(LfxSysInfo* o) {
    if (!o || !lfxCli.xfer) return false;
    uint8_t b[FS_SYSINFO_LEN]; uint16_t n = 0;
    if (lfxOp(FS_SYSINFO, nullptr, 0, 0, nullptr, 0, nullptr, nullptr, b, sizeof b, &n) != FS_OK || n < FS_SYSINFO_LEN) return false;
    auto u = [&](int i) { return sl_get32(b + i * 4); };
    o->cpuPct   = u(0) == FS_SI_NONE ? -1000 : (int)((u(0) + 5) / 10);
    o->tempC10  = u(1) == FS_SI_NONE ? -1000 : (int)((int32_t)u(1) / 100);
    o->memTotKB = u(2) == FS_SI_NONE ? 0 : u(2);
    o->memFreeKB= u(3) == FS_SI_NONE ? 0 : u(3);
    o->uptimeS  = u(4) == FS_SI_NONE ? 0 : u(4);
    o->load100  = u(5) == FS_SI_NONE ? 0 : (int)u(5);
    o->diskTotKB= u(6) == FS_SI_NONE ? 0 : u(6);
    o->diskFreeKB=u(7) == FS_SI_NONE ? 0 : u(7);
    return true;
  }
  // MAPS_STREAM_V1: potongan peta (x,y piksel dunia; w*h*2 <= FS_CHUNK). FS_EBADOP = daemon lama.
  int mapRect(int z, int32_t x, int32_t y, uint16_t w, uint16_t h, uint16_t fill, uint8_t* out) {
    if (!lfxCli.xfer) return FS_ELINK;
    uint8_t d[12]; sl_put32(d, (uint32_t)x); sl_put32(d + 4, (uint32_t)y); sl_put16(d + 8, w); sl_put16(d + 10, h);
    uint16_t n = 0; const size_t need = (size_t)w * h * 2;
    const int s = lfxOp(FS_MAPRECT, "/maps", fill, (uint32_t)z, d, sizeof d, nullptr, nullptr, out, need, &n);
    return s != FS_OK ? s : (n == need ? (int)FS_OK : (int)FS_EIO);
  }
  // LFX_TERM_V1: hasil = status FS_* (0 = OK)
  int termStart(const char* cmd) { return lfxCli.xfer ? lfxOp(FS_EXEC, nullptr, 0, 1, cmd, (uint16_t)strlen(cmd)) : (int)FS_ELINK; }
  int termRead(uint32_t off, uint8_t* out, size_t cap, uint16_t* n, uint32_t* running, uint32_t* code) {
    *n = 0; return lfxCli.xfer ? lfxOp(FS_EXEC, nullptr, off, 0, nullptr, 0, running, code, out, cap, n) : (int)FS_ELINK;
  }
  // USBHID_V1: FS_EBADOP = daemon lama
  int hid(int mouse, const uint8_t* d, uint16_t len) { return lfxCli.xfer ? lfxOp(FS_HID, nullptr, 0, mouse, d, len) : (int)FS_ELINK; }
  void termStop() { if (lfxCli.xfer) lfxOp(FS_EXEC, nullptr, 0, 2, nullptr, 0); }
  // LFX_BENCH_V1: satu uji FS_BENCH (mode = FB_*, param = parameter uji). Hasil = status FS_* (FS_EBADOP bila daemon lama).
  // ra/rb = off/arg balasan; out/n = data balasan (FB_RD). data/dlen = isi yang dikirim (FB_WR).
  int bench(uint32_t mode, uint32_t param, const void* data, uint16_t dlen, uint32_t* ra, uint32_t* rb,
            uint8_t* out = nullptr, size_t cap = 0, uint16_t* n = nullptr) {
    return lfxCli.xfer ? lfxOp(FS_BENCH, nullptr, param, mode, data, dlen, ra, rb, out, cap, n) : (int)FS_ELINK;
  }
  // NYXWW_LFX_V1: kirim 1280 sampel PCM 16 kHz (80 ms) ke wake word di Luckfox. Balasan = skor langkah selesai TERAKHIR
  // (hitungan jalan di Luckfox, bukan ditunggu). pcm = nullptr -> hanya tanya/reset. Kunci hanya ditunggu 6 ms (dipanggil dari loop()).
  // Hasil = status FS_*: FS_ENOENT = nyxww.bin tidak ada di Luckfox, FS_EBADOP = daemon lama, FS_ELINK = link sibuk/putus.
  int wwFeed(const int16_t* pcm, bool reset, float* score, uint32_t* steps) {
    if (!lfxCli.xfer) return FS_ELINK;
    fs_msg_t q, r; memset(&q, 0, sizeof q); memset(&r, 0, sizeof r);
    q.op = FS_WWFEED; q.arg = reset ? 1u : 0u; q.data = (const uint8_t*)pcm; q.dlen = pcm ? 2560 : 0;
    if (!lfxLockMs(6)) return FS_ELINK;
    int s = fs_call(&lfxCli, &q, &r);
    if (s == FS_OK) {
      if (score) *score = (r.off == FS_SI_NONE) ? -1.0f : (float)r.off * 1e-6f;
      if (steps) *steps = r.arg;
    }
    lfxUnlock();
    return s;
  }
  uint32_t linkRetries() { return lfxCli.retries; }
  void end() {}
  uint64_t totalBytes() { uint32_t t = 0, f = 0; lfxOp(FS_PING, nullptr, 0, 0, nullptr, 0, &t, &f); return (uint64_t)t * 1024; }
  uint64_t usedBytes()  { uint32_t t = 0, f = 0; lfxOp(FS_PING, nullptr, 0, 0, nullptr, 0, &t, &f); return (uint64_t)(t - f) * 1024; }
};
static LfxFS lfxSD;
