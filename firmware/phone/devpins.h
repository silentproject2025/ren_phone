#pragma once
// =====================================================================
// devpins.h -- DEVPINS_V1: pin yang bisa diubah dari app "Opsi Developer" (devopt_renphone.ino)
// =====================================================================
// Sebelumnya semua pin tertulis permanen (macro RP_* di display_conf.h + #define di phone.ino), jadi ganti pin
// = edit kode + build ulang. Sekarang tiap pin punya nilai AKTIF di rpPinV[] yang dibaca saat boot dari NVS;
// nilai bawaan tetap macro compile-time (papan tidak berubah kalau tidak ada yang diubah).
//
// KESELAMATAN (salah pin layar/sentuh = layar mati, tidak bisa dibenahi lewat layar itu sendiri):
//   "Terapkan" tidak langsung permanen. Konfigurasi baru disimpan sebagai PERCOBAAN ("new") lalu HP restart.
//     boot pertama dgn "new"   -> dipakai sbg percobaan (try=1). App minta konfirmasi "Simpan permanen".
//     konfirmasi               -> "new" jadi "cur" (permanen), try=0.
//     TIDAK dikonfirmasi lalu boot lagi (mati-nyalakan / crash / bootloop) -> "new" dibuang, kembali ke "cur".
//   Jadi selama layar bermasalah cukup cabut daya sekali, konfigurasi lama kembali sendiri.
//
// File ini hanya berisi logika murni (bisa dites di PC: tests/devpins) + glue penyimpanan di bawah #ifdef ARDUINO.
// DEVPINS_FFAT_V1: disimpan di FFat (/devpins.kv, flash internal), bukan NVS & bukan SD (pin SD sendiri harus sudah
// diketahui sebelum SD bisa dibaca, dan HP tanpa SD tetap jalan).
// =====================================================================
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "display_conf.h"

// ---- nilai bawaan yang tidak ada di display_conf.h ----
#ifndef RP_BATT_ADC_PIN
#define DP_D_BATT_ADC   (-1)           // build tanpa pembagi tegangan baterai (ILI9341 / ST7796 biasa)
#else
#define DP_D_BATT_ADC   RP_BATT_ADC_PIN
#endif
#ifndef RP_BATT_DIV
#define RP_BATT_DIV     2.0f           // pembagi 10k x 10k
#endif
#ifndef RP_BATT_CAL_V
#define RP_BATT_CAL_V   0.032f         // koreksi titik ukur multimeter (3.61 V vs 3.58 V)
#endif
#ifndef PAD_NTC_PIN
#define DP_D_NTC        (-1)
#else
#define DP_D_NTC        PAD_NTC_PIN
#endif
#ifndef RP_TOUCH_RST
#define RP_TOUCH_RST    (-1)
#endif
#ifndef RP_TOUCH_SDA
#define RP_TOUCH_SDA    6
#define RP_TOUCH_SCL    7
#endif
// AETHER_I2S_PINS_V1: Aether Board (SD lewat SPI, jadi GPIO 38/39/40 bebas) -> BCLK 38, DIN 39, LRC 40.
// Board lain tidak berubah. Semua nilai tetap bisa ditimpa lewat -DAUDIO_I2S_...
#ifndef AUDIO_I2S_BCLK
  #if defined(RP_BOARD_AETHER)
  #define AUDIO_I2S_BCLK 38
  #else
  #define AUDIO_I2S_BCLK 16
  #endif
#endif
#ifndef AUDIO_I2S_LRC
  #if defined(RP_BOARD_AETHER)
  #define AUDIO_I2S_LRC  40
  #else
  #define AUDIO_I2S_LRC  17
  #endif
#endif
#ifndef AUDIO_I2S_DOUT
  #if defined(RP_BOARD_AETHER)
  #define AUDIO_I2S_DOUT 39
  #elif defined(RP_DISPLAY_ST7796)
  #define AUDIO_I2S_DOUT 15
  #else
  #define AUDIO_I2S_DOUT 8
  #endif
#endif
#ifndef RP_PIN_SD_CS
#define RP_PIN_SD_CS    (-1)           // build SDMMC: tidak dipakai
#endif

// ES3C35P_V1: pin yang dulu tertulis langsung di DP_LIST dijadikan macro (nilai bawaan LAMA tidak berubah);
// profil RP_BOARD_ES3C35P (display_conf.h) menimpanya.
#ifndef RP_PIN_SD_CLK
#define RP_PIN_SD_CLK   39
#define RP_PIN_SD_CMD   38
#define RP_PIN_SD_D0    40
#endif
#ifndef RP_PIN_NPX
#define RP_PIN_NPX      48
#endif
#ifndef RP_PIN_VIB
#define RP_PIN_VIB      18
#endif
#ifndef RP_PIN_MIC_SCK
#define RP_PIN_MIC_SCK  47
#define RP_PIN_MIC_WS   46
#define RP_PIN_MIC_SD   45
#endif
#ifndef RP_PIN_UART_RX
#define RP_PIN_UART_RX  42
#define RP_PIN_UART_TX  41
#endif

// ---- ketersediaan pin di build ini (0/1) ----
#if RP_SD_SPI
  #define DPA_SD_SPI 1
  #define DPA_SD_MMC 0
#elif RP_SD_REMOTE            // Accretion v3: SD ada di Luckfox, pin SD S3 tidak ada
  #define DPA_SD_SPI 0
  #define DPA_SD_MMC 0
#else
  #define DPA_SD_SPI 0
  #define DPA_SD_MMC 1
#endif
#if RP_TOUCH_CAPACITIVE
  #define DPA_TCH_I2C 1
  #define DPA_TCH_XPT 0
#else
  #define DPA_TCH_I2C 0
  #define DPA_TCH_XPT 1
#endif

// ---- flags ----
#define DPF_OPT   1    // boleh -1 (tidak dipakai)
#define DPF_ADC   2    // pin analog: sebaiknya ADC1 (GPIO 1..10) supaya aman bersama WiFi
#define DPF_SPK   (RP_SPK_OPTIONAL ? DPF_OPT : 0)   // V3R1_V1: speaker boleh -1 di rev1
#define DPF_LOCK  4    // DEVPINS_V3: disembunyikan dari Opsi Developer (layar & sentuh; tidak bisa diubah dari layar, tetap ikut cek bentrok)

// X(ID, nama tampil, grup, bawaan, tersedia, flags). Urutan = urutan di layar; pin satu grup harus berurutan.
#define DP_LIST(X) \
  X(SCLK,     "SCLK",             "Layar (SPI)",            RP_PIN_SCLK,    1,           DPF_LOCK)       \
  X(MOSI,     "MOSI",             "Layar (SPI)",            RP_PIN_MOSI,    1,           DPF_LOCK)       \
  X(MISO,     "MISO",             "Layar (SPI)",            RP_PIN_MISO,    1,           DPF_LOCK)       \
  X(TFT_CS,   "CS layar",         "Layar (SPI)",            RP_PIN_TFT_CS,  1,           DPF_LOCK)       \
  X(TFT_DC,   "DC layar",         "Layar (SPI)",            RP_PIN_TFT_DC,  1,           DPF_LOCK)       \
  X(TFT_RST,  "Reset layar",      "Layar (SPI)",            RP_PIN_TFT_RST, 1,           DPF_OPT | DPF_LOCK) \
  X(TFT_BL,   "Lampu latar",      "Layar (SPI)",            RP_PIN_TFT_BL,  1,           DPF_OPT | DPF_LOCK) \
  X(SD_CS,    "CS kartu SD",      "Kartu SD",               RP_PIN_SD_CS,   DPA_SD_SPI,  0)       \
  X(SD_CLK,   "SD CLK",           "Kartu SD",               RP_PIN_SD_CLK,             DPA_SD_MMC,  0)       \
  X(SD_CMD,   "SD CMD",           "Kartu SD",               RP_PIN_SD_CMD,             DPA_SD_MMC,  0)       \
  X(SD_D0,    "SD D0",            "Kartu SD",               RP_PIN_SD_D0,             DPA_SD_MMC,  0)       \
  X(TCH_SDA,  "Sentuh SDA",       "Sentuh",                 RP_TOUCH_SDA,   DPA_TCH_I2C, DPF_LOCK)       \
  X(TCH_SCL,  "Sentuh SCL",       "Sentuh",                 RP_TOUCH_SCL,   DPA_TCH_I2C, DPF_LOCK)       \
  X(TCH_RST,  "Sentuh RST",       "Sentuh",                 RP_TOUCH_RST,   DPA_TCH_I2C, DPF_OPT | DPF_LOCK) \
  X(XPT_SCLK, "XPT2046 SCLK",     "Sentuh",                 6,              DPA_TCH_XPT, DPF_LOCK)       \
  X(XPT_MOSI, "XPT2046 MOSI",     "Sentuh",                 5,              DPA_TCH_XPT, DPF_LOCK)       \
  X(XPT_MISO, "XPT2046 MISO",     "Sentuh",                 4,              DPA_TCH_XPT, DPF_LOCK)       \
  X(XPT_CS,   "XPT2046 CS",       "Sentuh",                 9,              DPA_TCH_XPT, DPF_LOCK)       \
  X(SENS_SDA, "Sensor SDA",       "Bus sensor (IMU / INA219)", RP_SENS_SDA, 1,       0)       \
  X(SENS_SCL, "Sensor SCL",       "Bus sensor (IMU / INA219)", RP_SENS_SCL, 1,       0)       \
  X(BATT_ADC, "ADC baterai",      "Sensor analog (ADC)",    DP_D_BATT_ADC,  1,           DPF_OPT | DPF_ADC) \
  X(NTC,      "ADC suhu NTC",     "Sensor analog (ADC)",    DP_D_NTC,       1,           DPF_OPT | DPF_ADC) \
  X(VIB,      "Motor getar",      "Keluaran",               RP_PIN_VIB,             1,           DPF_OPT) \
  X(NPX,      "Neopixel",         "Keluaran",               RP_PIN_NPX,             1,           DPF_OPT) \
  X(MIC_SCK,  "Mic SCK",          "Mikrofon (I2S)",         RP_PIN_MIC_SCK,             1,           0)       \
  X(MIC_WS,   "Mic WS",           "Mikrofon (I2S)",         RP_PIN_MIC_WS,             1,           0)       \
  X(MIC_SD,   "Mic SD",           "Mikrofon (I2S)",         RP_PIN_MIC_SD,             1,           0)       \
  X(I2S_BCLK, "Speaker BCLK",     "Speaker (I2S)",          AUDIO_I2S_BCLK, 1,           DPF_SPK)       \
  X(I2S_LRC,  "Speaker LRC",      "Speaker (I2S)",          AUDIO_I2S_LRC,  1,           DPF_SPK)       \
  X(I2S_DOUT, "Speaker DOUT",     "Speaker (I2S)",          AUDIO_I2S_DOUT, 1,           DPF_SPK)       \
  X(UART_RX,  "ESP32-CAM RX",     "ESP32-CAM (UART)",       RP_PIN_UART_RX,             1,           0)       \
  X(UART_TX,  "ESP32-CAM TX",     "ESP32-CAM (UART)",       RP_PIN_UART_TX,             1,           0)       \
  X(LFX_CLK,  "Luckfox CLK",      "Luckfox (SPI link)",     RP_LFX_PIN_CLK, RP_LFX_LINK, DPF_OPT | DPF_LOCK) \
  X(LFX_MOSI, "Luckfox MOSI",     "Luckfox (SPI link)",     RP_LFX_PIN_MOSI,RP_LFX_LINK, DPF_OPT | DPF_LOCK) \
  X(LFX_MISO, "Luckfox MISO",     "Luckfox (SPI link)",     RP_LFX_PIN_MISO,RP_LFX_LINK, DPF_OPT | DPF_LOCK) \
  X(LFX_CS,   "Luckfox CS",       "Luckfox (SPI link)",     RP_LFX_PIN_CS,  RP_LFX_LINK, DPF_OPT | DPF_LOCK) \
  X(LFX_HS,   "Luckfox HS",       "Luckfox (SPI link)",     RP_LFX_PIN_HS,  RP_LFX_LINK, DPF_OPT | DPF_LOCK) \
  X(LFX_AUX,  "Luckfox AUX",      "Luckfox (SPI link)",     RP_LFX_PIN_AUX, RP_LFX_LINK, DPF_OPT | DPF_LOCK)

#define DP_X_ENUM(id, nm, grp, def, av, fl) DP_##id,
enum DpId { DP_LIST(DP_X_ENUM) DP_COUNT };

struct DpDef { const char* name; const char* group; int8_t def; uint8_t avail; uint8_t flags; };
#define DP_X_DEF(id, nm, grp, def, av, fl) { nm, grp, (int8_t)(def), (uint8_t)(av), (uint8_t)(fl) },
static const DpDef DP_DEFS[DP_COUNT] = { DP_LIST(DP_X_DEF) };

#define DP_X_VAL(id, nm, grp, def, av, fl) (int8_t)(def),
static int8_t rpPinV[DP_COUNT] = { DP_LIST(DP_X_VAL) };      // nilai AKTIF (dibaca semua kode lewat sini)

#define DP_UNSET   127      // di blob = "pakai bawaan"
#define DP_MAXN    48

// kalibrasi pembagi/ofset ADC baterai (bisa diubah live dari app; disimpan terpisah, tanpa restart)
static float devBattDiv = RP_BATT_DIV;
static float devBattCal = RP_BATT_CAL_V;

// ---- IMU_SEL_V1: jenis sensor gerak (accel+gyro) di bus sensor ----
// Bukan pin, jadi tidak ikut blob "cur/new" & tidak perlu restart: dipilih di Opsi Developer > Sensor, disimpan di NVS
// "devpins"/"imu", dan dipakai langsung oleh mpuInit(). Bawaan: Aether Board = LSM6DS3, board lain = MPU6050.
// Bisa ditimpa saat build: -DRP_IMU_DEFAULT=0 (MPU6050) atau =1 (LSM6DS3).
#define DP_IMU_MPU6050  0
#define DP_IMU_LSM6DS3  1
#define DP_IMU_COUNT    2
#ifndef RP_IMU_DEFAULT
  #if defined(RP_BOARD_AETHER)
  #define RP_IMU_DEFAULT DP_IMU_LSM6DS3
  #else
  #define RP_IMU_DEFAULT DP_IMU_MPU6050
  #endif
#endif
static uint8_t devImuType = (uint8_t)RP_IMU_DEFAULT;
static inline bool dpImuValid(int v) { return v >= 0 && v < DP_IMU_COUNT; }
static inline const char* dpImuName(int t) { return t == DP_IMU_LSM6DS3 ? "LSM6DS3" : "MPU6050"; }
static inline int dpImuStep(int cur, int dir) {              // pilihan berikutnya (membungkus)
  int v = (dpImuValid(cur) ? cur : (int)RP_IMU_DEFAULT) + ((dir >= 0) ? 1 : -1);
  if (v >= DP_IMU_COUNT) v = 0;
  if (v < 0) v = DP_IMU_COUNT - 1;
  return v;
}

// status boot: 0 = normal, 1 = percobaan pin baru aktif (menunggu konfirmasi), 2 = percobaan sebelumnya dibatalkan otomatis
static uint8_t rpPinBootState = 0;

// ---------------------------------------------------------------------
// aturan pin ESP32-S3
// ---------------------------------------------------------------------
static inline bool dpGpioExists(int g) { return (g >= 0 && g <= 21) || (g >= 38 && g <= 48); }   // 22-25 tak ada, 26-32 flash, 33-37 PSRAM oktal
static inline bool dpIsAdc1(int g)     { return g >= 1 && g <= 10; }
static inline uint8_t dpWarnKind(int g) {                    // 0 aman, 1 strapping, 2 USB
  if (g == 0 || g == 3 || g == 45 || g == 46) return 1;
  if (g == 19 || g == 20) return 2;
  return 0;
}
static inline bool dpValueOk(int id, int v) {
  if (v == -1) return (DP_DEFS[id].flags & DPF_OPT) != 0;
  return dpGpioExists(v);
}
// langkah berikutnya (dir = +1 / -1) dengan melompati GPIO yang tidak ada; -1 hanya untuk pin opsional; membungkus.
static inline int dpStep(int id, int cur, int dir) {
  const bool opt = (DP_DEFS[id].flags & DPF_OPT) != 0;
  int lo = opt ? -1 : 0, hi = 48;
  int v = cur;
  for (int n = 0; n < 64; n++) {
    v += (dir >= 0) ? 1 : -1;
    if (v > hi) v = lo;
    if (v < lo) v = hi;
    if (dpValueOk(id, v)) return v;
  }
  return cur;
}
// pin lain (yang tersedia di build ini) yang memakai GPIO sama; hanya dilaporkan kalau salah satunya BEDA dari bawaan
static inline int dpConflict(const int8_t* val, int id) {
  if (val[id] < 0 || !DP_DEFS[id].avail) return -1;
  for (int o = 0; o < DP_COUNT; o++) {
    if (o == id || !DP_DEFS[o].avail || val[o] != val[id]) continue;
    if (val[id] != DP_DEFS[id].def || val[o] != DP_DEFS[o].def) return o;
  }
  return -1;
}
static inline int dpChangedCount(const int8_t* val) {
  int n = 0;
  for (int i = 0; i < DP_COUNT; i++) if (DP_DEFS[i].avail && val[i] != DP_DEFS[i].def) n++;
  return n;
}
static inline int dpErrorCount(const int8_t* val) {          // nilai tak valid (tidak ada di chip) atau bentrok
  int n = 0;
  for (int i = 0; i < DP_COUNT; i++) {
    if (!DP_DEFS[i].avail) continue;
    if (!dpValueOk(i, val[i]) || dpConflict(val, i) >= 0) n++;
  }
  return n;
}

// ---------------------------------------------------------------------
// blob (nilai yang DIGANTI saja; DP_UNSET = bawaan) + checksum
// ---------------------------------------------------------------------
#define DP_MAGIC 0x44503156u        // "DP1V"
struct DpBlob { uint32_t magic; uint8_t n; uint8_t pad[3]; int8_t ov[DP_MAXN]; uint32_t crc; };

static inline uint32_t dpCrc(const DpBlob& b) {
  const uint8_t* p = (const uint8_t*)&b; uint32_t h = 2166136261u;
  for (size_t i = 0; i < offsetof(DpBlob, crc); i++) { h ^= p[i]; h *= 16777619u; }
  return h;
}
static inline void dpEncode(const int8_t* eff, DpBlob& b) {  // nilai aktif -> blob (sama dgn bawaan = DP_UNSET)
  memset(&b, 0, sizeof(b));
  b.magic = DP_MAGIC; b.n = DP_COUNT;
  for (int i = 0; i < DP_MAXN; i++) b.ov[i] = DP_UNSET;
  for (int i = 0; i < DP_COUNT; i++) b.ov[i] = (eff[i] == DP_DEFS[i].def) ? (int8_t)DP_UNSET : eff[i];
  b.crc = dpCrc(b);
}
static inline bool dpDecode(const DpBlob& b, int8_t* eff) {  // false kalau blob rusak; eff diisi bawaan lalu ditimpa override yg valid
  if (b.magic != DP_MAGIC || b.n > DP_MAXN || b.crc != dpCrc(b)) return false;
  for (int i = 0; i < DP_COUNT; i++) {
    int8_t v = (i < b.n) ? b.ov[i] : (int8_t)DP_UNSET;
    eff[i] = (v == DP_UNSET || !DP_DEFS[i].avail || !dpValueOk(i, v)) ? DP_DEFS[i].def : v;   // nilai aneh -> bawaan (jangan sampai brick)
  }
  return true;
}

// ---------------------------------------------------------------------
// keputusan boot
// ---------------------------------------------------------------------
struct DpBootPlan { bool useNew; bool discardNew; bool useCur; uint8_t newTries; };
static inline DpBootPlan dpBootPlan(bool hasCur, bool hasNew, uint8_t tries) {
  DpBootPlan p; p.useNew = false; p.discardNew = false; p.useCur = hasCur; p.newTries = 0;
  if (hasNew) {
    if (tries == 0) { p.useNew = true; p.useCur = false; p.newTries = 1; }   // boot percobaan pertama
    else            { p.discardNew = true; }                                  // percobaan sebelumnya tak dikonfirmasi -> batalkan
  }
  return p;
}

// ---------------------------------------------------------------------
// glue NVS (hanya di firmware)
// ---------------------------------------------------------------------
#if defined(ARDUINO)
#include <FFat.h>
// ---------------------------------------------------------------------
// DEVPINS_FFAT_V1: penyimpanan di FFat (/devpins.kv), BUKAN NVS. API-nya sama bentuknya dgn nvs_* (prefix dpkv_)
// supaya logika di bawah tidak berubah. Seluruh isi (<=8 kunci) dimuat ke RAM saat dpkv_open(), ditulis ulang
// ke berkas saat dpkv_commit() (tulis ke .tmp lalu rename = tahan mati listrik). Berkas rusak/crc salah = dianggap kosong
// (pin kembali ke bawaan, tidak brick). FFat.begin(true) aman dipanggil dua kali (kalau sudah ter-mount cuma balikin true).
// ---------------------------------------------------------------------
#define DPKV_FILE "/devpins.kv"
#define DPKV_TMP  "/devpins.tmp"
#define DPKV_MAX  8
#define DPKV_VMAX 64
#define DPKV_MAGIC 0x564B4431u   // "1DKV"
#define DPKV_OK 0
#define DPKV_NOT_FOUND 0x1102
#define DPKV_FAIL 0x1
#define DPKV_READWRITE 1
typedef int dpkv_handle_t;
struct DpKvEnt { char k[8]; uint8_t used; uint8_t len; uint8_t v[DPKV_VMAX]; };
struct DpKvFile { uint32_t magic; DpKvEnt e[DPKV_MAX]; uint32_t crc; };
static_assert(sizeof(DpBlob) <= DPKV_VMAX, "DpBlob terlalu besar untuk DPKV_VMAX");
static DpKvFile g_dpkv EXT_RAM_BSS_ATTR;   // PSRAM_MOVE_V2
static bool g_dpkvMounted = false;

static uint32_t dpkvCrc(const DpKvFile& f) {
  const uint8_t* p = (const uint8_t*)&f; uint32_t h = 2166136261u;
  for (size_t i = 0; i < offsetof(DpKvFile, crc); i++) { h ^= p[i]; h *= 16777619u; }
  return h;
}
static int dpkvFind(const char* k) {
  for (int i = 0; i < DPKV_MAX; i++) if (g_dpkv.e[i].used && strncmp(g_dpkv.e[i].k, k, sizeof(g_dpkv.e[i].k)) == 0) return i;
  return -1;
}
static DpKvEnt* dpkvSlot(const char* k) {
  int i = dpkvFind(k);
  if (i < 0) { for (int j = 0; j < DPKV_MAX; j++) if (!g_dpkv.e[j].used) { i = j; break; } }
  if (i < 0) return nullptr;
  DpKvEnt* e = &g_dpkv.e[i];
  if (!e->used) { memset(e, 0, sizeof(*e)); strncpy(e->k, k, sizeof(e->k) - 1); e->used = 1; }
  return e;
}
static int dpkv_open(const char*, int, dpkv_handle_t* h) {
  *h = 1;
  memset(&g_dpkv, 0, sizeof(g_dpkv));
  if (!g_dpkvMounted) g_dpkvMounted = FFat.begin(true);
  if (!g_dpkvMounted) return DPKV_FAIL;
  File f = FFat.open(DPKV_FILE, FILE_READ);
  if (f) {
    DpKvFile tmp; memset(&tmp, 0, sizeof(tmp));
    bool ok = (f.size() == (int)sizeof(tmp)) && (f.read((uint8_t*)&tmp, sizeof(tmp)) == (int)sizeof(tmp))
              && tmp.magic == DPKV_MAGIC && tmp.crc == dpkvCrc(tmp);
    f.close();
    if (ok) g_dpkv = tmp;
  }
  return DPKV_OK;
}
static void dpkv_close(dpkv_handle_t) {}
static int dpkv_commit(dpkv_handle_t) {
  if (!g_dpkvMounted) return DPKV_FAIL;
  g_dpkv.magic = DPKV_MAGIC; g_dpkv.crc = dpkvCrc(g_dpkv);
  File w = FFat.open(DPKV_TMP, FILE_WRITE);
  if (!w) return DPKV_FAIL;
  size_t n = w.write((const uint8_t*)&g_dpkv, sizeof(g_dpkv));
  w.close();
  if (n != sizeof(g_dpkv)) { FFat.remove(DPKV_TMP); return DPKV_FAIL; }
  FFat.remove(DPKV_FILE);
  return FFat.rename(DPKV_TMP, DPKV_FILE) ? DPKV_OK : DPKV_FAIL;
}
static int dpkv_set_blob(dpkv_handle_t, const char* k, const void* v, size_t n) {
  if (n > DPKV_VMAX) return DPKV_FAIL;
  DpKvEnt* e = dpkvSlot(k); if (!e) return DPKV_FAIL;
  e->len = (uint8_t)n; memcpy(e->v, v, n); return DPKV_OK;
}
static int dpkv_get_blob(dpkv_handle_t, const char* k, void* v, size_t* n) {
  int i = dpkvFind(k); if (i < 0) return DPKV_NOT_FOUND;
  const DpKvEnt& e = g_dpkv.e[i];
  if (v) memcpy(v, e.v, e.len < *n ? e.len : *n);
  *n = e.len; return DPKV_OK;
}
static int dpkv_set_u8(dpkv_handle_t h, const char* k, uint8_t v) { return dpkv_set_blob(h, k, &v, 1); }
static int dpkv_get_u8(dpkv_handle_t h, const char* k, uint8_t* v) { size_t n = 1; return dpkv_get_blob(h, k, v, &n); }
static int dpkv_set_u32(dpkv_handle_t h, const char* k, uint32_t v) { return dpkv_set_blob(h, k, &v, 4); }
static int dpkv_get_u32(dpkv_handle_t h, const char* k, uint32_t* v) { size_t n = 4; return dpkv_get_blob(h, k, v, &n); }
static int dpkv_erase_key(dpkv_handle_t, const char* k) {
  int i = dpkvFind(k); if (i < 0) return DPKV_NOT_FOUND;
  memset(&g_dpkv.e[i], 0, sizeof(g_dpkv.e[i])); return DPKV_OK;
}
static bool dpNvsGetBlob(dpkv_handle_t h, const char* key, DpBlob& b) {
  size_t len = sizeof(DpBlob);
  if (dpkv_get_blob(h, key, &b, &len) != DPKV_OK || len != sizeof(DpBlob)) return false;
  int8_t tmp[DP_COUNT];
  return dpDecode(b, tmp);                                   // sekaligus cek magic/crc
}
static void dpNvsPutF(dpkv_handle_t h, const char* key, float f) { uint32_t u; memcpy(&u, &f, 4); dpkv_set_u32(h, key, u); }
static bool dpNvsGetF(dpkv_handle_t h, const char* key, float& f) { uint32_t u; if (dpkv_get_u32(h, key, &u) != DPKV_OK) return false; memcpy(&f, &u, 4); return true; }

// Dipanggil PALING AWAL di setup() (sebelum SdPrefs / display.init / initSD).
static void devpinsBoot() {
  dpkv_handle_t h;
  if (dpkv_open("devpins", DPKV_READWRITE, &h) != DPKV_OK) return;
  DpBlob cur, nw; uint8_t tries = 0;
  bool hasCur = dpNvsGetBlob(h, "cur", cur), hasNew = dpNvsGetBlob(h, "new", nw);
  dpkv_get_u8(h, "try", &tries);
  DpBootPlan pl = dpBootPlan(hasCur, hasNew, tries);
  if (pl.discardNew) { dpkv_erase_key(h, "new"); dpkv_set_u8(h, "try", 0); dpkv_commit(h); rpPinBootState = 2; }
  if (pl.useNew)     { dpkv_set_u8(h, "try", 1); dpkv_commit(h); }   // tulis DULU sebelum dipakai: kalau crash, boot berikut membatalkan
  if (pl.useNew)      { if (dpDecode(nw, rpPinV))  rpPinBootState = 1; }
  else if (pl.useCur) { dpDecode(cur, rpPinV); }
  float f;
  if (dpNvsGetF(h, "div", f) && f > 0.1f && f < 20.0f)  devBattDiv = f;
  if (dpNvsGetF(h, "cal", f) && f > -2.0f && f < 2.0f)  devBattCal = f;
  uint8_t imu = 0xFF;
  if (dpkv_get_u8(h, "imu", &imu) == DPKV_OK && dpImuValid(imu)) devImuType = imu;   // IMU_SEL_V1
  dpkv_close(h);
}
// simpan konfigurasi BARU sebagai percobaan (belum permanen). Setelah ini HP harus restart.
static bool devpinsSaveTrial(const int8_t* eff) {
  dpkv_handle_t h; if (dpkv_open("devpins", DPKV_READWRITE, &h) != DPKV_OK) return false;
  DpBlob b; dpEncode(eff, b);
  bool ok = dpkv_set_blob(h, "new", &b, sizeof(b)) == DPKV_OK && dpkv_set_u8(h, "try", 0) == DPKV_OK && dpkv_commit(h) == DPKV_OK;
  dpkv_close(h); return ok;
}
// konfirmasi: nilai aktif (yang sedang dicoba) jadi permanen
static bool devpinsCommit() {
  dpkv_handle_t h; if (dpkv_open("devpins", DPKV_READWRITE, &h) != DPKV_OK) return false;
  DpBlob b; dpEncode(rpPinV, b);
  bool ok = dpkv_set_blob(h, "cur", &b, sizeof(b)) == DPKV_OK;
  dpkv_erase_key(h, "new"); dpkv_set_u8(h, "try", 0);
  ok = ok && dpkv_commit(h) == DPKV_OK;
  dpkv_close(h); if (ok) rpPinBootState = 0; return ok;
}
// batalkan percobaan (dipakai tombol "Batalkan & restart")
static void devpinsDiscardTrial() {
  dpkv_handle_t h; if (dpkv_open("devpins", DPKV_READWRITE, &h) != DPKV_OK) return;
  dpkv_erase_key(h, "new"); dpkv_set_u8(h, "try", 0); dpkv_commit(h); dpkv_close(h);
}
// kembali ke bawaan papan (hapus semua override pin + kalibrasi ADC)
static void devpinsEraseAll() {
  dpkv_handle_t h; if (dpkv_open("devpins", DPKV_READWRITE, &h) != DPKV_OK) return;
  dpkv_erase_key(h, "cur"); dpkv_erase_key(h, "new"); dpkv_erase_key(h, "div"); dpkv_erase_key(h, "cal"); dpkv_erase_key(h, "imu");
  dpkv_set_u8(h, "try", 0); dpkv_commit(h); dpkv_close(h);
}
// IMU_SEL_V1: simpan jenis sensor gerak. Sama dengan bawaan board -> kunci dihapus (ikut bawaan build berikutnya).
static bool devpinsSaveImu() {
  dpkv_handle_t h; if (dpkv_open("devpins", DPKV_READWRITE, &h) != DPKV_OK) return false;
  int e = (devImuType == (uint8_t)RP_IMU_DEFAULT) ? dpkv_erase_key(h, "imu") : dpkv_set_u8(h, "imu", devImuType);
  if (e == DPKV_NOT_FOUND) e = DPKV_OK;
  bool ok = (e == DPKV_OK) && dpkv_commit(h) == DPKV_OK;
  dpkv_close(h); return ok;
}
static void devpinsSaveBattCal() {
  dpkv_handle_t h; if (dpkv_open("devpins", DPKV_READWRITE, &h) != DPKV_OK) return;
  dpNvsPutF(h, "div", devBattDiv); dpNvsPutF(h, "cal", devBattCal); dpkv_commit(h); dpkv_close(h);
}
#endif
