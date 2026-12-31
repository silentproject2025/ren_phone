// =====================================================================
//  musicbt_renphone.ino -- app "Musik" (Ren Phone, ESP32-S3)
//
//  S3 = MASTER. ESP32-CAM (firmware cam_bt_coprocessor) = co-prosesor
//  Bluetooth A2DP. Alur: SD S3 -> UART 921600 -> CAM (decode MP3) -> TWS.
//
//  Kabel:  S3 GPIO41 (TX) -> CAM GPIO13 (RX)
//          S3 GPIO42 (RX) <- CAM GPIO14 (TX)
//          GND -- GND
//
//  Pola sama dgn app NES/DOOM: file .ino terpisah, patch kecil di phone.ino
//  (lihat apply_musik_patch.py). JANGAN pakai tipe buatan sendiri di
//  signature fungsi (prototype otomatis arduino-cli disisipkan sebelum
//  tipe di file ini dikenal).
//
//  Musik tetap jalan walau pindah app (task terpisah). Task pakai stack
//  PSRAM -> TIDAK BOLEH nulis NVS dari task; simpan prefs lewat
//  musicLoopPoll() (konteks loop utama).
//  BELUM PERNAH di-compile di environment (gak ada toolchain ESP32).
// =====================================================================
#include "rplink.h"
#include "ryne_engine.h"
#include <new>
#include <Preferences.h>
#include <vector>
#include <algorithm>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <esp_heap_caps.h>
#include <math.h>
#include "musspk.h"   // pemutar lokal: SD -> Helix -> I2S -> MAX98357A (output "SPK")
#include "musjam.h"   // JAM_UI_V1: lagu online Jamendo (cari + stream lewat spkPlayUrl)
#include "lrc_core.h" // LYRICS_V1: parser LRC + klien LRCLIB (lirik tersinkron)

#define MUS_UART_RX     rpPinV[DP_UART_RX]   // DEVPINS_V1: bawaan 42 / 41 (devpins.h)
#define MUS_UART_TX     rpPinV[DP_UART_TX]
#define MUS_DIR         "/music"
#define MUS_MAX_TRACKS  1000        // MUS_BIGLIST_V1: dulu 200; daftar di heap/PSRAM, bukan stack
#define MUS_VOL_STEP    8
#define MUS_SCAN_MAX    12
#define MUS_CREDIT_MIN  (24*1024)   // sisa ruang CAM minimal sebelum kirim lagi (margin in-flight)

struct MusReq { uint8_t t; int32_t a; char s[40]; };

// ---- state task/link ----
static bool          musStarted = false;

// tombol earbuds utk telepon: play/pause = angkat, next/prev = tolak (saat panggilan masuk)
#ifndef RP_AVRCP_CALL_KEYS
#define RP_AVRCP_CALL_KEYS   1     // 0 = tombol earbuds hanya utk musik (perilaku lama)
#endif
#ifndef RP_AVRCP_CALL_HANGUP
#define RP_AVRCP_CALL_HANGUP 0     // 1 = play/pause juga MENUTUP panggilan yang sedang aktif
#endif
static TaskHandle_t  musTaskHandle = nullptr;
static StackType_t*  musTaskStack = nullptr;
static StaticTask_t*  musTaskTCB = nullptr;
static QueueHandle_t musQ = nullptr;
static SemaphoreHandle_t musMtx = nullptr;
static uint8_t*      musBlk = nullptr;     // buffer baca SD 4KB (PSRAM)
static File          musFile;

// ---- dari CAM ----
static volatile bool     musCamAlive = false;
static volatile uint32_t musLastStatusMs = 0;
static volatile bool     musBtConn = false;
static volatile bool     musBtOn = true;      // saklar BT dari Control Center (NVS "music"/"bton")
static bool              musBtOnLoaded = false;
static volatile uint32_t musPlayedMs = 0;
static volatile bool     musEnded = false;
static volatile bool     musHello = false;
static volatile uint32_t musCredit = 0, musSentSince = 0;
static volatile uint32_t musRxBytes = 0, musRxFrames = 0, musRxErr = 0;   // diagnosa link CAM -> S3
// ---- link cepat utk audio AVI (lihat musFastEnsure / musFastTick) ----
// Baud link S3<->CAM naik ke MUS_FAST_BAUD selama video AVI diputar (kabel cuma terpakai ~17% di 921600, tapi burst 4 KB
// menahan musTask 45 ms; di 2 Mbaud jadi 21 ms -> pause/seek/volume lebih cepat sampai ke CAM). Selalu ada jalan mundur ke 921600.
#ifndef MUS_FAST_BAUD
#define MUS_FAST_BAUD     2000000   // 0 = nonaktif (audio AVI tetap di RP_BAUD)
#endif
#define MUS_FAST_ERR_MAX  4         // frame rusak di CAM dlm 10 dtk -> turun ke RP_BAUD
static volatile bool     musFastOn = false;      // sesi AVI minta link cepat (diset musExtFastLink)
static bool              musFastFailed = false;  // ditolak/tdk stabil -> jangan dicoba lagi (reset kalau CAM restart)
static volatile uint32_t musCamRxErr = 0;        // status v4: frame RX rusak di sisi CAM (u16 melingkar)
static volatile bool     musCamRxErrOk = false;
static uint32_t          musFastErr0 = 0, musFastErrAt = 0;
static volatile uint32_t musRingKb = 0;                  // ukuran ring MP3 di CAM (KB), dari status v3 (0 = CAM versi lama)
static volatile uint32_t musCamHeapKb = 0, musCamBlkKb = 0;   // RAM internal CAM: bebas & blok kontigu terbesar
static char              musRstMsg[40] EXT_RAM_BSS_ATTR = {0};            // alasan restart CAM terakhir (crash/brownout/watchdog)
static volatile uint32_t musRstAt = 0;
static volatile bool     musCamDecErr = false;           // CAM melapor decoder mati (memori)
static volatile uint8_t  musCamSeq = 0;                  // seq track yg sedang ditangani CAM (status byte 12)

// ---- jalur audio EKSTERNAL (pemutar AVI di avi_renphone.ino) ----
// Pemutar AVI mengisi ring ini dgn byte MP3 hasil demux; musTask yg mengirim ke CAM
// (hanya SATU pengirim ke UART -> frame tidak saling menyela). Ring 128KB = pangkat 2.
#define MUS_EXT_RING    (128*1024)
static uint8_t*          musExtRing = nullptr;           // PSRAM
static volatile uint32_t musExtHead = 0, musExtTail = 0; // counter monoton; head = tulis (player), tail = baca (musTask)
static volatile bool     musExt = false;                 // true = yg diputar bukan playlist, tapi stream dari AVI
static volatile bool     musExtReady = false;            // musTask sudah RP_BEGIN utk sesi ini
static volatile bool     musExtFinish = false;           // player sudah selesai nulis -> kirim RP_FINISH setelah ring kosong
static volatile bool     musExtFinSent = false;
static volatile bool     musExtEndedFlag = false;        // CAM melapor audio habis diputar

// ---- BT_NET_V1: lagu online (Jamendo) lewat TWS ----
// Task download (mbTaskFn, di bawah) mengisi ring musExtRing di atas; musTask mengirimnya ke CAM (jalur yg sama dgn AVI).
static volatile bool     musNetBt  = false;             // sesi online sekarang memakai jalur BT (ring -> CAM)
static volatile bool     mbReady   = false;             // ring sudah di-reset utk sesi ini -> musTask boleh mulai memompa
static volatile bool     mbFailF   = false;             // download gagal sebelum ada byte (musTask menampilkan toast)
static volatile bool     mbIdle    = true;              // task download tidak memegang koneksi
static volatile bool     mbUrlOk   = false;             // mbUrl valid (ditulis penuh)
static volatile uint32_t mbCmdSeq  = 0;                 // naik tiap start/stop dari musTask
static char              mbUrl[256] EXT_RAM_BSS_ATTR = {0};
static TaskHandle_t      mbTaskH   = nullptr;
static StaticTask_t*      mbTCB = nullptr;
static StackType_t*      mbStack   = nullptr;
static bool musNetBtStart(const char* url);             // definisi di bagian API audio eksternal
static int musRingPull(uint8_t* d, size_t n) {          // VID_AUDIO_V1: dipanggil spkTask
  uint32_t avail = musExtHead - musExtTail;
  if (n > avail) n = avail;
  for (size_t i = 0; i < n; i++) d[i] = musExtRing[(musExtTail + i) & (MUS_EXT_RING - 1)];
  __sync_synchronize();
  musExtTail += n;
  return (int)n;
}
static void musNetBtHalt(bool wait) {
  musNetBt = false; mbReady = false; mbUrlOk = false;
  if (!mbTaskH) return;
  __sync_synchronize();
  mbCmdSeq++;
  if (wait) {                                           // dipanggil dari thread UI (musExtBegin): tunggu koneksi lepas, lalu beri musTask waktu menuntaskan iterasi pompa
    uint32_t t0 = millis();
    while (!mbIdle && millis() - t0 < 600) delay(5);
    delay(15);
  }
}

// ---- milik S3 ----
static std::vector<String> musList;
static volatile int  musCur = 0;
static volatile bool musLoaded = false;      // ada lagu yg lagi di-stream/diputar
static volatile bool musPaused = false;
static volatile int  musVol = 80;
static volatile int  musRepeat = 0;          // 0 mati, 1 semua, 2 satu
static volatile int  musShufMode = 0;       // 0 mati, 1 acak, 2 AI (RYNE v2)
static volatile bool musOutSpk = false;     // true = output ke speaker MAX98357A (bukan Bluetooth/CAM); disimpan di NVS "spk"
// MUS_SPECTRUM_V1: spektrum dari CAM (mode BT). Puncak sejak digambar terakhir, supaya transien 40 ms tidak terlewat.
#define MUS_NB 32
static volatile uint8_t  musBandPk[MUS_NB];
static volatile uint32_t musBandAt = 0;                       // millis() status berspektrum terakhir (0 = CAM lama / belum ada)
static volatile float    musLoudNow = 0.f, musBrightNow = 0.f; // cadangan utk CAM lama: energi & kecerahan 0..1
static volatile uint32_t musLoudAt = 0;

// ---- RYNE v2 (engine di ryne_engine.h) ----
static RyneEngine*   ryne = nullptr;        // dialokasi di PSRAM, hanya disentuh task musik
static int           musEngineCur = -1;     // lagu yg sedang "dibukukan" engine
static int           musHist[16] EXT_RAM_BSS_ATTR;
static int           musHistN = 0;
static volatile int  musVibeIdx = 6, musVibePct = 0;
static volatile bool musLiked = false;
static volatile bool musRyneDirty = false;
static uint32_t      musRyneSaveMs = 0, musTickMs = 0;
static volatile uint32_t musUiTouch = 0;
static uint32_t      musUiTouchSeen = 0;
static int           musLastVolSeen = -1;
static volatile uint32_t musDurMs = 0;
static volatile uint32_t musKbps = 0, musSr = 0;
static volatile bool musStreaming = false, musFileDone = false;
static volatile bool musResumeOnBt = false;
static uint8_t       musSeq = 0;
static volatile bool musWavMode = false;     // true = yg sedang diputar adalah memo WAV (bukan playlist)
// VOICEAI_V1: WAV di RAM (suara AI) -> CAM -> TWS, lewat jalur streaming yg sama dgn memo WAV.
// Pend = titipan dari task lain (diambil musTask); Buf = yg sedang dikirim. Dibebaskan di musCloseFile().
static uint8_t*  musRamBuf  = nullptr;  static volatile uint32_t musRamLen = 0; static uint32_t musRamPos = 0;
static uint8_t*  musRamPend = nullptr;  static uint32_t musRamPendLen = 0;
// AI_STREAM_V1: buffer RAM yang MASIH DIISI pemanggil selama diputar (satu sesi CAM utk seluruh jawaban AI, tanpa jeda antar potongan).
// musRamOpen = true -> masih ada data datang; habis baca sementara = menunggu, BUKAN selesai.
static volatile bool musRamOpen = false;  static uint32_t musRamCap = 0;
static bool      musRamPendOpen = false;  static uint32_t musRamPendCap = 0;
static SemaphoreHandle_t musRamMtx = nullptr;   // melindungi musRamBuf antara task pengisi (suara AI) dan musTask (yang membebaskan)
// ---- JAM_UI_V1: lagu online (Jamendo) ----
static volatile bool musNetMode = false;     // true = yg diputar berasal dari daftar Jamendo (jamTracks), bukan playlist SD
static volatile int  musNetCur  = -1;        // indeks di daftar Jamendo
static char          musNetTitle[64] EXT_RAM_BSS_ATTR = "";
static char          musNetArtist[40] EXT_RAM_BSS_ATTR = "";
static char          musNetUrl[JAM_URL_LEN] EXT_RAM_BSS_ATTR = "";   // MUS_PLST_V2: salinan lagu online yg sedang diputar (indeks musNetCur bisa basi kalau daftar dicari ulang)
static char          musNetImg[JAM_IMG_LEN] EXT_RAM_BSS_ATTR = "";
static int           musNetDurSec = 0;
static String        musJamQuery;            // target keyboard (kotak cari)
static int           musJamTop  = 0;         // baris pertama yg tampak
static int           musJamTag  = 0;         // chip aktif (0 Hits, 1 Pop, 2 Rock, 3 Lofi, 4 Jazz); -1 = hasil cari teks
static bool          musJamOpened = false;   // pengambilan awal sudah dicoba

static char          musScanName[MUS_SCAN_MAX][40] EXT_RAM_BSS_ATTR;
static int8_t        musScanRssi[MUS_SCAN_MAX];
static volatile int  musScanCount = 0;
static volatile bool musScanning = false;
static volatile bool musConnecting = false;
static volatile uint32_t musConnectStart = 0;

static char          musMsg[48] EXT_RAM_BSS_ATTR;
static volatile bool musMsgPending = false;
static volatile bool musPrefsDirty = false;
static volatile uint32_t musPrefsMs = 0;

// ---- UI ----
static int musPage = 0;       // 0 pemutar, 1 daftar, 2 cari TWS
static int musListTop = 0;

// ---- WINAMP_SKIN_V1: keadaan skin "Amp" (gaya Winamp klasik). musSkin: 1 = Amp (bawaan), 0 = pemutar lama ----
static int      musSkin = 2;                // WINAMP_MODERN_V1: 1 Amp Klasik, 2 Amp Modern (bawaan), 0 pemutar lama
static int      musSkinLast = 2;            // WINAMP_MODERN_V1: skin Amp terakhir (untuk chip "Amp")
static int      musWaPress = 0;             // tombol Amp yang sedang ditekan: 1 prev, 2 play, 3 pause, 4 stop, 5 next, 6 eject, 7 SHUF, 8 REP, 9 BT, 10 RY, 11 SK
static float    musWaPx = 0.f;              // posisi gulir playlist (piksel dari atas)
static float    musWaVel = 0.f;             // px/ms
static bool     musWaGlide = false;
static uint32_t musWaGlideT = 0;
static int      musWaLastCur = -2;          // lagu aktif terakhir yang sudah dipusatkan di playlist
static bool     musWaRemain = false;        // waktu: false = berjalan, true = sisa (ketuk angka)
static float    musWaEq[24], musWaPk[24];
static uint32_t musWaAnimT = 0;
static void musWaMove(int x, int y);                         // musPtrMode 7 (tekan playlist), 8 (geser playlist), 9 (geser volume)
static void musWaUp(int mode, int pr, uint32_t now);
static void musWaGlideTick(uint32_t now);

// =====================================================================
//  UTIL
// =====================================================================
// =====================================================================
//  MUS_UX_V1 -- keadaan sentuh baru untuk app Musik (geser daftar, ketuk saat lepas, geser di pemutar)
// =====================================================================
static int      musPtrMode = 0;               // 0 diam | 1 ditekan (calon ketuk) | 2 menghentikan glide | 3 menggeser daftar | 5 pemutar: calon ketuk | 6 pemutar: menggeser kiri/kanan
static int      musPtrX0 = 0, musPtrY0 = 0, musPtrLastY = 0, musPtrDx = 0;
static uint32_t musPtrT0 = 0, musPtrMoveT = 0;
static float    musPtrVel = 0.f;              // px/ms (daftar)
static bool     musLsGlide = false;           // daftar meluncur setelah jari diangkat
static uint32_t musLsGlideT = 0;
static int      musLsFrac = 0;                // 0..29: piksel baris pertama yang sudah tergeser keluar di atas
static int      musPressRow = -1;             // baris daftar yang sedang ditekan (disorot)
static int      musPressCtl = 0;              // tombol pemutar yang sedang ditekan: 1 play, 2 prev, 3 next, 4 acak, 5 ulang
static void musLsGlideTick(uint32_t now);     // definisi di blok halaman Online

static void musToast(const char* m) {
  strncpy(musMsg, m, sizeof(musMsg) - 1);
  musMsg[sizeof(musMsg) - 1] = 0;
  musMsgPending = true;
}

static void musPost(uint8_t t, int32_t a, const char* s) {
  if (!musQ) return;
  MusReq r; memset(&r, 0, sizeof(r));
  r.t = t; r.a = a;
  if (s) { strncpy(r.s, s, sizeof(r.s) - 1); }
  xQueueSend(musQ, &r, 0);
}

static int musListCount() {
  int n = 0;
  if (musMtx && xSemaphoreTake(musMtx, pdMS_TO_TICKS(15)) == pdTRUE) {
    n = (int)musList.size();
    xSemaphoreGive(musMtx);
  }
  return n;
}

static void musGetTitle(char* out, int cap, int idx) {
  out[0] = 0;
  if (!musMtx || xSemaphoreTake(musMtx, pdMS_TO_TICKS(15)) != pdTRUE) {
    strncpy(out, "...", cap - 1); out[cap - 1] = 0; return;
  }
  if (idx >= 0 && idx < (int)musList.size()) {
    const String& p = musList[idx];
    int sl = p.lastIndexOf('/');
    String nm = (sl >= 0) ? p.substring(sl + 1) : p;
    int dot = nm.lastIndexOf('.');
    if (dot > 0) nm = nm.substring(0, dot);
    strncpy(out, nm.c_str(), cap - 1); out[cap - 1] = 0;
  } else {
    strncpy(out, RPTR("Pilih lagu di Daftar"), cap - 1); out[cap - 1] = 0;
  }
  xSemaphoreGive(musMtx);
}

static void musFmtTime(char* out, uint32_t ms) {
  uint32_t s = ms / 1000;
  snprintf(out, 12, "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

// =====================================================================
//  RYNE glue (task musik)
// =====================================================================
static uint32_t musKey(const String& path) {          // FNV-1a nama file (huruf kecil)
  int sl = path.lastIndexOf('/');
  String b = (sl >= 0) ? path.substring(sl + 1) : path;
  b.toLowerCase();
  uint32_t h = 2166136261u;
  for (int i = 0; i < (int)b.length(); i++) { h ^= (uint8_t)b[i]; h *= 16777619u; }
  return h;
}

static int musHourNow() {
  time_t t = time(nullptr);
  if (t < 1700000000) return -1;                      // jam belum disinkron
  struct tm tmv;
  localtime_r(&t, &tmv);
  return tmv.tm_hour;
}

static void musRyneLoad() {
  File f = SD_MMC.open("/ryne2.bin", FILE_READ);
  if (!f) return;
  size_t sz = f.size();
  if (sz > 0 && sz <= RyneEngine::maxSerial()) {
    uint8_t* buf = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buf) {
      if (f.read(buf, sz) == (int)sz) ryne->deserialize(buf, sz);
      free(buf);
    }
  }
  f.close();
}

static void musRyneSave() {
  if (!ryne) return;
  size_t cap = RyneEngine::maxSerial();
  uint8_t* buf = (uint8_t*)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) return;
  size_t sz = ryne->serialize(buf, cap);
  if (sz) {
    File f = SD_MMC.open("/ryne2.tmp", FILE_WRITE);
    if (f) {
      size_t w = f.write(buf, sz);
      f.close();
      if (w == sz) { if (!SD_MMC.rename("/ryne2.tmp", "/ryne2.bin")) { SD_MMC.remove("/ryne2.bin"); SD_MMC.rename("/ryne2.tmp", "/ryne2.bin"); } }   // SAFEWRITE_V1
      else SD_MMC.remove("/ryne2.tmp");
    }
  }
  free(buf);
}

static void musRyneAttach(const uint32_t* keys, int n) {
  if (!ryne) {
    void* mem = heap_caps_malloc(sizeof(RyneEngine), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ryne = mem ? new (mem) RyneEngine() : new RyneEngine();
    ryne->seed(esp_random());
    musRyneLoad();
  }
  ryne->setPlaylist(n, keys);
  musEngineCur = -1;
  if (musCur >= 0 && musCur < n) musLiked = ryne->liked(musCur);
}

// tutup lagu yg sedang berjalan di buku engine. how: 0 habis, 1 skip, 2 pilih manual, 3 stop
static void musEndCurrent(int how) {
  if (ryne && musEngineCur >= 0) {
    ryne->onTrackEnd(musEngineCur, musPlayedMs, musDurMs, how, millis());
    musRyneDirty = true;
  }
  musEngineCur = -1;
}

static void musHistPush(int idx) {
  if (musHistN < 16) musHist[musHistN++] = idx;
  else { memmove(musHist, musHist + 1, 15 * sizeof(int)); musHist[15] = idx; }
}

// =====================================================================
//  PLAYLIST (dipanggil di task)
// =====================================================================
// SPK_FFAT_V1: pindai satu filesystem -> daftar .mp3 (/music dulu, kalau tak ada pakai root). Untuk FFat
// WAJIB dipanggil dari worker (musScanFfFn); task musik ber-stack PSRAM dilarang menyentuh flash.
static void musScanDirOn(fs::FS& fsx, std::vector<String>& tmp) {
  String base = MUS_DIR;
  File root = fsx.open(MUS_DIR);
  if (!root || !root.isDirectory()) {
    if (root) root.close();
    root = fsx.open("/");
    base = "";
  }
  if (root && root.isDirectory()) {
    File f = root.openNextFile();
    while (f && (int)tmp.size() < MUS_MAX_TRACKS) {
      if (!f.isDirectory()) {
        String nm = String(f.name());
        String low = nm; low.toLowerCase();
        int sl = nm.lastIndexOf('/');
        String bn = (sl >= 0) ? nm.substring(sl + 1) : nm;
        if (low.endsWith(".mp3") && !bn.startsWith(".")) {
          if (nm.startsWith("/")) tmp.push_back(nm);
          else                    tmp.push_back(base + "/" + nm);
        }
      }
      f.close();
      f = root.openNextFile();
    }
    root.close();
  }
}
static void musScanFfFn(void* p) { musScanDirOn(FFat, *(std::vector<String>*)p); }

// BIGFS_V1: lagu yg berasal dari FFat (daftar gabungan SD + FFat)
static std::vector<String> musFfList;
static bool musIsFfat(const String& p) { return std::find(musFfList.begin(), musFfList.end(), p) != musFfList.end(); }
static void musScanSdCopy(const char* dir, std::vector<String>& out) {
  File r = SD_MMC.open(dir);
  if (!r) return;
  for (File f = r.openNextFile(); f && (int)out.size() < MUS_MAX_TRACKS; f = r.openNextFile()) {
    if (f.isDirectory()) continue;
    String nm = f.name(); nm = nm.substring(nm.lastIndexOf('/') + 1);
    String low = nm; low.toLowerCase();
    if (low.endsWith(".mp3") && !nm.startsWith(".")) out.push_back(String(dir) + "/" + nm);
  }
  r.close();
}

static void musScanPlaylist() {
  std::vector<String> tmp;
  tmp.reserve(MUS_MAX_TRACKS);                       // FRAG_V1: kapasitas sekali, tanpa regrow bertahap
  musScanDirOn(SD_MMC, tmp);
  musScanSdCopy("/ffat", tmp);                       // BIGFS_V1: luapan FFat
  musScanSdCopy("/ffat/music", tmp);
  std::vector<String> ffl;
  if (ffatReady) {
    std::vector<String> t2;
    t2.reserve(MUS_MAX_TRACKS);
    if (mffRun(musScanFfFn, &t2)) for (const String& p : t2) {
      if ((int)tmp.size() >= MUS_MAX_TRACKS) break;
      if (std::find(tmp.begin(), tmp.end(), p) != tmp.end()) continue;   // nama sama persis: SD menang
      tmp.push_back(p); ffl.push_back(p);
    }
  }
  musFfList.swap(ffl);
  std::sort(tmp.begin(), tmp.end(), [](const String& a, const String& b) { return a.compareTo(b) < 0; });
  std::vector<uint32_t> keys(MUS_MAX_TRACKS);       // MUS_BIGLIST_V1: di heap (1000 x 4 B terlalu besar utk stack task musik)
  int nk = (int)tmp.size(); if (nk > MUS_MAX_TRACKS) nk = MUS_MAX_TRACKS;
  for (int i = 0; i < nk; i++) keys[i] = musKey(tmp[i]);
  if (xSemaphoreTake(musMtx, portMAX_DELAY) == pdTRUE) {
    musList.swap(tmp);
    xSemaphoreGive(musMtx);
  }
  int n = (int)musList.size();
  if (musCur >= n) musCur = 0;
  if (musCur < 0) musCur = 0;
  musListTop = 0;
  musRyneAttach(keys.data(), n);
}

// SPK_FFAT_V1: baca n byte ke dst (PSRAM boleh). FFat (hanya di worker) lewat buffer pantul internal.
static size_t musFReadF(File& f, uint8_t* dst, size_t n) {
  if (musUseFfat && mffBuf) return mffReadI(f, dst, n);
  return (size_t)f.read(dst, n);
}
// header MP3: cari frame pertama utk sample rate & bitrate (estimasi durasi CBR)
static bool musParseMp3(uint32_t* sr, uint32_t* kbps, uint32_t* off) {
  uint8_t h[10];
  musFile.seek(0);
  if (musFile.read(h, 10) != 10) return false;
  uint32_t o = 0;
  if (h[0] == 'I' && h[1] == 'D' && h[2] == '3')
    o = 10 + (((uint32_t)(h[6] & 0x7F) << 21) | ((uint32_t)(h[7] & 0x7F) << 14) |
              ((uint32_t)(h[8] & 0x7F) << 7) | (uint32_t)(h[9] & 0x7F));
  *off = o;
  musFile.seek(o);
  int n = (int)musFReadF(musFile, musBlk, 4096);
  static const uint16_t srT[3]  = {44100, 48000, 32000};
  static const uint16_t br1[16] = {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0};
  static const uint16_t br2[16] = {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0};
  for (int i = 0; i + 3 < n; i++) {
    if (musBlk[i] == 0xFF && (musBlk[i + 1] & 0xE0) == 0xE0) {
      int ver = (musBlk[i + 1] >> 3) & 3;      // 3=MPEG1, 2=MPEG2, 0=MPEG2.5
      int layer = (musBlk[i + 1] >> 1) & 3;    // 1 = Layer III
      int bi = musBlk[i + 2] >> 4;
      int si = (musBlk[i + 2] >> 2) & 3;
      if (ver == 1 || layer != 1 || bi == 0 || bi == 15 || si == 3) continue;
      uint32_t s = srT[si];
      if (ver == 2) s /= 2; else if (ver == 0) s /= 4;
      *sr = s;
      *kbps = (ver == 3) ? br1[bi] : br2[bi];
      return true;
    }
  }
  return false;
}


// SPK_FFAT_V1: buka + parse header MP3 + ukuran file untuk lagu di FFat (jalan di worker), lalu tutup lagi.
struct MusFfInfo { const char* path; uint32_t sr, kbps, off, size; int ok; };
static void musFfInfoFn(void* p) {
  MusFfInfo* o = (MusFfInfo*)p;
  o->ok = -1;
  File f = FFat.open(o->path, FILE_READ);
  if (!f) return;
  o->size = (uint32_t)f.size();
  musFile = f;
  o->ok = musParseMp3(&o->sr, &o->kbps, &o->off) ? 1 : 0;
  musFile.close();
}

// BT_FFAT_V1: lagu FFat lewat Bluetooth. Semua sentuhan FFat di worker; File sendiri (bukan mffPlayF milik spkTask).
static File musBtFfF;
static volatile bool musBtFfOpen = false;
static int musBtFfFail = 0;
struct MusBtFfOp { const char* path; uint32_t off; uint8_t* dst; int n; int ret; };
static void musBtFfOpenFn(void* p) {
  MusBtFfOp* o = (MusBtFfOp*)p;
  if (musBtFfF) musBtFfF.close();
  musBtFfF = FFat.open(o->path, FILE_READ);
  o->ret = 0;
  if (musBtFfF) {
    if (o->off > 0 && o->off < (uint32_t)musBtFfF.size()) musBtFfF.seek(o->off);   // lewati tag ID3 (lihat musStartTrack)
    o->ret = 1;
  }
}
static void musBtFfReadFn(void* p) {
  MusBtFfOp* o = (MusBtFfOp*)p;
  o->ret = musBtFfF ? (int)mffReadI(musBtFfF, o->dst, (size_t)o->n) : -1;
}
static void musBtFfCloseFn(void*) { if (musBtFfF) musBtFfF.close(); }
static void musBtFfClose() {
  if (!musBtFfOpen) return;
  musBtFfOpen = false;
  mffRun(musBtFfCloseFn, nullptr);
}
// tutup file lagu aktif, dari SD maupun FFat (BT)
static void musCloseFile() {
  if (musRamMtx) xSemaphoreTake(musRamMtx, portMAX_DELAY);                  // AI_STREAM_V1: pengisi tidak boleh menulis saat dibebaskan
  musRamOpen = false;
  if (musRamBuf) { heap_caps_free(musRamBuf); musRamBuf = nullptr; musRamLen = 0; musRamPos = 0; musRamCap = 0; }   // VOICEAI_V1
  if (musRamMtx) xSemaphoreGive(musRamMtx);
  if (musFile) musFile.close();
  musBtFfClose();
  musNetBtHalt(false);                          // BT_NET_V1: hentikan download lagu online (no-op kalau tidak ada)
}
// baca satu blok 4 KB utk dikirim ke CAM. >0 byte, 0/-1 = habis, -2 = worker FFat sedang tidak merespons (coba lagi)
static int musBtReadBlk() {
  if (musRamBuf) {                                   // VOICEAI_V1: sumber dari RAM
    uint32_t left = musRamLen - musRamPos;
    if (left == 0) return musRamOpen ? -4 : 0;         // AI_STREAM_V1: -4 = belum ada data baru (jangan akhiri sesi)
    uint32_t n = left > 4096 ? 4096 : left;
    memcpy(musBlk, musRamBuf + musRamPos, n);
    musRamPos += n;
    return (int)n;
  }
  if (!musUseFfat) return musFile.read(musBlk, 4096);
  if (!musBtFfOpen) return -1;
  MusBtFfOp o; o.path = nullptr; o.off = 0; o.dst = musBlk; o.n = 4096; o.ret = -2;
  if (!mffRun(musBtFfReadFn, &o)) return -2;
  return o.ret;
}

// =====================================================================
//  COVER ART (ID3v2 APIC -> JPEG -> sprite)  -- hanya JPEG baseline
//  Dibaca di task musik setelah audio mulai mengalir; UI cuma menggambar sprite jadi.
// =====================================================================
#define MUS_COVER_SZ    120                 // sprite cover selalu 120x120 (layar landscape diskala di UI)
#define MUS_COVER_MAX   (1536 * 1024)       // frame APIC lebih besar dari ini dilewati (hemat PSRAM)

static LGFX_Sprite EXT_RAM_BSS_ATTR   musCvA(&display), musCvB(&display);      // dobel-buffer: task isi yg 'belakang', UI baca yg 'depan'
static LGFX_Sprite*  musCvP[2] = { &musCvA, &musCvB };
static LGFX_Sprite EXT_RAM_BSS_ATTR   musCvTmp(&display);                      // hasil decode ukuran asli (sementara)
static PsramJpeg     musCvJpeg;
static volatile int  musCoverCur = 0;
static volatile bool musCoverReady = false;
static volatile bool musCoverWant = false;
static uint32_t      musCoverReqMs = 0;
static char          musCoverPath[96] EXT_RAM_BSS_ATTR;
static uint32_t      musCoverNetSeq = 0;              // COVER_NET_V1: nomor permintaan cover lagu online (naik tiap ganti lagu)
static bool          musCoverNetWant = false;
static char          musCoverNetUrl[JAM_IMG_LEN] EXT_RAM_BSS_ATTR = "";
static uint16_t      musCoverTint = 0;                // MUS_COVER_V2: warna rata-rata cover (RGB565), 0 = belum ada

static uint32_t musSynchsafe(const uint8_t* p) {
  return ((uint32_t)(p[0] & 0x7F) << 21) | ((uint32_t)(p[1] & 0x7F) << 14) |
         ((uint32_t)(p[2] & 0x7F) << 7)  |  (uint32_t)(p[3] & 0x7F);
}
static uint32_t musBE32(const uint8_t* p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static uint32_t musDeunsync(uint8_t* d, uint32_t n) {             // buang byte 0x00 sisipan setelah 0xFF
  uint32_t w = 0;
  for (uint32_t i = 0; i < n; i++) { d[w++] = d[i]; if (d[i] == 0xFF && i + 1 < n && d[i + 1] == 0x00) i++; }
  return w;
}

// cari frame gambar (APIC / PIC) di tag ID3v2.2/2.3/2.4. Return buffer PSRAM berisi byte gambar mentah (free() oleh pemanggil)
static uint8_t* musReadApic(File& f, uint32_t* outLen) {
  *outLen = 0;
  uint8_t h[10];
  f.seek(0);
  if (f.read(h, 10) != 10 || h[0] != 'I' || h[1] != 'D' || h[2] != '3') return nullptr;
  uint8_t ver = h[3], tflags = h[5];
  if (ver < 2 || ver > 4) return nullptr;
  uint32_t end = 10 + musSynchsafe(h + 6);
  if (end > (uint32_t)f.size()) end = (uint32_t)f.size();
  uint32_t pos = 10;
  if (ver >= 3 && (tflags & 0x40)) {                              // extended header: lompati
    uint8_t e[4];
    if (f.read(e, 4) != 4) return nullptr;
    pos = 10 + ((ver == 4) ? musSynchsafe(e) : (musBE32(e) + 4));
  }
  const int hl = (ver == 2) ? 6 : 10;
  while (pos + hl <= end) {
    uint8_t fh[10];
    f.seek(pos);
    if (f.read(fh, hl) != hl || fh[0] == 0) break;               // 0 = padding
    uint32_t fs = (ver == 2) ? (((uint32_t)fh[3] << 16) | ((uint32_t)fh[4] << 8) | fh[5])
                : (ver == 3) ? musBE32(fh + 4) : musSynchsafe(fh + 4);
    if (fs == 0 || pos + hl + fs > end) break;
    bool isPic = (ver == 2) ? (fh[0] == 'P' && fh[1] == 'I' && fh[2] == 'C')
                            : (fh[0] == 'A' && fh[1] == 'P' && fh[2] == 'I' && fh[3] == 'C');
    if (isPic) {
      bool skip = false, dli = false, unsync = (ver < 4) ? ((tflags & 0x80) != 0) : false;
      if (ver == 3 && (fh[9] & 0xC0)) skip = true;                // terkompres/terenkripsi
      if (ver == 4) {
        if (fh[9] & 0x0C) skip = true;
        dli = (fh[9] & 0x01) != 0;
        unsync = ((fh[9] & 0x02) != 0) || ((tflags & 0x80) != 0);
      }
      if (skip || fs > MUS_COVER_MAX) return nullptr;
      uint8_t* buf = (uint8_t*)heap_caps_malloc(fs, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!buf) return nullptr;
      f.seek(pos + hl);
      if ((uint32_t)musFReadF(f, buf, fs) != fs) { free(buf); return nullptr; }
      uint8_t* d = buf; uint32_t n = fs;
      if (dli) { if (n <= 4) { free(buf); return nullptr; } d += 4; n -= 4; }
      if (unsync) n = musDeunsync(d, n);
      if (n < 8) { free(buf); return nullptr; }
      uint8_t enc = d[0]; uint32_t p = 1;
      if (ver == 2) p += 3;                                       // format 3 huruf ("JPG"/"PNG")
      else { while (p < n && d[p]) p++; p++; }                    // MIME (null-terminated)
      p++;                                                        // tipe gambar (front cover dll)
      if (enc == 1 || enc == 2) { while (p + 1 < n && !(d[p] == 0 && d[p + 1] == 0)) p += 2; p += 2; }   // deskripsi UTF-16
      else                      { while (p < n && d[p]) p++; p++; }                                     // deskripsi 1 byte
      if (p + 4 >= n) { free(buf); return nullptr; }
      memmove(buf, d + p, n - p);
      *outLen = n - p;
      return buf;
    }
    pos += hl + fs;
  }
  return nullptr;
}

// SPK_FFAT_V1: baca gambar cover dari SD, atau dari FFat lewat worker.
struct MusFfApic { const char* path; uint8_t* img; uint32_t len; };
static void musFfApicFn(void* p) {
  MusFfApic* o = (MusFfApic*)p;
  File f = FFat.open(o->path, FILE_READ);
  if (!f) return;
  o->img = musReadApic(f, &o->len);
  f.close();
}
static uint8_t* musReadApicPath(const char* path, uint32_t* outLen) {
  *outLen = 0;
  if (musUseFfat) {
    MusFfApic o; o.path = path; o.img = nullptr; o.len = 0;
    if (!mffRun(musFfApicFn, &o)) return nullptr;
    *outLen = o.len;
    return o.img;
  }
  File f = SD_MMC.open(path, FILE_READ);
  if (!f) return nullptr;
  uint8_t* img = musReadApic(f, outLen);
  f.close();
  return img;
}

// MUS_COVER_V2: gambar cover di samping file lagu: <lagu>.jpg/.jpeg/.png, lalu cover/folder/album/front di folder yang sama.
struct MusFfBlob { const char* path; uint8_t* img; uint32_t len; };
static uint8_t* musReadBlobFile(File& f, uint32_t* outLen) {
  *outLen = 0;
  if (!f || f.isDirectory()) return nullptr;
  uint32_t sz = (uint32_t)f.size();
  if (sz < 64 || sz > MUS_COVER_MAX) return nullptr;
  uint8_t* b = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!b) return nullptr;
  uint32_t got = 0;
  while (got < sz) {
    uint32_t want = sz - got; if (want > 16384) want = 16384;
    int n = f.read(b + got, want);
    if (n <= 0) break;
    got += (uint32_t)n;
  }
  if (got != sz) { free(b); return nullptr; }
  *outLen = sz;
  return b;
}
static void musFfBlobFn(void* p) {
  MusFfBlob* o = (MusFfBlob*)p;
  File f = FFat.open(o->path, FILE_READ);
  if (!f) return;
  o->img = musReadBlobFile(f, &o->len);
  f.close();
}
static uint8_t* musReadBlobPath(const char* path, uint32_t* outLen) {
  *outLen = 0;
  if (musUseFfat) {
    MusFfBlob o; o.path = path; o.img = nullptr; o.len = 0;
    if (!mffRun(musFfBlobFn, &o)) return nullptr;
    *outLen = o.len;
    return o.img;
  }
  File f = SD_MMC.open(path, FILE_READ);
  if (!f) return nullptr;
  uint8_t* img = musReadBlobFile(f, outLen);
  f.close();
  return img;
}
static uint8_t* musReadSidecar(const char* song, uint32_t* outLen) {
  *outLen = 0;
  char dir[96], base[96], p[200];
  strncpy(dir, song, sizeof(dir) - 1); dir[sizeof(dir) - 1] = 0;
  base[0] = 0;
  char* sl = strrchr(dir, '/');
  if (sl) { strncpy(base, sl + 1, sizeof(base) - 1); base[sizeof(base) - 1] = 0; *sl = 0; }
  else    { strncpy(base, song, sizeof(base) - 1);   base[sizeof(base) - 1] = 0; dir[0] = 0; }
  char* dot = strrchr(base, '.'); if (dot) *dot = 0;
  static const char* const exts[]  = { ".jpg", ".jpeg", ".png" };
  static const char* const names[] = { "cover", "folder", "album", "front" };
  uint8_t* img;
  if (base[0]) {
    for (int e = 0; e < 3; e++) {
      snprintf(p, sizeof(p), "%s/%s%s", dir, base, exts[e]);
      img = musReadBlobPath(p, outLen); if (img) return img;
    }
  }
  for (int n = 0; n < 4; n++) for (int e = 0; e < 3; e++) {
    snprintf(p, sizeof(p), "%s/%s%s", dir, names[n], exts[e]);
    img = musReadBlobPath(p, outLen); if (img) return img;
  }
  return nullptr;
}

// MUS_COVER_V2: warna rata-rata cover -> aksen pemutar. Piksel berwarna dihitung lebih berat dari abu-abu.
static uint16_t musAvgTint(LGFX_Sprite* sp) {   // MUS_DOMHUE_V1: hue dominan sampul
  if (!sp || (int)sp->getColorDepth() != 16 || !sp->getBuffer()) return 0;
  const uint16_t* px = (const uint16_t*)sp->getBuffer();
  int w = sp->width(), h = sp->height();
  AccHue a; accHueInit(a);
  for (int yy = 2; yy < h; yy += 4) for (int xx = 2; xx < w; xx += 4) {
    uint16_t v = px[yy * w + xx];
    accHueAdd(a, (uint16_t)((v >> 8) | (v << 8)));               // buffer sprite = big-endian
  }
  float hue = 0;
  if (!accHueDominant(a, hue)) return 0;                          // abu-abu -> aksen tema
  return accMake(hue, false, false);
}
static int musLum565(uint16_t v) { return (((v >> 11) & 31) * 8 * 3 + ((v >> 5) & 63) * 4 * 6 + (v & 31) * 8) / 10; }
// aksen pemutar: warna cover kalau ada (diberi kontras ke latar tema), kalau tidak aksen tema
static uint16_t musAcc() {
  if (!musCoverReady || musCoverTint == 0) return (uint16_t)T().accent;
  uint16_t c = musCoverTint;
  int d = musLum565(c) - musLum565((uint16_t)T().bg); if (d < 0) d = -d;
  if (d < 70) c = blend565(c, (uint16_t)T().text, 120);
  return c;
}

static int musCoverDraw(JPEGDRAW* d) {
  musCvTmp.pushImage(d->x, d->y, d->iWidth, d->iHeight, (lgfx::swap565_t*)d->pPixels);
  return 1;
}

// musCvTmp (hasil decode ukuran asli dw x dh) -> sprite belakang 120x120 ("cover": isi penuh, tepi panjang dipotong) -> tukar buffer
static bool musCoverPush(int dw, int dh) {
  int back = 1 - (int)musCoverCur;
  LGFX_Sprite* dst = musCvP[back];
  dst->deleteSprite();
  dst->setPsram(true);
  if (!dst->createSprite(MUS_COVER_SZ, MUS_COVER_SZ)) return false;
  dst->fillSprite(0);
  float z1 = (float)MUS_COVER_SZ / dw, z2 = (float)MUS_COVER_SZ / dh;
  float z = (z1 > z2) ? z1 : z2;
  musCvTmp.pushRotateZoom(dst, MUS_COVER_SZ / 2.0f, MUS_COVER_SZ / 2.0f, 0.0f, z, z);
  musCoverTint = musAvgTint(dst);
  musCoverCur = back;
  musCoverReady = true;
  return true;
}

// COVER_PJPG_V1: JPEG progressive lewat stb_image (JPEGDEC hanya baseline). AKTIF HANYA kalau firmware/phone/stb_image.h ada
// (unduh dari github.com/nothings/stb); kalau tidak ada, build tetap jalan dan progressive tetap dilewati.
// Hanya dipanggil sebagai cadangan setelah JPEGDEC gagal. Memori di PSRAM; gambar > 700 ribu piksel dilewati.
#if defined(__has_include)
#if __has_include("stb_image.h")
#define MUS_HAVE_STB 1
#endif
#endif
#ifdef MUS_HAVE_STB
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG          // WIKI_APP_V1: thumbnail Wikipedia bisa PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MALLOC(sz)        heap_caps_malloc((sz), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define STBI_REALLOC(p, sz)    heap_caps_realloc((p), (sz), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define STBI_FREE(p)           heap_caps_free(p)
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
static bool musDecodeProgJpeg(uint8_t* img, uint32_t len) {
  int w = 0, h = 0, comp = 0;
  if (!stbi_info_from_memory(img, (int)len, &w, &h, &comp) || w < 8 || h < 8 || (long)w * (long)h > 700000L) return false;
  uint8_t* rgb = (uint8_t*)stbi_load_from_memory(img, (int)len, &w, &h, &comp, 3);
  if (!rgb) return false;
  int sh = (w < h) ? w : h;
  int f = sh / MUS_COVER_SZ; if (f < 1) f = 1;                    // skala bulat: rata-rata blok f x f
  int dw = w / f, dh = h / f;
  bool ok = false;
  musCvTmp.deleteSprite();
  musCvTmp.setPsram(true);
  if (dw > 0 && dh > 0 && musCvTmp.createSprite(dw, dh)) {
    for (int y = 0; y < dh; y++) {
      for (int x = 0; x < dw; x++) {
        uint32_t r = 0, g = 0, b = 0;
        for (int yy = 0; yy < f; yy++) {
          const uint8_t* p = rgb + ((size_t)(y * f + yy) * (size_t)w + (size_t)(x * f)) * 3;
          for (int xx = 0; xx < f; xx++, p += 3) { r += p[0]; g += p[1]; b += p[2]; }
        }
        uint32_t n = (uint32_t)(f * f);
        musCvTmp.drawPixel(x, y, musCvTmp.color565((uint8_t)(r / n), (uint8_t)(g / n), (uint8_t)(b / n)));
      }
      if ((y & 15) == 15) vTaskDelay(1);                           // beri napas ke task lain
    }
    ok = musCoverPush(dw, dh);
  }
  musCvTmp.deleteSprite();
  stbi_image_free(rgb);
  return ok;
}
#endif

// decode satu gambar cover (JPEG baseline atau PNG) di buffer RAM. false = format tak dikenal / progressive / gagal.
static bool musDecodeCoverBuf(uint8_t* img, uint32_t len) {
  bool ok = false;
  if (len >= 4 && img[0] == 0xFF && img[1] == 0xD8) {                           // JPEG
    if (musCvJpeg->openRAM(img, (int)len, musCoverDraw)) {
      int iw = musCvJpeg->getWidth(), ih = musCvJpeg->getHeight();
      int sh = (iw < ih) ? iw : ih;
      int scale = 0, shiftAmt = 0;
      if      (sh >= MUS_COVER_SZ * 8) { scale = JPEG_SCALE_EIGHTH;  shiftAmt = 3; }
      else if (sh >= MUS_COVER_SZ * 4) { scale = JPEG_SCALE_QUARTER; shiftAmt = 2; }
      else if (sh >= MUS_COVER_SZ * 2) { scale = JPEG_SCALE_HALF;    shiftAmt = 1; }
      int dw = iw >> shiftAmt, dh = ih >> shiftAmt;
      if (iw > 0 && ih > 0 && dw > 0 && dh > 0 && (uint32_t)dw * (uint32_t)dh * 2u <= 1200u * 1024u) {
        musCvTmp.deleteSprite();
        musCvTmp.setPsram(true);
        if (musCvTmp.createSprite(dw, dh)) {
          musCvTmp.fillSprite(0);
          musCvJpeg->setPixelType(RGB565_BIG_ENDIAN);
          int r = musCvJpeg->decode(0, 0, scale);              // progressive JPEG ditolak JPEGDEC -> r = 0
          if (r) ok = musCoverPush(dw, dh);
        }
        musCvTmp.deleteSprite();
      }
      musCvJpeg->close();
    }
  } else if (len > 8 && img[0] == 0x89 && img[1] == 'P' && img[2] == 'N' && img[3] == 'G') {   // PNG (decoder bawaan LovyanGFX, skala saat gambar)
    int iw = 0, ih = 0;
    if (rpPngDims(img, len, &iw, &ih) && (long)iw * (long)ih <= 6000000L) {
      int sh = (iw < ih) ? iw : ih;
      float sc = (sh > MUS_COVER_SZ) ? (float)MUS_COVER_SZ / (float)sh : 1.0f;
      int dw = (int)((float)iw * sc + 0.5f), dh = (int)((float)ih * sc + 0.5f);
      if (dw < 1) dw = 1; if (dh < 1) dh = 1;
      musCvTmp.deleteSprite();
      musCvTmp.setPsram(true);
      if (musCvTmp.createSprite(dw, dh)) {
        musCvTmp.fillSprite(0);
        if (musCvTmp.drawPng(img, (uint32_t)len, 0, 0, 0, 0, 0, 0, sc, sc)) ok = musCoverPush(dw, dh);
      }
      musCvTmp.deleteSprite();
    }
  }
#ifdef MUS_HAVE_STB
  if (!ok && len >= 4 && img[0] == 0xFF && img[1] == 0xD8) ok = musDecodeProgJpeg(img, len);   // COVER_PJPG_V1: progressive
#endif
  return ok;
}

static bool musLoadCover(const char* path) {
  uint32_t len = 0;
  uint8_t* img = musReadApicPath(path, &len);                    // 1) tag ID3
  bool ok = img && musDecodeCoverBuf(img, len);
  if (img) free(img);
  if (!ok) {                                                      // 2) gambar di samping file lagu
    img = musReadSidecar(path, &len);
    ok = img && musDecodeCoverBuf(img, len);
    if (img) free(img);
  }
  if (ok) needRedraw = true;
  return ok;                                                      // false -> poster geometris
}

// MUS_COVER_V2: cover lagu yang sedang main untuk kartu musik Home / Lock Screen. false = belum ada cover asli (pakai piringan).
uint16_t homeMusAccent(uint16_t fallback) {   // MUS_DOMHUE_V1
  return (musStarted && musLoaded && musCoverReady && musCoverTint) ? musAcc() : fallback;
}
bool homeMusCoverDraw(LGFX_Sprite& s, int x, int y, int size) {
  if (!musStarted || !musLoaded || !musCoverReady) return false;
  LGFX_Sprite* cv = musCvP[musCoverCur];
  if (cv->width() != MUS_COVER_SZ) return false;
  float z = (float)size / MUS_COVER_SZ;
  cv->pushRotateZoom(&s, x + size / 2.0f, y + size / 2.0f, 0.0f, z, z);
  return true;
}

// =====================================================================
//  LYRICS_V1: lirik lagu (tersinkron). Sumber, berurutan:
//    1) file .lrc di samping lagu (lagu lokal)   2) cache /lrc/<hash>.lrc (SD, atau flash FFat)
//    3) LRCLIB https://lrclib.net -- gratis, tanpa API key (lagu lokal & online)
//  Semua akses SD/FFat dilakukan di musTask (sama seperti cover); jaringan di task terpisah.
//  UI (halaman musPage == 6) ada di blok "LYRICS_V1 UI" dekat drawMusic().
// =====================================================================
struct LyDoc { char* text; LrcLine* ln; int n; bool synced; bool instr; };
static LyDoc lyDocA = {nullptr, nullptr, 0, false, false}, lyDocB = {nullptr, nullptr, 0, false, false};
static LyDoc* lyCur  = &lyDocA;     // dibaca UI
static LyDoc* lyBack = &lyDocB;     // diisi task (musTask / lyWorker), ditukar oleh UI
enum { LY_NONE = 0, LY_FS, LY_WAIT, LY_NET, LY_OK, LY_MISS, LY_ERR, LY_INSTR };
static volatile int      lyState = LY_NONE;
static volatile uint32_t lySeq = 0;                       // naik tiap ganti lagu; hasil task dengan nomor lama dibuang
static uint32_t          lyKey = 0;
static char              lyTitle[64] EXT_RAM_BSS_ATTR = "", lyArtist[40] EXT_RAM_BSS_ATTR = "", lyPath[96] EXT_RAM_BSS_ATTR = "";
static bool              lyLocal = false;
static uint32_t          lyDurMs = 0;
static int               lyErr = 0;                       // 1 tanpa WiFi, 2 RAM sempit, 3 gagal jaringan
static volatile bool     lyFsWant = false;
static volatile uint32_t lyFsDoneSeq = 0;
static volatile int      lyFsRes = 0;
static volatile bool     lyNetBusy = false;
static volatile uint32_t lyNetSeq = 0, lyNetDoneSeq = 0;
static volatile int      lyNetRes = 0;                    // 1 ketemu, 2 instrumental, 0 tidak ada, -1 WiFi, -2 RAM, -3 jaringan
static char              lyNU[JAM_URL_LEN] EXT_RAM_BSS_ATTR;               // JAMENDO_LYRICS_V1: URL audio lagu online (untuk ambil trackid)
static char              lyNT[64] EXT_RAM_BSS_ATTR, lyNA[40] EXT_RAM_BSS_ATTR;              // salinan utk worker
static uint32_t          lyND = 0;
static uint8_t*          lyCacheBuf = nullptr;            // hasil unduhan yg menunggu ditulis ke cache oleh musTask
static volatile uint32_t lyCacheLen = 0, lyCacheKey = 0;
static volatile bool     lyCacheWant = false;
static bool               lyAnimating = false;             // diset UI: sedang animasi -> redraw lebih rapat
static uint32_t          lyDocVer = 0;                    // naik tiap dokumen lirik baru dipasang (UI menghitung ulang tata letak)
static TaskHandle_t      lyTaskH = nullptr;
static StackType_t*      lyStack = nullptr;
static StaticTask_t*      lyTCB = nullptr;
#define LY_RESP_MAX (128 * 1024)

static bool musLyAlloc() {
  if (lyDocA.text && lyDocB.text) return true;
  LyDoc* d[2] = { &lyDocA, &lyDocB };
  for (int i = 0; i < 2; i++) {
    if (!d[i]->text) d[i]->text = (char*)heap_caps_malloc(LRC_TEXT_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!d[i]->ln)   d[i]->ln   = (LrcLine*)heap_caps_malloc(sizeof(LrcLine) * LRC_MAX_LINES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!d[i]->text || !d[i]->ln) return false;
  }
  return true;
}
// parse teks mentah ke lyBack. true = ada baris.
static bool musLyParseBack(const char* raw, size_t n, uint32_t durMs) {
  if (!musLyAlloc()) return false;
  lyBack->instr = false;
  lyBack->n = lrcParse(raw, n, durMs, lyBack->text, LRC_TEXT_MAX, lyBack->ln, LRC_MAX_LINES, &lyBack->synced);
  return lyBack->n > 0;
}

// ---- berkas: SD dulu, lalu FFat (lewat worker mffRun) ----
static uint8_t* musLyReadAny(const char* path, uint32_t* outLen) {
  *outLen = 0;
  if (sdReady) {
    File f = SD_MMC.open(path, FILE_READ);
    if (f) { uint8_t* r = musReadBlobFile(f, outLen); f.close(); if (r) return r; }
  }
  if (ffatReady) {
    MusFfBlob o; o.path = path; o.img = nullptr; o.len = 0;
    if (mffRun(musFfBlobFn, &o) && o.img) { *outLen = o.len; return o.img; }
  }
  return nullptr;
}
struct MusLyWr { const char* path; const uint8_t* buf; uint32_t len; bool ok; };
static void musLyWrFfFn(void* p) {                       // jalan di worker mffio: data lewat buffer pantul internal
  MusLyWr* o = (MusLyWr*)p; o->ok = false;
  if (!mffBuf) return;
  FFat.mkdir("/lrc");
  File f = FFat.open(o->path, FILE_WRITE);
  if (!f) return;
  uint32_t off = 0; bool ok = true;
  while (off < o->len) {
    uint32_t w = o->len - off; if (w > MFF_BUF) w = MFF_BUF;
    memcpy(mffBuf, o->buf + off, w);
    if (f.write(mffBuf, w) != w) { ok = false; break; }
    off += w;
  }
  f.close();
  o->ok = ok;
  if (!ok) FFat.remove(o->path);
}
static void musLyWriteAny(const char* path, const uint8_t* buf, uint32_t len) {
  if (sdReady) {
    SD_MMC.mkdir("/lrc");
    File f = SD_MMC.open(path, FILE_WRITE);
    if (f) {
      uint8_t tmp[512]; uint32_t off = 0; bool ok = true;
      while (off < len) {
        uint32_t w = len - off; if (w > sizeof(tmp)) w = sizeof(tmp);
        memcpy(tmp, buf + off, w);
        if (f.write(tmp, w) != w) { ok = false; break; }
        off += w;
      }
      f.close();
      if (ok) return;
      SD_MMC.remove(path);
    }
  }
  if (ffatReady) { MusLyWr o; o.path = path; o.buf = buf; o.len = len; o.ok = false; mffRun(musLyWrFfFn, &o); }
}
static void musLyCachePath(char* out, int cap, uint32_t key) { snprintf(out, cap, "/lrc/%08x.lrc", (unsigned)key); }

// dipanggil dari musTask tiap putaran (murah bila tidak ada kerja)
static void musLyFsTick() {
  if (lyFsWant && !lyNetBusy) {
    lyFsWant = false;
    uint32_t seq = lySeq;
    char path[96], t[64], a[40]; bool loc = lyLocal; uint32_t dms = lyDurMs;
    strncpy(path, lyPath, sizeof(path) - 1); path[sizeof(path) - 1] = 0;
    strncpy(t, lyTitle, sizeof(t) - 1);      t[sizeof(t) - 1] = 0;
    strncpy(a, lyArtist, sizeof(a) - 1);     a[sizeof(a) - 1] = 0;
    if (seq != lySeq) { lyFsWant = true; return; }        // ganti lagu saat menyalin -> ulangi
    bool found = false;
    uint8_t* raw = nullptr; uint32_t rl = 0;
    if (loc && path[0]) {
      char p[110]; strncpy(p, path, sizeof(p) - 5); p[sizeof(p) - 5] = 0;
      char* dot = strrchr(p, '.'); char* sl = strrchr(p, '/');
      if (dot && (!sl || dot > sl)) *dot = 0;
      strcat(p, ".lrc");
      raw = musReadBlobPath(p, &rl);                      // 1) file .lrc di samping lagu
    }
    if (!raw) {
      char cp[32]; musLyCachePath(cp, sizeof(cp), lrcKey(a, t));
      raw = musLyReadAny(cp, &rl);                        // 2) cache hasil unduhan sebelumnya
    }
    if (raw) {
      found = musLyParseBack((const char*)raw, rl, dms ? dms : musDurMs);
      free(raw);
    }
    lyFsRes = found ? 1 : 0;
    __sync_synchronize();
    lyFsDoneSeq = seq;
  }
  if (lyCacheWant) {
    lyCacheWant = false;
    uint8_t* b = lyCacheBuf; lyCacheBuf = nullptr;
    if (b) {
      char cp[32]; musLyCachePath(cp, sizeof(cp), lyCacheKey);
      musLyWriteAny(cp, b, lyCacheLen);
      heap_caps_free(b);
    }
  }
}

// ---- jaringan: LRCLIB (task terpisah, stack TLS di PSRAM) ----
static int musLyHttp(const char* url, char* buf, size_t cap, int* code) {
  WiFiClientSecure net; net.setInsecure();                // sama seperti klien Jamendo: tanpa verifikasi sertifikat
  HTTPClient http; http.setTimeout(12000); http.setConnectTimeout(8000);
  http.setUserAgent("RenPhone/1.0 (ESP32-S3 lyrics; https://github.com/)");
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  *code = -1;
  if (!http.begin(net, url)) return 0;
  int c = http.GET(); *code = c;
  int len = 0;
  if (c == 200) { JamSink sink(buf, cap); http.writeToStream(&sink); len = (int)sink.len; }
  http.end();
  return len;
}
static void musLyFetch() {
  uint32_t seq = lyNetSeq;
  int res = 0;
  char* resp = nullptr; char* raw = nullptr;
  if (WiFi.status() != WL_CONNECTED) { res = -1; goto done; }
  if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) < (rpTlsPsram ? 6u : 24u) * 1024u) { res = -2; goto done; }   // TLS_PSRAM_V1
  resp = (char*)heap_caps_malloc(LY_RESP_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  raw  = (char*)heap_caps_malloc(LRC_TEXT_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!resp || !raw) { res = -2; goto done; }
  {
    char et[200], ea[120], clean[64], url[420];
    lrcCleanTitle(lyNT, clean, sizeof(clean));
    if (!clean[0]) { strncpy(clean, lyNT, sizeof(clean) - 1); clean[sizeof(clean) - 1] = 0; }
    lrcUrlEnc(clean, et, sizeof(et));
    lrcUrlEnc(lyNA, ea, sizeof(ea));
    int durSec = (int)((lyND + 500) / 1000);
    int tol = lyLocal ? 15 : 5;                           // durasi lagu lokal hanya perkiraan
    int rl = -1; bool synced = false; int code = 0, len = 0;
    if (lyNA[0]) {                                        // 1) cocok persis (artis + judul + durasi)
      int n = snprintf(url, sizeof(url), "https://lrclib.net/api/get?track_name=%s&artist_name=%s", et, ea);
      if (durSec > 0 && n > 0 && n < (int)sizeof(url) - 16) snprintf(url + n, sizeof(url) - n, "&duration=%d", durSec);
      len = musLyHttp(url, resp, LY_RESP_MAX, &code);
      if (code < 0) { res = -3; goto done; }
      if (code == 200 && len > 0) {
        rl = lrcJsonStr(resp, (size_t)len, "syncedLyrics", raw, LRC_TEXT_MAX);
        if (rl > 0) synced = true; else rl = lrcJsonStr(resp, (size_t)len, "plainLyrics", raw, LRC_TEXT_MAX);
        if (rl <= 0 && lrcJsonTrue(resp, (size_t)len, "instrumental")) { res = 2; goto done; }
      }
    }
    if (rl <= 0) {                                        // 2) pencarian (artis + judul), hasil dicek lewat durasi
      char q[220], eq[300];
      if (lyNA[0]) snprintf(q, sizeof(q), "%s %s", lyNA, clean); else snprintf(q, sizeof(q), "%s", clean);
      lrcUrlEnc(q, eq, sizeof(eq));
      snprintf(url, sizeof(url), "https://lrclib.net/api/search?q=%s", eq);
      len = musLyHttp(url, resp, LY_RESP_MAX, &code);
      if (code < 0) { res = -3; goto done; }
      if (code == 200 && len > 0) rl = lrcPickSearch(resp, (size_t)len, durSec, tol, raw, LRC_TEXT_MAX, &synced);
      // LYRICS_FALLBACK_V1: hasil pencarian ada tapi durasinya beda sedikit (versi rilis lain) -> longgarkan toleransi
      if (rl <= 0 && code == 200 && len > 0 && durSec > 0)
        rl = lrcPickSearch(resp, (size_t)len, durSec, tol + 12, raw, LRC_TEXT_MAX, &synced);
    }
    if (rl <= 0 && lyNA[0]) {                             // LYRICS_FALLBACK_V1: 3) judul saja (nama artis di metadata sering beda / salah)
      char eq2[200];
      lrcUrlEnc(clean, eq2, sizeof(eq2));
      snprintf(url, sizeof(url), "https://lrclib.net/api/search?q=%s", eq2);
      len = musLyHttp(url, resp, LY_RESP_MAX, &code);
      if (code < 0) { res = -3; goto done; }
      if (code == 200 && len > 0) rl = lrcPickSearch(resp, (size_t)len, durSec, tol + 3, raw, LRC_TEXT_MAX, &synced);
    }
    if (rl <= 0 && lyNU[0] && strstr(lyNU, "jamendo") && strcmp(JAM_CLIENT_ID, "ISI_CLIENT_ID_KAMU") != 0) {
      // JAMENDO_LYRICS_V1: 4) lirik yang diisi artis di Jamendo (teks biasa, tanpa waktu) -- cadangan terakhir
      const char* ti = strstr(lyNU, "trackid=");
      char tid[16]; int tn = 0;
      if (ti) { ti += 8; while (*ti >= '0' && *ti <= '9' && tn < 15) tid[tn++] = *ti++; }
      tid[tn] = 0;
      if (tn > 0) {
        snprintf(url, sizeof(url), "https://api.jamendo.com/v3.0/tracks/?client_id=%s&format=json&id=%s&include=lyrics", JAM_CLIENT_ID, tid);
        len = musLyHttp(url, resp, LY_RESP_MAX, &code);
        if (code < 0) { res = -3; goto done; }
        if (code == 200 && len > 0) {
          rl = lrcJsonStr(resp, (size_t)len, "lyrics", raw, LRC_TEXT_MAX);
          if (rl > 0) synced = false;
        }
      }
    }
    if (rl > 0) {
      if (seq == lySeq && musLyParseBack(raw, (size_t)rl, lyND)) {
        res = 1;
        if (lyCacheBuf == nullptr && !lyCacheWant && rl < 24 * 1024) {   // simpan utk offline / hemat data
          uint8_t* cb = (uint8_t*)heap_caps_malloc((size_t)rl, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
          if (cb) { memcpy(cb, raw, (size_t)rl); lyCacheBuf = cb; lyCacheLen = (uint32_t)rl; lyCacheKey = lrcKey(lyNA, lyNT); __sync_synchronize(); lyCacheWant = true; }
        }
      } else res = 0;
    } else res = 0;
  }
done:
  if (resp) heap_caps_free(resp);
  if (raw)  heap_caps_free(raw);
  lyNetRes = res;
  __sync_synchronize();
  lyNetDoneSeq = seq;
  lyNetBusy = false;
}
static void musLyWorker(void*) {
  for (;;) { ulTaskNotifyTake(pdTRUE, portMAX_DELAY); musLyFetch(); }
}
static bool musLyEnsureWorker() {
  if (lyTaskH) return true;
  const uint32_t stackBytes = 16384;                      // handshake TLS
  lyStack = (StackType_t*)heap_caps_aligned_alloc(16, stackBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!lyStack) return false;
  lyTaskH = rpCreateStaticPinned(musLyWorker, "lyTask", stackBytes, NULL, 3, lyStack, &lyTCB, 0);
  if (!lyTaskH) { heap_caps_free(lyStack); lyStack = nullptr; return false; }
  return true;
}

// ---- sisi UI: identitas lagu, ganti lagu, mulai unduh ----
static bool musLyIdentity(char* t, int tc, char* a, int ac, char* p, int pc, bool* local) {
  t[0] = a[0] = p[0] = 0; *local = false;
  if (!musStarted || !musLoaded || musWavMode) return false;
  if (musNetMode) {
    strncpy(t, musNetTitle, tc - 1);  t[tc - 1] = 0;
    strncpy(a, musNetArtist, ac - 1); a[ac - 1] = 0;
    return t[0] != 0;
  }
  char nm[64]; musGetTitle(nm, sizeof(nm), musCur);
  if (musMtx && xSemaphoreTake(musMtx, pdMS_TO_TICKS(15)) == pdTRUE) {
    if (musCur >= 0 && musCur < (int)musList.size()) { strncpy(p, musList[musCur].c_str(), pc - 1); p[pc - 1] = 0; }
    xSemaphoreGive(musMtx);
  }
  *local = true;
  char clean[64];
  lrcCleanTitle(nm, clean, sizeof(clean));
  if (!lrcSplitArtistTitle(clean, a, ac, t, tc)) { strncpy(t, clean, tc - 1); t[tc - 1] = 0; a[0] = 0; }
  return t[0] != 0;
}
static void musLyBegin(bool have, const char* t, const char* a, const char* p, bool loc) {
  lySeq++;
  lyErr = 0;
  if (lyCur) lyCur->n = 0;
  if (!have) { lyState = LY_NONE; return; }
  if (!musLyAlloc()) { lyErr = 2; lyState = LY_ERR; return; }
  strncpy(lyTitle, t, sizeof(lyTitle) - 1);   lyTitle[sizeof(lyTitle) - 1] = 0;
  strncpy(lyArtist, a, sizeof(lyArtist) - 1); lyArtist[sizeof(lyArtist) - 1] = 0;
  strncpy(lyPath, p, sizeof(lyPath) - 1);     lyPath[sizeof(lyPath) - 1] = 0;
  lyLocal = loc;
  lyDurMs = musNetMode ? (uint32_t)musNetDurSec * 1000u : musDurMs;
  lyState = LY_FS;
  lyFsWant = true;
}
static void musLyKickNet() {
  if (lyNetBusy) return;
  if (WiFi.status() != WL_CONNECTED) { lyErr = 1; lyState = LY_ERR; return; }
  if (!musLyEnsureWorker()) { lyErr = 2; lyState = LY_ERR; return; }
  strncpy(lyNT, lyTitle, sizeof(lyNT) - 1);   lyNT[sizeof(lyNT) - 1] = 0;
  strncpy(lyNA, lyArtist, sizeof(lyNA) - 1);  lyNA[sizeof(lyNA) - 1] = 0;
  if (musNetMode) { strncpy(lyNU, musNetUrl, sizeof(lyNU) - 1); lyNU[sizeof(lyNU) - 1] = 0; } else lyNU[0] = 0;   // JAMENDO_LYRICS_V1
  lyND = musNetMode ? (uint32_t)musNetDurSec * 1000u : (musDurMs ? musDurMs : lyDurMs);
  lyNetSeq = lySeq;
  lyNetBusy = true;
  lyState = LY_NET;
  xTaskNotifyGive(lyTaskH);
}
static void musLySwapIn(bool instr) {
  if (instr) { lyBack->n = 0; lyBack->instr = true; }
  LyDoc* t = lyCur; lyCur = lyBack; lyBack = t;
  lyDocVer++;
  lyState = instr ? LY_INSTR : LY_OK;
}
static void musLyRetry() { if (lyState == LY_MISS || lyState == LY_ERR) { lyErr = 0; lyState = LY_WAIT; needRedraw = true; } }
// RAMGUARD_MUS_V1: unduhan lirik latar (utk pet) hanya kalau lagu sudah mapan & RAM internal masih lega,
// supaya tidak menumpuk dengan koneksi audio. Kalau belum, dicoba lagi di putaran berikutnya.
static bool musRamAman() {
  return musPlayedMs > 4000 &&
         heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >= 24u * 1024u &&
         heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) >= 8u * 1024u;
}
// dipanggil dari musicLoopPoll() selama layar Musik terbuka
static void musLyPoll(uint32_t now) {
  static uint32_t lastChk = 0;
  if (now - lastChk >= 250) {
    lastChk = now;
    char t[64], a[40], p[96]; bool loc = false;
    bool have = musLyIdentity(t, sizeof(t), a, sizeof(a), p, sizeof(p), &loc);
    uint32_t k = have ? (lrcKey(a, t) ^ (loc ? lrcKey(p, "#") : 0u) ^ 0x9E3779B9u) : 0u;
    if (k != lyKey) { lyKey = k; musLyBegin(have, t, a, p, loc); needRedraw = true; }
  }
  int st = lyState;
  if (st == LY_FS && lyFsDoneSeq == lySeq) {
    if (lyFsRes) musLySwapIn(false); else lyState = LY_WAIT;
    needRedraw = true;
  } else if (st == LY_WAIT && (musPage == 6 || (acpLyricOn && musRamAman()))) {
    musLyKickNet(); needRedraw = true;
  } else if (st == LY_NET && lyNetDoneSeq == lySeq) {
    int r = lyNetRes;
    if (r == 1) musLySwapIn(false);
    else if (r == 2) musLySwapIn(true);
    else if (r == 0) lyState = LY_MISS;
    else { lyErr = (r == -1) ? 1 : (r == -2 ? 2 : 3); lyState = LY_ERR; }
    needRedraw = true;
  }
}

// =====================================================================
//  KONTROL LAGU (task)
// =====================================================================
static bool musStartTrack(int idx, int prevHow) {
  int n = (int)musList.size();
  if (n == 0) { musToast(RPTR("Tidak ada MP3 di /music")); return false; }
  if (!musOutSpk && !musCamAlive) { musToast(RPTR("Modul BT tidak terdeteksi")); return false; }
  if (!musOutSpk && !musBtConn)   { musToast(RPTR("TWS belum terhubung")); return false; }
  if (idx < 0) idx = n - 1;
  if (idx >= n) idx = 0;

  musCloseFile();
  uint32_t sr = 0, kbps = 0, off = 0, fsz = 0;
  musUseFfat = musIsFfat(musList[idx]);         // BIGFS_V1: sumber ditentukan per lagu
  if (musUseFfat) {                             // SPK_FFAT_V1: lagu di flash internal
    MusFfInfo inf; inf.path = musList[idx].c_str(); inf.sr = inf.kbps = inf.off = inf.size = 0; inf.ok = -1;
    if (!mffRun(musFfInfoFn, &inf)) { musToast(RPTR("FFat tidak merespons")); return false; }
    if (inf.ok < 0) { musToast(RPTR("Gagal membuka file")); return false; }
    if (inf.ok == 0) { musToast(RPTR("Bukan MP3 Layer III")); return false; }
    sr = inf.sr; kbps = inf.kbps; off = inf.off; fsz = inf.size;
  } else {
    musFile = SD_MMC.open(musList[idx].c_str(), FILE_READ);
    if (!musFile) { musToast(RPTR("Gagal membuka file")); return false; }
    if (!musParseMp3(&sr, &kbps, &off)) {
      musFile.close();
      musToast(RPTR("Bukan MP3 Layer III"));
      return false;
    }
    fsz = (uint32_t)musFile.size();
  }
  uint64_t body = (fsz > off) ? (fsz - off) : fsz;
  musDurMs = kbps ? (uint32_t)((body * 8ULL) / kbps) : 0;   // bytes*8 / kbps = ms
  musKbps = kbps; musSr = sr;
  if (sr != 44100 && !musOutSpk) musToast(RPTR("MP3 bukan 44.1kHz, nada bergeser"));
  // JANGAN kirim tag ID3 ke CAM: cover JPEG ratusan KB di dalamnya penuh pola 0xFF yg mirip sync-word MP3 ->
  // decoder Helix memproses sampah, beban CPU/stack melonjak (khas file kbps tinggi yg bawa cover besar).
  if (!musUseFfat) { if (off > 0 && off < (uint32_t)musFile.size()) musFile.seek(off); else musFile.seek(0); }

  musWavMode = false;                           // lagu playlist -> keluar dari mode memo
  musNetMode = false;                           // JAM_UI_V1
  musEndCurrent(prevHow);                       // bukukan lagu sebelumnya (reward) SEBELUM musPlayedMs di-reset
  musSeq++;
  uint8_t sq = musSeq;
  musCredit = 0; musSentSince = 0;
  if (musOutSpk) {                              // output speaker: decode di S3 (spkTask), tanpa CAM
    char pth[128]; strncpy(pth, musList[idx].c_str(), sizeof(pth) - 1); pth[sizeof(pth) - 1] = 0;
    musFile.close();                            // spkTask membuka file-nya sendiri
    if (!spkPlay(pth, false, off)) { musToast(RPTR("Speaker gagal dimulai")); return false; }
  } else {
    if (musUseFfat) {                           // BT_FFAT_V1
      MusBtFfOp op; op.path = musList[idx].c_str(); op.off = off; op.dst = nullptr; op.n = 0; op.ret = 0;
      if (!mffRun(musBtFfOpenFn, &op)) { musToast(RPTR("FFat tidak merespons")); return false; }
      if (op.ret != 1) { musToast(RPTR("Gagal membuka file")); return false; }
      musBtFfOpen = true; musBtFfFail = 0;
    }
    rpSend(Serial1, RP_BEGIN, &sq, 1);
  }

  musCur = idx; musLoaded = true; musPaused = false; musEnded = false;
  musPlayedMs = 0; musStreaming = !musOutSpk; musFileDone = false;
  musPrefsDirty = true; musPrefsMs = millis();
  musCoverReady = false; musCoverNetWant = false; musCoverNetSeq++;   // cover lama jangan tampil utk lagu baru
  strncpy(musCoverPath, musList[idx].c_str(), sizeof(musCoverPath) - 1);
  musCoverPath[sizeof(musCoverPath) - 1] = 0;
  musCoverWant = true; musCoverReqMs = millis();
  if (ryne) {
    ryne->onTrackStart(idx, millis());
    musEngineCur = idx;
    musLiked = ryne->liked(idx);
  }
  return true;
}

static int musNextIdx(int dir, bool autoNext) {
  int n = (int)musList.size();
  if (n == 0) return -1;
  if (autoNext && musRepeat == 2) return musCur;
  if (dir < 0 && musShufMode != 0 && musHistN > 0) return musHist[--musHistN];   // "kembali" = lagu sebelumnya
  if (musShufMode == 2 && dir > 0 && ryne && n > 1) {                            // AI: Thompson sampling
    int i = ryne->selectNext(musCur, n, millis());
    if (i >= 0) return i;
  }
  if (musShufMode != 0 && n > 1) {
    int r;
    do { r = (int)random(0, n); } while (r == musCur);
    return r;
  }
  int nx = musCur + dir;
  if (nx >= n) { if (musRepeat == 1 || !autoNext) nx = 0; else return -1; }
  if (nx < 0) nx = n - 1;
  return nx;
}

// JAM_UI_V1: indeks lagu online berikutnya/sebelumnya (-1 = tidak ada)
static int musNetNext(int dir, bool autoNext) {
  int n = jamCount();
  if (n <= 0) return -1;
  if (autoNext && musRepeat == 2) return musNetCur;
  if (musShufMode != 0 && n > 1 && dir > 0) { int r; do { r = (int)random(0, n); } while (r == musNetCur); return r; }
  int nx = musNetCur + dir;
  if (nx >= n) { if (musRepeat == 1 || !autoNext) nx = 0; else return -1; }
  if (nx < 0) nx = n - 1;
  return nx;
}
// JAM_UI_V1: putar lagu online ke-idx. BT_NET_V1: output SPK = spkTask; output BT = mbTaskFn -> ring -> CAM -> TWS
static bool musStartNet(int idx, int prevHow) {
  int n = jamCount();
  if (n <= 0)    { musToast(RPTR("Daftar online kosong")); return false; }
  if (!musOutSpk && !musCamAlive) { musToast(RPTR("Modul BT tidak terdeteksi")); return false; }   // BT_NET_V1
  if (!musOutSpk && !musBtConn)   { musToast(RPTR("TWS belum terhubung")); return false; }
  if (WiFi.status() != WL_CONNECTED) { musToast(RPTR("WiFi belum terhubung")); return false; }
  if (idx < 0) idx = n - 1;
  if (idx >= n) idx = 0;
  musCloseFile();
  musEndCurrent(prevHow);                       // bukukan lagu playlist sebelumnya (RYNE); no-op kalau sebelumnya lagu online
  musWavMode = false;
  musSeq++;
  musCredit = 0; musSentSince = 0;
  strncpy(musNetTitle,  jamTitle(idx),  sizeof(musNetTitle) - 1);  musNetTitle[sizeof(musNetTitle) - 1] = 0;
  strncpy(musNetArtist, jamArtist(idx), sizeof(musNetArtist) - 1); musNetArtist[sizeof(musNetArtist) - 1] = 0;
  strncpy(musNetUrl, jamUrl(idx), sizeof(musNetUrl) - 1); musNetUrl[sizeof(musNetUrl) - 1] = 0;   // MUS_PLST_V2
  strncpy(musNetImg, jamImg(idx), sizeof(musNetImg) - 1); musNetImg[sizeof(musNetImg) - 1] = 0;
  musNetDurSec = (int)jamDurSec(idx);
  if (musOutSpk) {
    if (!spkPlayUrl(jamUrl(idx))) { musToast(RPTR("Speaker gagal dimulai")); return false; }
  } else {                                      // BT_NET_V1
    uint8_t sq = musSeq;
    if (!musNetBtStart(jamUrl(idx))) { musToast(RPTR("Stream online gagal dimulai")); return false; }
    rpSend(Serial1, RP_BEGIN, &sq, 1);
  }
  musNetMode = true; musNetCur = idx;
  musLoaded = true; musPaused = false; musEnded = false;
  musPlayedMs = 0; musStreaming = false; musFileDone = false;
  musDurMs = (uint32_t)jamDurSec(idx) * 1000u;  // 0 = tidak diketahui (bar kosong, "--:--")
  musKbps = 0; musSr = 0;
  musCoverReady = false; musCoverWant = false; musCoverNetWant = false; musCoverNetSeq++;  // tidak ada ID3 cover utk stream
  strncpy(musCoverNetUrl, jamImg(idx), sizeof(musCoverNetUrl) - 1); musCoverNetUrl[sizeof(musCoverNetUrl) - 1] = 0;   // COVER_NET_V1
  musCoverNetSeq++; musCoverNetWant = (musCoverNetUrl[0] != 0); musCoverReqMs = millis();
  musLiked = false;
  return true;
}

static void musSendPause(bool pause) {
  if (musOutSpk) { spkSetPause(pause); return; }
  uint8_t v = pause ? 0 : 1;
  rpSend(Serial1, RP_PAUSE, &v, 1);
}

// ---- Voice Memo: putar WAV (16 kHz mono 16-bit, header 44 byte) lewat jalur yg sama ----
// WAV dikirim UTUH ke CAM; CAM mengenali "RIFF" lalu melewati decoder Helix
// dan me-resample ke 44,1 kHz stereo. Tidak menyentuh playlist/RYNE.
static void musPlayWav(const char* path) {
  if (!musOutSpk && !musCamAlive) { musToast(RPTR("Modul BT tidak terdeteksi")); return; }
  if (!musOutSpk && !musBtConn)   { musToast(RPTR("TWS belum terhubung")); return; }
  musCloseFile();
  musFile = SD_MMC.open(path, FILE_READ);
  if (!musFile) { musToast(RPTR("Gagal membuka memo")); return; }
  uint32_t sz = (uint32_t)musFile.size();
  if (sz <= 44) { musFile.close(); musToast(RPTR("Memo kosong")); return; }
  musFile.seek(0);
  musEndCurrent(3);                              // bukukan lagu yg sedang jalan (kalau ada)
  musWavMode = true;
  musNetMode = false;                            // JAM_UI_V1
  musSeq++;
  uint8_t sq = musSeq;
  musCredit = 0; musSentSince = 0;
  if (musOutSpk) {
    musFile.close();
    if (!spkPlay(path, true, 0)) { musToast(RPTR("Speaker gagal dimulai")); musWavMode = false; return; }
  } else {
    rpSend(Serial1, RP_BEGIN, &sq, 1);
  }
  musLoaded = true; musPaused = false; musEnded = false;
  musPlayedMs = 0; musStreaming = !musOutSpk; musFileDone = false;
  musDurMs = (uint32_t)(((uint64_t)(sz - 44) * 1000ULL) / 32000ULL);
  musKbps = 256; musSr = 16000;
  musCoverReady = false; musCoverWant = false; musCoverNetWant = false; musCoverNetSeq++;
}

// VOICEAI_V1: putar WAV (mono 16-bit) dari RAM ke TWS. Buffer titipan musRamPend (heap_caps_malloc) -- diambil alih di sini.
static void musPlayRam() {
  uint8_t* b = musRamPend; uint32_t len = musRamPendLen;   // musRamPend baru dikosongkan SETELAH musRamBuf terisi (lihat aiStreamAppend)
  if (!b || len <= 44) { if (b) heap_caps_free(b); musRamPend = nullptr; musRamPendLen = 0; musRamPendCap = 0; musRamPendOpen = false; return; }
  if (!musCamAlive || !musBtConn) { heap_caps_free(b); musRamPend = nullptr; musRamPendLen = 0; musRamPendCap = 0; musRamPendOpen = false; musToast(RPTR("TWS belum terhubung")); return; }
  musCloseFile();                                // lepas sumber sebelumnya
  if (musRamMtx) xSemaphoreTake(musRamMtx, portMAX_DELAY);
  musRamBuf = b; musRamLen = len; musRamPos = 0;
  musRamCap = musRamPendCap ? musRamPendCap : len; musRamOpen = musRamPendOpen;   // AI_STREAM_V1
  musRamPend = nullptr; musRamPendLen = 0; musRamPendCap = 0; musRamPendOpen = false;
  if (musRamMtx) xSemaphoreGive(musRamMtx);
  uint32_t rate = (uint32_t)b[24] | ((uint32_t)b[25] << 8) | ((uint32_t)b[26] << 16) | ((uint32_t)b[27] << 24);
  if (rate < 4000 || rate > 48000) rate = 16000;
  musEndCurrent(3);
  musWavMode = true; musNetMode = false;
  musSeq++;
  uint8_t sq = musSeq;
  musCredit = 0; musSentSince = 0;
  rpSend(Serial1, RP_BEGIN, &sq, 1);
  musLoaded = true; musPaused = false; musEnded = false;
  musPlayedMs = 0; musStreaming = true; musFileDone = false;
  musDurMs = musRamOpen ? 0 : (uint32_t)(((uint64_t)(musRamCap - 44) * 1000ULL) / ((uint64_t)rate * 2ULL));   // sesi terbuka: durasi belum diketahui
  musKbps = 256; musSr = rate;
  musCoverReady = false; musCoverWant = false; musCoverNetWant = false; musCoverNetSeq++;
}

static void musHandleReq(uint8_t t, int32_t a, const char* s) {
  switch (t) {
    case 'p': musStartTrack((int)a, 2); break;
    case 'u':
      if (!musLoaded) { if (musNetMode && musNetCur >= 0) musStartNet(musNetCur, 3); else musStartTrack(musCur < 0 ? 0 : musCur, 3); }
      else { musPaused = !musPaused; musSendPause(musPaused); }
      break;
    case 'n': {
      if (musNetMode) { musStartNet(musNetNext(1, false), 1); break; }       // JAM_UI_V1
      int old = musCur, i = musNextIdx(1, false);
      if (i >= 0 && musStartTrack(i, 1) && musShufMode != 0) musHistPush(old);
      break;
    }
    case 'b':
      if (musNetMode) {                                                       // JAM_UI_V1
        if (musLoaded && musPlayedMs > 3000) musStartNet(musNetCur, 2); else musStartNet(musNetNext(-1, false), 2);
        break;
      }
      if (musLoaded && musPlayedMs > 3000) musStartTrack(musCur, 2);
      else { int i = musNextIdx(-1, false); if (i >= 0) musStartTrack(i, 2); }
      break;
    case 'v': {
      int v = (int)a; if (v < 0) v = 0; if (v > 127) v = 127;
      uint8_t b = (uint8_t)v;
      spkSetVolume(v);
      rpSend(Serial1, RP_VOLUME, &b, 1);
      break;
    }
    case 'w': musPlayWav(s); break;
    case 'R': musPlayRam(); break;               // VOICEAI_V1
    case 'J': musStartNet((int)a, 2); break;      // JAM_UI_V1: putar lagu online ke-a
    case 's':
      musWavMode = false;
      musNetMode = false;                         // JAM_UI_V1
      musEndCurrent(3);
      musLoaded = false; musStreaming = false;
      musCoverReady = false; musCoverWant = false; musCoverNetWant = false; musCoverNetSeq++;
      musCloseFile();
      spkStopPlay();
      rpSend(Serial1, RP_STOP, nullptr, 0);
      break;
    case 'a':
      musScanCount = 0; musScanning = true;
      if (musLoaded && !musPaused) { musPaused = true; musSendPause(true); }
      rpSend(Serial1, RP_SCAN, nullptr, 0);
      break;
    case 'c':
      musBtOn = true; // menyambung ke TWS = BT nyala (disimpan di musicLoopPoll)
      musConnecting = true; musConnectStart = millis();
      rpSend(Serial1, RP_CONNECT, (const uint8_t*)s, (uint16_t)strlen(s));
      break;
    case 'B': {                                   // saklar Bluetooth (Control Center)
      uint8_t m = a ? 1 : 0;
      rpSend(Serial1, RP_BTMODE, &m, 1);
      if (!m) musConnecting = false;
      break;
    }
    case 'r': musScanPlaylist(); break;
    case 'E': {                                   // mulai stream audio dari AVI (lihat musExtBegin)
      musCloseFile();
      spkStopPlay();                              // audio AVI selalu lewat CAM/Bluetooth; hentikan lagu speaker kalau ada
      musEndCurrent(3);
      musWavMode = false;
      musNetMode = false;                         // JAM_UI_V1
      musSeq++;
      uint8_t sq = musSeq;
      musCredit = 0; musSentSince = 0;
      rpSend(Serial1, RP_BEGIN, &sq, 1);
      musExt = true; musExtFinSent = false; musExtEndedFlag = false;
      musLoaded = true; musPaused = false; musEnded = false;
      musPlayedMs = 0; musStreaming = false; musFileDone = false;
      musDurMs = 0; musKbps = 0; musSr = 44100;
      musCoverReady = false; musCoverWant = false; musCoverNetWant = false; musCoverNetSeq++;
      musExtReady = true;
      break;
    }
    case '7': {                                   // VID_AUDIO_V1: ring -> speaker
      musCloseFile();
      spkStopPlay();
      for (int i = 0; i < 100 && spkSeenSeq != spkCmdSeq; i++) vTaskDelay(pdMS_TO_TICKS(5));
      musEndCurrent(3);
      musExt = false; musLoaded = false; musStreaming = false; musPaused = false;
      musWavMode = false; musNetMode = false;
      rpSend(Serial1, RP_STOP, nullptr, 0);
      musExtHead = 0; musExtTail = 0;
      spkSetVolume((int)musVol);
      spkRingRead = musRingPull;
      musExtReady = spkPlayRing();
      break;
    }
    case 'L': {                                   // minta CAM ganti baud link (a = baud). musTask = pengirim tunggal UART
      uint32_t b = (uint32_t)a;
      uint8_t pl[4] = { (uint8_t)b, (uint8_t)(b >> 8), (uint8_t)(b >> 16), (uint8_t)(b >> 24) };
      rpSend(Serial1, RP_CAM_BAUD, pl, 4);        // CAM menjawab RP_CAM_BAUDOK -> camRxFrame() memindahkan baud S3
      break;
    }
    case 'e':                                     // akhiri stream AVI
      musExt = false; musExtFinish = false; musExtReady = false;
      musLoaded = false; musStreaming = false; musPaused = false;
      rpSend(Serial1, RP_STOP, nullptr, 0);
      break;
    case 'q':                                     // pause/lanjut stream AVI (a: 1 = jeda)
      if (musExt && musLoaded) { musPaused = (a != 0); musSendPause(musPaused); }
      break;
    case 'k':                                     // tombol suka (toggle) untuk lagu terpilih
      if (musNetMode) break;                      // JAM_UI_V1: lagu online tidak ikut RYNE
      if (ryne && musCur >= 0) {
        bool on = !ryne->liked(musCur);
        ryne->like(musCur, on, millis());
        musLiked = on; musRyneDirty = true;
      }
      break;
    default: break;
  }
}

// ---- tombol earbuds (AVRCP) yang diteruskan CAM lewat RP_KEY ----
//  kode: 1 play, 2 pause/stop, 3 next, 4 prev, 5 vol+, 6 vol-, 7 volume absolut (arg 0..127)
static void musSetVol(int v);   // definisi di bagian UI di bawah
bool callKeyIncoming(); bool callKeyActive();                       // definisi di call_renphone.ino
void callKeyAnswer();   void callKeyReject();   void callKeyHangup();
static void musOnKey(uint8_t code, uint8_t arg) {
#if RP_AVRCP_CALL_KEYS
  {
    static uint32_t lastCallKeyMs = 0;
    bool inc = callKeyIncoming();
#if RP_AVRCP_CALL_HANGUP
    bool act = callKeyActive();
#else
    bool act = false;
#endif
    if (inc || act) {
      uint32_t nowMs = millis();
      if (nowMs - lastCallKeyMs < 1000UL) return;          // abaikan tekan ganda
      if (inc && (code == 1 || code == 2)) { lastCallKeyMs = nowMs; callKeyAnswer(); return; }
      if (inc && (code == 3 || code == 4)) { lastCallKeyMs = nowMs; callKeyReject(); return; }
#if RP_AVRCP_CALL_HANGUP
      if (act && (code == 1 || code == 2)) { lastCallKeyMs = nowMs; callKeyHangup(); return; }
#endif
    }
  }
#endif
  switch (code) {
    case 1: if (!musLoaded || musPaused) musPost('u', 0, nullptr); break;   // PLAY: hanya kalau sedang berhenti/jeda
    case 2: if (musLoaded && !musPaused) musPost('u', 0, nullptr); break;   // PAUSE/STOP: hanya kalau sedang main
    case 3: musPost('n', 0, nullptr); break;
    case 4: musPost('b', 0, nullptr); break;
    case 5: musSetVol((int)musVol + 8); break;
    case 6: musSetVol((int)musVol - 8); break;
    case 7: musSetVol((int)arg); break;
    default: break;
  }
}

// =====================================================================
//  TASK UTAMA LINK (core 0, stack PSRAM)
// =====================================================================
// Jaring pengaman link cepat (dipanggil tiap putaran musTask). App Kamera punya logika sendiri (camLinkTick) -> dilewati.
static void musFastTick() {
  if (camLinkBusy() || camBaudCur == RP_BAUD) return;
  uint32_t now = millis();
  if (camBaudSwitchedAt) {                           // baru pindah: harus ada frame valid dari CAM, kalau tidak mundur
    if (camLastRxMs > camBaudSwitchedAt + 200) { camBaudSwitchedAt = 0; musFastErr0 = musCamRxErr; musFastErrAt = now; }
    else if (now - camBaudSwitchedAt > 1500) {
      Serial1.updateBaudRate(RP_BAUD); camBaudCur = RP_BAUD; camBaudSwitchedAt = 0; musFastFailed = true;
      musToast(RPTR("Link cepat gagal, pakai 921k"));
    }
    return;
  }
  if (now - camLastRxMs > 1500) {                    // sudah terbukti jalan lalu sunyi (mis. CAM restart di baud awal)
    Serial1.updateBaudRate(RP_BAUD); camBaudCur = RP_BAUD; musFastFailed = true;
    return;
  }
  if (musFastOn && musCamRxErrOk) {                  // CAM menghitung frame rusak: kalau sering -> link cepat tidak bersih
    if (now - musFastErrAt >= 10000) { musFastErr0 = musCamRxErr; musFastErrAt = now; }
    else if ((uint16_t)(musCamRxErr - musFastErr0) >= MUS_FAST_ERR_MAX) {
      musFastFailed = true;
      uint8_t pl[4] = { (uint8_t)RP_BAUD, (uint8_t)(RP_BAUD >> 8), (uint8_t)(RP_BAUD >> 16), (uint8_t)(RP_BAUD >> 24) };
      rpSend(Serial1, RP_CAM_BAUD, pl, 4);
      musToast(RPTR("Link cepat tdk stabil, pakai 921k"));
      musFastErr0 = musCamRxErr; musFastErrAt = now;
    }
  }
}

static void musTask(void* arg) {
  RpParser P;
  bool prevAlive = false, prevBt = false;
  musScanPlaylist();

  for (;;) {
    // ---- 1. terima dari CAM ----
    // v-kamera: baca per BLOK (bukan per byte) -- di 2-3 Mbaud, Serial1.read() per byte menghabiskan CPU
    EXT_RAM_BSS_ATTR static uint8_t rxb[256];
    int avail = Serial1.available();
    while (avail > 0) {
     int got = Serial1.readBytes(rxb, avail > 256 ? 256 : avail);
     if (got <= 0) break;
     avail -= got;
     for (int bi = 0; bi < got; bi++) {
      int c = rxb[bi];
      musRxBytes++;
      if (!P.feed((uint8_t)c)) { musRxErr = P.errors; continue; }
      musRxFrames++;
      camNoteRx();   // frame valid dari CAM (dipakai verifikasi baud tinggi app Kamera)
      switch (P.type) {
        case RP_STATUS:
          if (P.len >= 13) {
            uint8_t fl = P.payload[0];
            musBtConn = (fl & 1) != 0;
            musCredit = (uint32_t)P.payload[3] | ((uint32_t)P.payload[4] << 8) |
                        ((uint32_t)P.payload[5] << 16) | ((uint32_t)P.payload[6] << 24);
            musSentSince = 0;
            musPlayedMs = (uint32_t)P.payload[8] | ((uint32_t)P.payload[9] << 8) |
                          ((uint32_t)P.payload[10] << 16) | ((uint32_t)P.payload[11] << 24);
            musLastStatusMs = millis();
            musCamSeq = P.payload[12];
            musCamAlive = true;
            if (P.len >= 21) {                         // status v3: ukuran ring + RAM CAM
              musRingKb    = (uint32_t)P.payload[17] | ((uint32_t)P.payload[18] << 8);
              musCamHeapKb = P.payload[19];
              musCamBlkKb  = P.payload[20];
            }
            if (P.len >= 23) { musCamRxErr = (uint32_t)P.payload[21] | ((uint32_t)P.payload[22] << 8); musCamRxErrOk = true; }   // status v4
            if (P.len >= 23 + MUS_NB) {                // status v5 (MUS_SPECTRUM_V1): 32 pita spektrum
              for (int i = 0; i < MUS_NB; i++) { uint8_t v = P.payload[23 + i]; if (v > musBandPk[i]) musBandPk[i] = v; }
              musBandAt = millis() | 1u;
            }
            {   // decoder CAM mati (alokasi Helix gagal) -> berhenti, jangan loncat2 lagu diam-diam
              bool de = (fl & 64) != 0;
              if (de && !musCamDecErr && musLoaded) {
                musCamDecErr = true;
                char tb[48];
                snprintf(tb, sizeof(tb), RPTR("Decoder CAM gagal (RAM %uK)"), (unsigned)musCamBlkKb);
                musToast(tb);
                musPost('s', 0, nullptr);
              }
              if (!de) musCamDecErr = false;
            }
            if (P.len >= 17 && ryne) {                 // energi & kecerahan audio (CAM v2)
              uint32_t en = (uint32_t)P.payload[13] | ((uint32_t)P.payload[14] << 8);
              uint32_t zc = (uint32_t)P.payload[15] | ((uint32_t)P.payload[16] << 8);
              if (en > 0) {
                float loud = log10f(1.f + (float)en) / 4.0792f; if (loud > 1.f) loud = 1.f;
                float br = (float)zc / 260.f; if (br > 1.f) br = 1.f;
                bool pl = (fl & 2) != 0 && musLoaded && !musPaused;
                musLoudNow = loud; musBrightNow = br; musLoudAt = millis() | 1u;   // MUS_SPECTRUM_V1 (cadangan CAM lama)
                ryne->onAudio(loud, br, pl, millis());
              }
            }
          }
          break;
        case RP_ENDED:
          if (P.len >= 1 && P.payload[0] == musSeq && musLoaded) musEnded = true;
          break;
        case RP_SCANRES:
          if (P.len >= 2 && musScanCount < MUS_SCAN_MAX) {
            int k = musScanCount;
            musScanRssi[k] = (int8_t)P.payload[0];
            int l = P.len - 1; if (l > 39) l = 39;
            memcpy(musScanName[k], P.payload + 1, l);
            musScanName[k][l] = 0;
            musScanCount = k + 1;
          }
          break;
        case RP_SCANDONE: musScanning = false; break;
        case RP_HELLO:
          if (P.len >= 2) {
            const char* nm = nullptr;
            switch (P.payload[1]) {            // kode esp_reset_reason()
              case 4: nm = "panic/crash"; break;
              case 5: nm = "watchdog int"; break;
              case 6: nm = "watchdog task"; break;
              case 7: nm = "watchdog"; break;
              case 9: nm = RPTR("brownout (daya)"); break;
              default: break;
            }
            if (nm) { snprintf(musRstMsg, sizeof(musRstMsg), "CAM restart: %s", nm); musRstAt = millis(); musToast(musRstMsg); }
          }
          musHello = true; break;
        case RP_KEY:      if (P.len >= 1) musOnKey(P.payload[0], P.len >= 2 ? P.payload[1] : 0); break;
        default: camRxFrame(P.type, P.payload, P.len); break;   // RP_CAM_* -> camera_renphone.ino
      }
     }
    }
    if (musCamAlive && millis() - musLastStatusMs > 1500) musCamAlive = false;
    musFastTick();
    {   // keepalive ke CAM (utk LED diagnosa CAM)
      static uint32_t lastPing = 0;
      uint32_t np = millis();
      if (np - lastPing >= 1000) { lastPing = np; rpSend(Serial1, RP_PING, nullptr, 0); }
    }

    // ---- 2. CAM baru nyala / baru terdeteksi -> kirim ulang volume ----
    if (musHello) {
      musHello = false;
      musFastFailed = false;                      // CAM baru boot (mungkin baru di-flash): boleh coba link cepat lagi
      if (musLoaded) { musLoaded = false; musStreaming = false; musExt = false; musNetBtHalt(false); musCloseFile(); musToast(RPTR("Modul BT restart")); }   // BT_NET_V1
      uint8_t v = (uint8_t)musVol; rpSend(Serial1, RP_VOLUME, &v, 1);
      if (!musBtOn) { uint8_t m = 0; rpSend(Serial1, RP_BTMODE, &m, 1); }
    } else if (musCamAlive && !prevAlive) {
      uint8_t v = (uint8_t)musVol; rpSend(Serial1, RP_VOLUME, &v, 1);
      if (!musBtOn) { uint8_t m = 0; rpSend(Serial1, RP_BTMODE, &m, 1); }
    }
    prevAlive = musCamAlive;

    // ---- 3. TWS putus -> jeda otomatis, lanjut otomatis pas nyambung lagi ----
    if (!musOutSpk && prevBt && !musBtConn && musLoaded && !musPaused) {
      musPaused = true; musSendPause(true); musResumeOnBt = true;
    }
    if (!prevBt && musBtConn && musResumeOnBt) {
      musResumeOnBt = false; musPaused = false; musSendPause(false);
    }
    prevBt = musBtConn;
    if (musConnecting && (musBtConn || millis() - musConnectStart > 12000)) musConnecting = false;

    // ---- 4. request dari UI ----
    MusReq rq;
    while (xQueueReceive(musQ, &rq, 0) == pdTRUE) musHandleReq(rq.t, rq.a, rq.s);

    if (musNetBt && mbFailF) {                    // BT_NET_V1: download lagu online gagal sebelum ada byte
      mbFailF = false;
      musNetBtHalt(false);
      musLoaded = false; musStreaming = false;
      rpSend(Serial1, RP_STOP, nullptr, 0);
      { char em[64]; snprintf(em, sizeof(em), "%s (%d)", RPTR("Stream online gagal"), (int)musNetErr); musToast(em); }
    }
    if (musOutSpk && musLoaded && !musExt) {      // output speaker: waktu putar & habis/gagal datang dari spkTask
      musPlayedMs = spkPlayedMs();
      if (spkTakePreempt()) { musLoaded = false; musStreaming = false; musWavMode = false; musToast(RPTR("Musik dihentikan (telepon)")); }
      else if (spkTakeFail()) { musLoaded = false; musStreaming = false; musWavMode = false; char em[64]; if (musNetMode) snprintf(em, sizeof(em), "%s (%d)", RPTR("Stream online gagal"), (int)musNetErr); musToast(musNetMode ? (const char*)em : RPTR("Speaker gagal dimulai")); }
      else if (spkTakeEnded()) musEnded = true;
    }
    if (musEnded && musWavMode) {                 // memo selesai: berhenti, JANGAN lanjut ke playlist
      musEnded = false; musWavMode = false; musLoaded = false; musStreaming = false;
      musCloseFile();
    }
    if (musEnded && musExt) {                     // audio AVI habis: berhenti, JANGAN lanjut ke playlist
      musEnded = false; musExt = false; musExtEndedFlag = true;
      musLoaded = false; musStreaming = false;
    }
    if (musEnded && musNetMode) {                 // JAM_UI_V1: lagu online habis -> berikutnya di daftar Jamendo
      musEnded = false;
      int nx = musNetNext(1, true);
      if (nx < 0 || !musStartNet(nx, 3)) { musLoaded = false; musStreaming = false; }
    }
    // ---- 5. lagu habis -> berikutnya ----
    if (musEnded) {
      musEnded = false;
      musEndCurrent(0);                            // habis alami = reward positif
      int old = musCur, i = musNextIdx(1, true);
      if (i >= 0) { if (musStartTrack(i, 3) && musShufMode != 0 && i != old) musHistPush(old); }
      else { musLoaded = false; musStreaming = false; musCloseFile(); }
    }

    // ---- 5b. RYNE: tick 2 Hz (vibe) + event volume/interaksi + simpan berkala ----
    {
      uint32_t nowT = millis();
      if (ryne && nowT - musTickMs >= 500) {
        musTickMs = nowT;
        if (musLastVolSeen < 0) musLastVolSeen = musVol;
        int dv = (int)musVol - musLastVolSeen;
        if (dv >= 4 || dv <= -4) { ryne->onVolume(dv, nowT); musLastVolSeen = musVol; }
        if (musUiTouch != musUiTouchSeen) { musUiTouchSeen = musUiTouch; ryne->onInteraction(nowT); }
        ryne->tick(nowT, musHourNow(), (int)musVol, (int)musRepeat, musLoaded && !musPaused);
        int top = ryne->vibeTop();
        musVibeIdx = top; musVibePct = (int)(ryne->pv[top] * 100.f + 0.5f);
        if (musRyneDirty && nowT - musRyneSaveMs > 15000
#if RP_LFX_LINK
            && !doomLfxMode
#endif
        ) {
          musRyneDirty = false; musRyneSaveMs = nowT; musRyneSave();
        }
      }
    }

#if RP_LFX_LINK
    if (!doomLfxMode)                 // VID_AUDIO_V1: jangan menyentuh SD (Luckfox) selagi link dipakai video
#endif
    musLyFsTick();   // LYRICS_V1: baca .lrc / cache, tulis cache

    // ---- 5c. cover art: dimuat SETELAH audio mulai mengalir (buffer CAM ~3 dtk PCM menutup jeda decode) ----
    if (musCoverWant && millis() - musCoverReqMs > 600) {
      musCoverWant = false;
      musLoadCover(musCoverPath);
    }

    // ---- 5d. COVER_NET_V1: cover lagu online. Minta setelah stream jalan 2,5 dtk (jangan rebut RAM/jaringan saat buffering),
    //          lalu decode hasil unduhan di sini (satu-satunya task yang memakai decoder cover) ----
    if (musCoverNetWant && musNetMode && musLoaded && millis() - musCoverReqMs > 2500) {
      musCoverNetWant = false;
      jamCoverRequest(musCoverNetUrl, musCoverNetSeq);
    }
    if (jamCvReady) {
      uint8_t* cb = jamCvBuf; uint32_t cl = jamCvLen; uint32_t cs = jamCvSeq;
      jamCvBuf = nullptr; jamCvReady = false;
      if (cb) {
        if (cs == musCoverNetSeq && musNetMode && musLoaded && musDecodeCoverBuf(cb, cl)) needRedraw = true;
        heap_caps_free(cb);
      }
    }

    // ---- 6a. stream AVI: ring PSRAM -> CAM (kredit sama spt streaming file) ----
    if ((musExt || (musNetBt && mbReady)) && !musExtFinSent && musExtRing) {   // BT_NET_V1: ring dipakai AVI *atau* lagu online
      uint32_t avail = musExtHead - musExtTail;
      int32_t freeEst = (int32_t)musCredit - (int32_t)musSentSince;
      int32_t need = MUS_CREDIT_MIN;
      if (musRingKb) { int32_t lim = (int32_t)(musRingKb * 1024 / 3); if (lim < need) need = lim; }
      if (avail > 0 && freeEst > need) {
        uint32_t n = avail > 4096 ? 4096 : avail;
        uint32_t t = musExtTail & (MUS_EXT_RING - 1);
        uint32_t first = MUS_EXT_RING - t; if (first > n) first = n;
        memcpy(musBlk, musExtRing + t, first);
        if (n > first) memcpy(musBlk + first, musExtRing, n - first);
        for (uint32_t off = 0; off < n; off += 1024) {
          uint32_t c = n - off; if (c > 1024) c = 1024;
          rpSend(Serial1, RP_DATA, musBlk + off, (uint16_t)c);
        }
        musSentSince += n;
        __sync_synchronize();
        musExtTail += n;
        vTaskDelay(1);
        continue;
      } else if (avail == 0 && musExtFinish) {
        rpSend(Serial1, RP_FINISH, nullptr, 0);
        musExtFinSent = true;
      }
    }

    // ---- 6. streaming file -> CAM (kredit dari status CAM) ----
    if (musStreaming && !musFileDone) {
      int32_t freeEst = (int32_t)musCredit - (int32_t)musSentSince;
      int32_t need = MUS_CREDIT_MIN;                 // ring CAM kecil (mis. 24KB tanpa PSRAM) -> ambang 24KB gak akan pernah tercapai
      if (musRingKb) { int32_t lim = (int32_t)(musRingKb * 1024 / 3); if (lim < need) need = lim; }
      if (freeEst > need) {
        int n = musBtReadBlk();
        if (n == -2) {                            // BT_FFAT_V1: worker FFat macet -> coba lagi, menyerah setelah 3x
          if (++musBtFfFail < 3) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }
          n = 0;
        } else musBtFfFail = 0;
        if (n == -4) { vTaskDelay(pdMS_TO_TICKS(8)); continue; }   // AI_STREAM_V1: menunggu potongan suara berikutnya dari AI
        if (n <= 0) {
          rpSend(Serial1, RP_FINISH, nullptr, 0);
          musFileDone = true; musStreaming = false;
          musCloseFile();
        } else {
          for (int off = 0; off < n; off += 1024) {
            int c = n - off; if (c > 1024) c = 1024;
            rpSend(Serial1, RP_DATA, musBlk + off, (uint16_t)c);
          }
          musSentSince += (uint32_t)n;
        }
        vTaskDelay(1);
        continue;
      }
    }
    vTaskDelay(camLinkBusy() ? 1 : pdMS_TO_TICKS(5));   // app Kamera terbuka: kuras buffer UART lebih sering
  }
}

// =====================================================================
//  START (lazy, pas app dibuka pertama kali)
// =====================================================================
static void musBegin() {
  if (musStarted) return;
  musStarted = true;
  musMtx = xSemaphoreCreateMutex();
  musFsInit();                                 // SPK_FFAT_V1: semaphore worker FFat (musfs.h)
  musQ = xQueueCreate(8, sizeof(MusReq));
  musBlk = (uint8_t*)heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!musBlk) musBlk = (uint8_t*)malloc(4096);
  {
    Preferences p; p.begin("music", true);
    musVol = p.getInt("vol", 80);
    musRepeat = p.getInt("rep", 0);
    musShufMode = p.getInt("smode", p.getBool("shuf", false) ? 1 : 0);
    musCur = p.getInt("cur", 0);
    musOutSpk = p.getBool("spk", false);
    musSkin = p.getInt("skin", 2);   // WINAMP_SKIN_V1
    if (musSkin < 0 || musSkin > 2) musSkin = 2;   // WINAMP_MODERN_V1
    if (musSkin) musSkinLast = musSkin;
    jamSetSource((uint8_t)p.getInt("jsrc", jamSrcDefault()));   // AUDIUS_V1
    eqPrefsLoad(p);   // MUS_EQ_V1
    p.end();
  }
  spkSetVolume(musVol);
  Serial1.setRxBufferSize(CAM_UART_RXBUF);   // 6144 (didefinisikan di camera_renphone.ino); 2048 terlalu kecil utk video di 2-3 Mbaud
  Serial1.begin(RP_BAUD, SERIAL_8N1, MUS_UART_RX, MUS_UART_TX);

  const uint32_t stackBytes = 12288;
  if (!musTaskStack)
    musTaskStack = (StackType_t*)heap_caps_aligned_alloc(16, stackBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (musTaskStack) {
    musTaskHandle = rpCreateStaticPinned(musTask, "musTask", stackBytes, NULL, 3,
                                                  musTaskStack, &musTaskTCB, 0);
  } else {
    xTaskCreatePinnedToCore(musTask, "musTask", stackBytes, NULL, 3, &musTaskHandle, 0);
  }
}

// =====================================================================
//  API AUDIO EKSTERNAL -- dipakai pemutar AVI (avi_renphone.ino)
//  Dipanggil dari loop utama (bukan dari musTask). Tipe sederhana saja
//  (aturan auto-prototype arduino-cli, lihat catatan di atas).
// =====================================================================
bool btCcEnabled();   // definisi di bawah (API tombol BT Control Center)
// 0 = siap | 1 = BT dimatikan | 2 = modul CAM tdk terdeteksi | 3 = TWS belum terhubung | 4 = RAM kurang
// minta link cepat (hanya kalau pemutar AVI meminta lewat musExtFastLink). Dipanggil dari thread utama; CAM firmware lama
// tidak menjawab -> timeout 600 ms sekali saja, lalu ditandai gagal (tetap 921600, audio normal).
static void musFastEnsure() {
#if MUS_FAST_BAUD
  if (!musFastOn || musFastFailed || camLinkBusy() || camBaudCur != RP_BAUD) return;
  musPost('L', (int32_t)MUS_FAST_BAUD, nullptr);
  uint32_t t0 = millis();
  while (camBaudCur == RP_BAUD && millis() - t0 < 600) delay(5);
  if (camBaudCur == RP_BAUD) { musFastFailed = true; Serial.println("[MUS] CAM tak menjawab RP_CAM_BAUD (firmware lama?) -> tetap 921600"); }
  else { musFastErr0 = musCamRxErr; musFastErrAt = millis(); Serial.printf("[MUS] link audio %lu baud\n", (unsigned long)camBaudCur); delay(30); }
#endif
}
void (*musExtWaitHook)() = nullptr;   // AVI_LOADER_V1: app Video memutar animasi loading selama tunggu BT
int musExtBegin() {
  btCcEnabled();                                   // muat saklar BT dari NVS (kalau belum)
  musBegin();                                      // nyalakan link ke CAM kalau belum (no-op kalau sudah)
  if (!musBtOn) return 1;
  uint32_t t0 = millis();
  while (millis() - t0 < 2500 && !(musCamAlive && musBtConn)) { if (musExtWaitHook) musExtWaitHook(); delay(10); }
  if (!musCamAlive) return 2;
  if (!musBtConn)   return 3;
  musFastEnsure();                                 // no-op kalau tdk diminta AVI / sudah cepat / pernah gagal
  if (!musExtRing) {
    musExtRing = (uint8_t*)heap_caps_malloc(MUS_EXT_RING, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!musExtRing) return 4;
  }
  musNetBtHalt(true);                              // BT_NET_V1: ring dipakai bersama; pastikan task download lepas dulu
  musExtHead = 0; musExtTail = 0;
  musExtFinish = false; musExtFinSent = false; musExtEndedFlag = false; musExtReady = false;
  musPost('E', 0, nullptr);
  t0 = millis();
  while (!musExtReady && millis() - t0 < 1500) { if (musExtWaitHook) musExtWaitHook(); delay(5); }
  return musExtReady ? 0 : 2;
}
// dipanggil dari UI thread (callEnsureInit): nyalakan link ke CAM di luar callTask (stack PSRAM, tak boleh sentuh NVS)
void musExtPrepare() { btCcEnabled(); musBegin(); }
bool musExtLinkUp()  { return musStarted; }
uint32_t musExtFree() {
  return MUS_EXT_RING - (musExtHead - musExtTail);
}
// tulis byte MP3 ke ring; return jumlah byte yg DITERIMA (bisa < n kalau ring penuh)
uint32_t musExtWrite(const uint8_t* d, uint32_t n) {
  if (!musExtRing) return 0;
  uint32_t fr = MUS_EXT_RING - (musExtHead - musExtTail);
  if (n > fr) n = fr;
  uint32_t t = musExtHead & (MUS_EXT_RING - 1);
  uint32_t first = MUS_EXT_RING - t; if (first > n) first = n;
  memcpy(musExtRing + t, d, first);
  if (n > first) memcpy(musExtRing, d + first, n - first);
  __sync_synchronize();
  musExtHead += n;
  return n;
}
void musExtFinishStream() { musExtFinish = true; }    // semua byte audio sudah ditulis
bool musExtActive()       { return musExt; }
bool musExtEnded()        { return musExtEndedFlag; }
// posisi putar audio di sisi CAM (ms), diinterpolasi antar status 40ms. 0 = belum mulai / bukan sesi ini.
uint32_t musExtClockMs() {
  if (!musExt || musCamSeq != musSeq) return 0;
  uint32_t base = musPlayedMs;
  if (musPaused) return base;
  uint32_t age = millis() - musLastStatusMs;
  if (age > 120) age = 120;
  return base + age;
}
// VID_AUDIO_V1: 0 = tanpa suara, 1 = TWS, 2 = speaker (ikut pilihan output di app Musik)
int vidAudOpen() {
  btCcEnabled(); musBegin();
  if (!musOutSpk) return musExtBegin() == 0 ? 1 : 0;
  if (!musExtRing) musExtRing = (uint8_t*)heap_caps_malloc(MUS_EXT_RING, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!musExtRing) return 0;
  musNetBtHalt(true);
  musExtReady = false;
  musPost('7', 0, nullptr);
  uint32_t t0 = millis();
  while (!musExtReady && millis() - t0 < 1500) delay(5);
  return musExtReady ? 2 : 0;
}
void ccVolSync();   // didefinisikan di bawah
// LFX_SND_V1: PCM live dari doom di Luckfox (mono s16) -> speaker. Ring + task kecil di core 0 supaya loop terima video
// tidak pernah tertahan tulisan I2S. spkLiveWrite memakai timeout pendek: kalau DMA penuh, sisa sampel dibuang.
#define DPCM_RING 8192   // sampel (pangkat dua, ~0,7 dtk)
static int16_t* dpcmRing = nullptr;
static volatile uint32_t dpcmHead = 0, dpcmTail = 0;
static volatile bool dpcmRun = false, dpcmDone = true;
static void dpcmTask(void*) {
  static EXT_RAM_BSS_ATTR int16_t tmp[512];
  int idle = 0;
  while (dpcmRun) {
    const uint32_t h = dpcmHead, t = dpcmTail, avail = h - t;
    if (avail < 128) {
      vTaskDelay(pdMS_TO_TICKS(5));
      if (++idle >= 6) { memset(tmp, 0, 128 * 2); spkLiveWrite(tmp, 128); idle = 0; }   // sepi: tulis hening supaya DMA tidak mengulang suara terakhir
      continue;
    }
    idle = 0;
    const int n = avail > 512 ? 512 : (int)avail;
    for (int i = 0; i < n; i++) tmp[i] = dpcmRing[(t + (uint32_t)i) & (DPCM_RING - 1)];
    dpcmTail = t + (uint32_t)n;
    spkLiveWrite(tmp, n);
  }
  dpcmDone = true;
  vTaskDelete(NULL);
}
// DOOM_TWS_V1: suara Doom ke TWS lewat CAM (jalur yang sama dgn telepon: header WAV -> CAM resample 44,1 kHz stereo -> A2DP).
#ifndef DOOM_TWS
#define DOOM_TWS 1
#endif
#ifndef DOOM_TWS_PREFILL
#define DOOM_TWS_PREFILL 16384     // byte PCM 44,1 kHz stereo di CAM sebelum mulai diputar (~93 ms). Kecil = cepat, tapi gampang putus
#endif
#ifndef DOOM_TWS_BACKLOG_HI
#define DOOM_TWS_BACKLOG_HI 300    // ms: antrean di CAM lebih dari ini -> buang paket baru
#endif
#ifndef DOOM_TWS_BACKLOG_LO
#define DOOM_TWS_BACKLOG_LO 150    // ms: di bawah ini -> terima lagi
#endif
#ifndef RP_PREFILL
#define RP_PREFILL 'Y'
#endif
void musExtEnd();                  // didefinisikan di bawah
static bool dpcmBt = false, dpcmBtDrop = false;
static uint32_t dpcmBtSent = 0, dpcmBtRate = 11025;   // dpcmBtSent = sampel yang SUDAH masuk ring musExt
static void dpcmWavHdr(uint8_t* h, uint32_t sr) {     // 44 byte, PCM16 mono; CAM mengabaikan panjang data
  static const uint8_t T[44] = { 'R','I','F','F', 0xF0,0xFF,0xFF,0x7F, 'W','A','V','E', 'f','m','t',' ', 16,0,0,0, 1,0, 1,0,
                                 0,0,0,0, 0,0,0,0, 2,0, 16,0, 'd','a','t','a', 0xD0,0xFF,0xFF,0x7F };
  memcpy(h, T, 44);
  const uint32_t br = sr * 2u;
  for (int i = 0; i < 4; i++) { h[24 + i] = (uint8_t)(sr >> (8 * i)); h[28 + i] = (uint8_t)(br >> (8 * i)); }
}
bool doomPcmOpen(uint32_t sr) {
  if (dpcmRun || dpcmBt) return true;
#if DOOM_TWS
  if (!musOutSpk && musBtOn && !musExt) {          // Output = Bluetooth: coba TWS dulu; gagal -> jatuh ke speaker di bawah
    btCcEnabled(); musBegin();
    const int rc = musExtBegin();                  // tunggu link CAM + TWS (maks ~2,5 dtk, sama spt video)
    if (rc == 0) {
      uint8_t pf[2] = { (uint8_t)(DOOM_TWS_PREFILL & 0xFF), (uint8_t)(DOOM_TWS_PREFILL >> 8) };
      rpSend(Serial1, RP_PREFILL, pf, 2);          // CAM lama mengabaikan ini (prefill bawaan 32 KB)
      uint8_t hdr[44];
      dpcmWavHdr(hdr, sr);
      musExtWrite(hdr, 44);
      dpcmBtSent = 0; dpcmBtDrop = false; dpcmBtRate = sr ? sr : 11025; dpcmBt = true;
      return true;
    }
    if (rc == 2) musExtEnd();                      // 'E' sempat terkirim tapi CAM tidak menjawab: bersihkan
  }
#endif
  if (!dpcmRing) dpcmRing = (int16_t*)heap_caps_malloc(DPCM_RING * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!dpcmRing) return false;
  ccVolSync();                                   // volume speaker = slider Volume (musik belum pernah dibuka: baca dari NVS)
  if (!spkLiveBegin(sr)) return false;
  dpcmHead = dpcmTail = 0; dpcmRun = true; dpcmDone = false;
  if (xTaskCreatePinnedToCore(dpcmTask, "doompcm", 4096, nullptr, 2, nullptr, 0) != pdPASS) { dpcmRun = false; dpcmDone = true; spkLiveEnd(); return false; }
  return true;
}
void doomPcmPush(const int16_t* p, int n) {
#if DOOM_TWS
  if (dpcmBt) {                                    // DOOM_TWS_V1: TWS lewat CAM
    if (n <= 0) return;
    if (!musExtActive()) { dpcmBt = false; return; }   // CAM restart / TWS putus: Doom lanjut tanpa suara (sama spt telepon)
    const uint32_t played = musExtClockMs();       // ms yang sudah diputar CAM; 0 = belum mulai
    if (played) {
      const int backlog = (int)((uint64_t)dpcmBtSent * 1000u / dpcmBtRate) - (int)played;
      if (backlog > DOOM_TWS_BACKLOG_HI) dpcmBtDrop = true;
      else if (backlog < DOOM_TWS_BACKLOG_LO) dpcmBtDrop = false;
    }
    if (dpcmBtDrop) return;
    dpcmBtSent += musExtWrite((const uint8_t*)p, (uint32_t)n * 2u) / 2u;   // ring penuh: yang kelebihan dibuang
    return;
  }
#endif
  if (!dpcmRun || !dpcmRing || n <= 0) return;
  const uint32_t h = dpcmHead, t = dpcmTail, space = DPCM_RING - (h - t);
  if ((uint32_t)n > space) n = (int)space;       // penuh: buang yang baru (latensi tetap rendah)
  for (int i = 0; i < n; i++) dpcmRing[(h + (uint32_t)i) & (DPCM_RING - 1)] = p[i];
  dpcmHead = h + (uint32_t)n;
}
void doomPcmClose() {
#if DOOM_TWS
  if (dpcmBt) {                                    // DOOM_TWS_V1
    dpcmBt = false;
    musExtEnd();
    uint8_t pf[2] = { 0, 0 };                      // 0 = kembali ke prefill bawaan CAM
    rpSend(Serial1, RP_PREFILL, pf, 2);
    return;
  }
#endif
  if (!dpcmRun) return;
  dpcmRun = false;
  while (!dpcmDone) vTaskDelay(pdMS_TO_TICKS(5));
  spkLiveEnd();
}
uint32_t vidAudClock(int out) { return out == 1 ? musExtClockMs() : out == 2 ? spkPlayedMs() : 0; }
void vidAudPause(int out, bool p) { if (out == 1) musExtPause(p); else if (out == 2) spkSetPause(p); }
void vidAudClose(int out) {
  if (out == 1) musExtEnd();
  else if (out == 2) spkStopPlay();
}
// Pemutar AVI: true = minta link cepat utk sesi ini (dieksekusi di musExtBegin pertama; seek tidak menegosiasi ulang),
// false = sesi selesai -> turunkan lagi ke RP_BAUD (musTask memprosesnya SETELAH 'e'/RP_STOP, urutan antrean terjaga).
void musExtFastLink(bool on) {
  musFastOn = on;
  if (!on && musStarted && camBaudCur != RP_BAUD && !camLinkBusy()) musPost('L', (int32_t)RP_BAUD, nullptr);
}
void musExtPause(bool p) { musPost('q', p ? 1 : 0, nullptr); }
void musExtEnd()         { musPost('e', 0, nullptr); }
// volume (0..127) utk pemutar AVI: sama dgn slider app Musik (musVol), langsung dikirim ke CAM lewat musTask
int  musExtGetVol()      { return musVol; }
void musExtSetVol(int v) { musSetVol(v); musPost('v', musVol, nullptr); }

// CC_VOL_V1: slider Volume di Control Center. Nilai = musVol (0..127), SAMA dgn slider app Musik / pemutar video / telepon.
// Musik belum pernah dibuka (musStarted=false): musVol belum terisi dari NVS -> ccVolSync() membacanya, ccVolSet() langsung
// memasang gain speaker, ccVolCommit() menyimpan ke NVS (saat jari lepas). Kalau musik sudah jalan: musTask yg mengurus.
int  ccVolGet() { return (int)musVol; }
void ccVolSync() {
  if (musStarted) return;
  Preferences p; p.begin("music", true);
  musVol = p.getInt("vol", 80);
  p.end();
  spkSetVolume((int)musVol);
}
void ccVolSet(int v) {
  musSetVol(v);
  if (musStarted) musPost('v', musVol, nullptr);
  else spkSetVolume((int)musVol);
}
void ccVolCommit() {
  if (musStarted) return;   // sudah dijalankan musicLoopPoll (musPrefsDirty)
  Preferences p; p.begin("music", false);
  p.putInt("vol", (int)musVol);
  p.end();
  musPrefsDirty = false;
}

// =====================================================================
//  BT_NET_V1 -- download lagu online -> ring PSRAM (dipompa musTask ke CAM -> TWS)
//  Task ini satu-satunya yang menyentuh koneksi HTTP-nya; ring di-reset OLEH TASK INI
//  setelah koneksi terbuka (musTask tidak memompa selama mbReady == false).
//  Tag ID3v2 di awal file dibuang (cover JPEG di dalamnya bikin decoder CAM kerja sia-sia).
// =====================================================================
static void mbTaskFn(void* arg) {
  uint8_t* buf = (uint8_t*)heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) { mbFailF = true; mbTaskH = nullptr; vTaskDelete(nullptr); return; }
  HTTPClient*       http  = nullptr;
  WiFiClientSecure* sec   = nullptr;
  WiFiClient*       plain = nullptr;
  WiFiClient*       str   = nullptr;
  int32_t  len = -1;
  uint32_t got = 0, pushed = 0, skipLeft = 0, lastRx = 0;
  int      st = 0;                                  // 0 diam | 1 baca 10 byte pertama | 2 lompati ID3 | 3 alirkan ke ring
  uint8_t  hdr[10]; int hn = 0;
  uint32_t seen = mbCmdSeq;
  char     url[256];

  auto closeAll = [&]() {
    if (http)  { http->end(); delete http; http = nullptr; }
    if (sec)   { sec->stop(); delete sec; sec = nullptr; }
    if (plain) { plain->stop(); delete plain; plain = nullptr; }
    str = nullptr; st = 0; mbIdle = true;
  };
  auto enterStream = [&](bool writeHdr) {
    if (seen != mbCmdSeq) return;                   // dibatalkan: loop atas menangani perintah baru
    musExtHead = 0; musExtTail = 0; musExtFinish = false; musExtFinSent = false;
    __sync_synchronize();
    mbReady = true;                                 // mulai sekarang musTask boleh memompa
    st = 3;
    if (writeHdr) { musExtWrite(hdr, 10); pushed += 10; }
  };

  for (;;) {
    if (seen != mbCmdSeq) {                         // ---- perintah baru dari musTask ----
      seen = mbCmdSeq;
      closeAll();
      if (mbUrlOk) {
        strncpy(url, mbUrl, sizeof(url) - 1); url[sizeof(url) - 1] = 0;
        __sync_synchronize();
        if (!mbUrlOk) continue;                     // URL sedang ditulis ulang -> tunggu perintah berikutnya
        mbIdle = false;
        bool ok = false;
        musNetErr = 0;   // STREAM_ERR_V1
        if (WiFi.status() == WL_CONNECTED) {
          bool tls = (strncmp(url, "https", 5) == 0);
          http = new HTTPClient();
          if (tls) { sec = new WiFiClientSecure(); sec->setInsecure(); } else { plain = new WiFiClient(); }
          WiFiClient& c = tls ? (WiFiClient&)*sec : *plain;
          http->setConnectTimeout(10000); http->setTimeout(8000);
          http->setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
          http->setReuse(false);
          if (http->begin(c, url)) { musNetErr = http->GET(); ok = (musNetErr == 200); }
          Serial.printf("[stream] BT kode=%d heapInt=%u\n", (int)musNetErr,
                        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
          if (ok) { str = http->getStreamPtr(); len = http->getSize(); got = 0; }
        }
        if (seen != mbCmdSeq) { closeAll(); continue; }   // dibatalkan saat membuka koneksi
        if (!ok || !str) { closeAll(); mbFailF = true; continue; }
        st = 1; hn = 0; pushed = 0; skipLeft = 0; lastRx = millis();
      }
    }
    if (st == 0) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }

    size_t want = 4096;
    if (st == 1) want = (size_t)(10 - hn);
    else if (st == 2) want = skipLeft > 4096 ? 4096 : (size_t)skipLeft;
    else {
      uint32_t fr = musExtFree();
      if (fr < 2048) { lastRx = millis(); vTaskDelay(pdMS_TO_TICKS(10)); continue; }   // ring penuh (jeda / CAM belum minta): jangan hitung sbg macet
      if (want > fr) want = fr;
    }

    int r;                                          // >0 byte | 0 belum ada data | -1 selesai/putus/macet
    {
      int av = str->available();
      if (len > 0 && got >= (uint32_t)len) r = -1;
      else if (av > 0) {
        if ((size_t)av < want) want = (size_t)av;
        r = str->readBytes(buf, want);
        if (r > 0) got += (uint32_t)r; else r = 0;
      }
      else if (!str->connected()) r = -1;
      else r = 0;
    }
    if (r == 0) {
      if (millis() - lastRx > 8000) r = -1;         // macet 8 dtk = anggap putus
      else { vTaskDelay(pdMS_TO_TICKS(5)); continue; }
    }
    if (seen != mbCmdSeq) continue;                 // dibatalkan: loop atas menutup & mengganti sesi

    if (r < 0) {
      if (st == 3 && pushed > 0) musExtFinish = true;   // selesai (atau putus di tengah): habiskan yg sudah masuk ring
      else mbFailF = true;                              // belum ada byte audio sama sekali
      closeAll();
      continue;
    }
    lastRx = millis();

    if (st == 1) {
      memcpy(hdr + hn, buf, (size_t)r); hn += r;
      if (hn >= 10) {
        if (hdr[0] == 'I' && hdr[1] == 'D' && hdr[2] == '3') {
          skipLeft = ((uint32_t)(hdr[6] & 0x7F) << 21) | ((uint32_t)(hdr[7] & 0x7F) << 14) |
                     ((uint32_t)(hdr[8] & 0x7F) << 7)  |  (uint32_t)(hdr[9] & 0x7F);
          if (hdr[5] & 0x10) skipLeft += 10;        // ada footer ID3
          if (skipLeft) st = 2; else enterStream(false);
        } else {
          enterStream(true);                        // bukan ID3: 10 byte tadi sudah audio, ikutkan
        }
      }
      continue;
    }
    if (st == 2) {
      skipLeft -= (uint32_t)r;
      if (skipLeft == 0) enterStream(false);
      continue;
    }
    uint32_t w = 0;                                 // st == 3
    while (w < (uint32_t)r && seen == mbCmdSeq) {
      uint32_t k = musExtWrite(buf + w, (uint32_t)r - w);
      w += k;
      if (!k) vTaskDelay(pdMS_TO_TICKS(10));
    }
    pushed += w;
  }
}
static bool mbEnsureTask() {
  if (mbTaskH) return true;
  const uint32_t sb = 16384;                        // handshake TLS butuh stack besar (di PSRAM, seperti spkTask)
  if (!mbStack) mbStack = (StackType_t*)heap_caps_aligned_alloc(16, sb, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (mbStack) mbTaskH = rpCreateStaticPinned(mbTaskFn, "mbNetTask", sb, NULL, 3, mbStack, &mbTCB, 0);
  else         xTaskCreatePinnedToCore(mbTaskFn, "mbNetTask", sb, NULL, 3, &mbTaskH, 0);
  return mbTaskH != nullptr;
}
// dipanggil dari musTask (musStartNet) saat output = BT. Return false = gagal mulai (RAM / task).
static bool musNetBtStart(const char* url) {
  if (!url || !url[0]) return false;
  if (!musExtRing) {
    musExtRing = (uint8_t*)heap_caps_malloc(MUS_EXT_RING, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!musExtRing) return false;
  }
  if (!mbEnsureTask()) return false;
  musNetBt = true; mbReady = false; mbFailF = false; mbUrlOk = false;
  musExtFinish = false; musExtFinSent = false;
  strncpy(mbUrl, url, sizeof(mbUrl) - 1); mbUrl[sizeof(mbUrl) - 1] = 0;
  __sync_synchronize();
  mbUrlOk = true;
  __sync_synchronize();
  mbCmdSeq++;
  return true;
}

// =====================================================================
//  HOOK DARI phone.ino
// =====================================================================
void musicEnter() {
  musBegin();
  musPage = 0;
  musPtrMode = 0; musPressRow = -1; musPressCtl = 0; musLsGlide = false; musLsFrac = 0;   // MUS_UX_V1
  musWaLastCur = -2; musWaGlide = false; musWaPress = 0;   // WINAMP_SKIN_V1
  if (musListCount() == 0) musPost('r', 0, nullptr);
}
static void musGlassFree();   // MUS_GLASS_V2
void musicExit() { musGlassFree(); }

// ---- API untuk tombol Bluetooth di Control Center (dipanggil dari loop utama, bukan task) ----
bool btCcEnabled() {
  if (!musBtOnLoaded) {
    musBtOnLoaded = true;
    Preferences p; p.begin("music", true);
    musBtOn = p.getBool("bton", true);
    p.end();
#if RP_AVRCP_CALL_KEYS
    musBegin();                 // link ke CAM hidup sejak boot supaya tombol earbuds bisa angkat telepon
#else
    if (!musBtOn) musBegin();   // link harus hidup supaya CAM diberi tahu BT mati setelah boot
#endif
  }
  return musBtOn;
}
bool btCcConnected() { return musStarted && musBtOn && musBtConn; }

// ---- API untuk widget musik di Home & Lock Screen (dipanggil dari loop utama) ----
bool homeMusStarted() { return musStarted; }
bool homeMusLoaded()  { return musStarted && musLoaded; }
bool homeMusPlaying() { return musStarted && musLoaded && !musPaused; }
// HOME_MUS_TIME_V1: teks waktu untuk kartu musik Home. mode 0 = "1:23 / 3:45", 1 = "Dijeda 1:23", 2 = "1:23" saja
bool homeMusTimeStr(char* out, int cap, int mode) {
  if (!musStarted || !musLoaded || musDurMs == 0) return false;
  char a[12], b[12];
  musFmtTime(a, musPlayedMs); musFmtTime(b, musDurMs);
  if (mode == 1) snprintf(out, cap, RPTR("Dijeda %s"), a);
  else if (mode == 2) snprintf(out, cap, "%s", a);
  else snprintf(out, cap, "%s / %s", a, b);
  return true;
}
float homeMusProgress() {
  if (!musStarted || !musLoaded || musDurMs == 0) return 0.0f;
  float p = (float)musPlayedMs / (float)musDurMs;
  return p < 0.0f ? 0.0f : (p > 1.0f ? 1.0f : p);
}
void homeMusTitle(char* out, int cap) {
  if (!musStarted) { strncpy(out, RPTR("Musik"), cap - 1); out[cap - 1] = 0; return; }
  if (musNetMode) { strncpy(out, musNetTitle, cap - 1); out[cap - 1] = 0; return; }   // JAM_UI_V1
  musGetTitle(out, cap, musCur);
}
void homeMusToggle() { if (musStarted) musPost('u', 0, nullptr); }
void homeMusNext()   { if (musStarted) musPost('n', 0, nullptr); }

// SYSUI_DI_MUSIC_V1: pil Dynamic Island sebentar saat lagu GANTI (judul + cover mini). Dipanggil dari featuresLoopPoll()
// (dibatasi tiap 300 ms). Tidak dicatat ke Notification Shade (lewat diShowNow, bukan diNotify). Ketuk pil = buka Musik.
// Tidak muncul saat layar Musik terbuka, terkunci / AOD, Control Center terbuka, pil sedang dipakai event lain,
// atau terkena jeda mode senyap (diSenyapAllow). Minimal 2,5 dtk antar pil.
static uint32_t sysMusKey() {
  if (musNetMode) {                                   // lagu online: identitas = hash judul
    uint32_t h = 2166136261u;
    for (const char* p = musNetTitle; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    return h ^ 0x5A5A0000u;
  }
  return (uint32_t)musCur + 1u;                       // lagu lokal: nomor di playlist
}
void sysMusDiPoll() {
  static unsigned long lastPoll = 0, lastShow = 0;
  static uint32_t lastKey = 0;
  static bool lastLoaded = false;
  unsigned long now = millis();
  if (now - lastPoll < 300UL) return;
  lastPoll = now;
  if (!(musStarted && musLoaded)) { lastLoaded = false; return; }
  uint32_t k = sysMusKey();
  bool changed = !lastLoaded || k != lastKey;
  lastLoaded = true; lastKey = k;
  if (!changed) return;
  if (lastShow && now - lastShow < 2500UL) return;
  if (locked || aodActive || homeAodActive || controlCenterOpen) return;
  if (curScreen() == SCR_MUSIC) return;
  if (diTargetState != DI_IDLE) return;
  if (!diSenyapAllow('m', false)) return;             // taruh paling akhir: efek samping = mencatat waktu pil terakhir
  char t[48]; homeMusTitle(t, sizeof(t));
  diShowNow('m', String(t), T().accent, 2600, false, "");
  diMusCover = true;                                  // setelah diShowNow (yg mereset flag ini)
  diLink(SCR_MUSIC);
  lastShow = now;
}
void btCcToggle() {
  bool wasStarted = musStarted;
  btCcEnabled();                 // pastikan nilai tersimpan sudah ter-load
  musBegin();                    // nyalakan link ke CAM kalau belum (no-op kalau sudah)
  musBtOn = !musBtOn;
  { Preferences p; p.begin("music", false); p.putBool("bton", musBtOn); p.end(); }
  musPost('B', musBtOn ? 1 : 0, nullptr);
  if (wasStarted && !musCamAlive) showToast(RPTR("Modul BT tidak terdeteksi"));
  else showToast(musBtOn ? RPTR("Bluetooth aktif") : RPTR("Bluetooth mati"));
}

static bool waScrolling = false;   // SCROLL_TEKS_V1
// dipanggil TERUS dari loop() utama (murah kalau app belum pernah dibuka)
void musicLoopPoll() {
  if (!musStarted) return;
  uint32_t now = millis();
  bool onScr = (curScreen() == SCR_MUSIC);
  {   // progres kartu musik di Home/Lock tetap jalan: redraw 1x/detik selagi lagu main
    static uint32_t lastWidgetMs = 0;
    if ((curScreen() == SCR_HOME || locked) && musLoaded && !musPaused && now - lastWidgetMs >= 1000
        // MUS_SCROLL_V1: frame penuh di tengah scroll membuang cache Home -> tersendat
        && !(curScreen() == SCR_HOME && !locked && (wasTouched || homeScrollSpringing || fabsf(homeScrollVel) >= 0.04f))) {
      lastWidgetMs = now; needRedraw = true;
    }
  }

  if (onScr) musLsGlideTick(now);                // MUS_UX_V1: daftar meluncur setelah jari diangkat
  if (onScr || (acpLyricOn && musLoaded && !musPaused)) musLyPoll(now);   // LYRICS_V1 + PETLYRIC_V1
  if (jamTakeDone()) {                           // JAM_UI_V1: pencarian online selesai
    int jr = jamLastResult();
    if (onScr && jr < 0) {                       // AUDIUS_V1: nama sumber ikut pesan
      static char em[40]; snprintf(em, sizeof(em), RPTR("Gagal ambil data %s"), jamSrcName());
      showToast(jr == -1 ? RPTR("WiFi belum terhubung") : (jr == -3 ? RPTR("RAM tidak cukup") : em));
    }
    needRedraw = true;
  }
  if (musMsgPending) {
    musMsgPending = false;
    if (onScr || musLoaded) showToast(musMsg);
    needRedraw = true;
  }
  static bool prevConn = false;
  if (musBtConn != prevConn) {
    prevConn = musBtConn;
    if (musBtConn) {                             // tersambung = BT pasti nyala -> samakan & simpan
      Preferences bp; bp.begin("music", true); bool saved = bp.getBool("bton", true); bp.end();
      if (!saved) { Preferences bw; bw.begin("music", false); bw.putBool("bton", true); bw.end(); }
      musBtOn = true; musBtOnLoaded = true;
    }
    if (onScr || musLoaded) showToast(musBtConn ? RPTR("TWS terhubung") : RPTR("TWS terputus"));
    needRedraw = true;
  }
  // volume: kirim ke CAM maks tiap 60 ms (slider di-drag banyak event)
  static int lastSentVol = -1;
  static uint32_t lastVolMs = 0;
  if (musVol != lastSentVol && now - lastVolMs > 60) {
    musPost('v', musVol, nullptr);
    lastSentVol = musVol; lastVolMs = now;
  }
  // kadensi redraw: animasi (cover/equalizer/gulir judul) butuh ~10 fps
  static uint32_t lastRd = 0;
  uint32_t iv = 500;
  if (onScr) {
    if (musPage == 0)      iv = waScrolling ? 28 : 100;   // SCROLL_TEKS_V1
    else if (musPage == 5) iv = (musLoaded && !musPaused) ? 70 : 500;   // MUS_COVER_V2 (piringan berputar)
    else if (musPage == 6) iv = lyAnimating ? 40 : ((musLoaded && !musPaused) ? 100 : 400);   // LYRICS_V1: mulus saat bergulir, hemat saat diam
    else if (musPage == 1) iv = (musLoaded && !musPaused) ? 150 : 500;
    else if (musPage == 4) iv = (jamBusy() || (musLoaded && !musPaused) || (kbVisible && kbTarget == &musJamQuery)) ? 150 : 500;   // JAM_UI_V1
    else                   iv = (musScanning || musConnecting) ? 100 : 500;
  }
  if (onScr && now - lastRd >= iv) { lastRd = now; needRedraw = true; waScrolling = false; }
  if (musPrefsDirty && now - musPrefsMs > 1500) {
    musPrefsDirty = false;
    Preferences p; p.begin("music", false);
    p.putInt("vol", musVol); p.putInt("rep", musRepeat);
    p.putInt("smode", musShufMode); p.putInt("cur", musCur);
    p.putBool("spk", musOutSpk);
    p.putInt("skin", musSkin);   // WINAMP_SKIN_V1
    p.putInt("jsrc", (int)jamSrc);   // AUDIUS_V1
    eqPrefsSave(p);   // MUS_EQ_V1
    p.end();
  }
}

// =====================================================================
//  UI  (v2: cover vinyl berputar, equalizer, panel flat biar ringan)
//  MUS_FLAT_V1: rombak -- gaya datar (blok solid, garis tipis, satu aksen), tanpa gradasi / kaca / glow
//  drawGlassPanel sengaja TIDAK dipakai di sini: dia nyampel wallpaper + blur
//  per panel, kemahalan buat layar yg di-redraw ~10x/detik (animasi).
// =====================================================================
static bool  mLand = true;
static int   mHdrY, mChipH, mDafX, mDafW, mTwsX, mTwsW;
static int   mCovX, mCovY, mCovS, mTitX, mTitY, mTitW, mSubY;
static int   mEqX, mEqY, mEqW, mEqH, mVibeY;
static int   mVolY, mVolIcX, mVolSX, mVolSW;
static int   mBarX, mBarY, mBarW, mTimeY;
static int   mCtlCY, mShufX, mPrevX, mPlayX, mNextX, mRepX;
static int   mBotY, mBotH;
static const int mPlayR = 20;
static float    musEq[MUS_NB];
static float    musDiscAng = 0;
static uint32_t musAnimMs = 0;
static int      musMuteVol = 0;

static void musCalcLayout() {   // MUS_FLAT_V1: cover lebih kecil + label status di atas judul (landscape)
  int W = SCR_W, H = SCR_H;
  mLand = (W >= H);
  mHdrY = 25; mChipH = 18;
  mDafW = 70; mDafX = 12;
  mTwsW = 118; mTwsX = W - 12 - mTwsW;
  int cx = W / 2;
  int dPN = (W >= 300) ? 62 : 50, dSR = (W >= 300) ? 112 : 92;
  mCtlCY = H - BACK_H - 3 - 4 - mPlayR;
  mPlayX = cx; mPrevX = cx - dPN; mNextX = cx + dPN; mShufX = cx - dSR; mRepX = cx + dSR;
  mBotH = 28; mBotY = H - BACK_H - 3 - 6 - mBotH;
  if (mLand) {
    mCovS = 92; mCovY = 47;               // MUS_SLEEVE_V1: kotak komposisi (sampul + piringan di atasnya)
    int slv = mCovS * 66 / 100;           // sisi sampul; kotak digeser supaya sampul rata dengan margin kiri 14
    mCovX = 14 - (mCovS - slv) / 2;
    int x0 = 14 + slv + 16, rw = W - 12 - x0;
    mTitX = x0; mTitY = 61; mTitW = rw; mSubY = 83;
    mVibeY = 96;
    mEqX = x0; mEqY = 108; mEqW = rw; mEqH = 16;
    mVolY = 127; mVolIcX = x0 + 8; mVolSX = x0 + 26; mVolSW = rw - 26;
    mBarX = 12; mBarY = 153; mBarW = W - 24; mTimeY = 142;
  } else {
    mCovS = 120; mCovX = (W - mCovS) / 2; mCovY = 48;
    mTitX = 12; mTitY = 176; mTitW = W - 24; mSubY = 197;
    mVibeY = -1;
    mEqX = 12; mEqY = 0; mEqW = 0; mEqH = 0;
    mVolY = 208; mVolIcX = 20; mVolSX = 38; mVolSW = W - 12 - 38;
    mBarX = 12; mBarY = 242; mBarW = W - 24; mTimeY = 231;
  }
}

static bool musHit(int x, int y, int rx, int ry, int rw, int rh) {
  return x >= rx && x <= rx + rw && y >= ry && y <= ry + rh;
}
static bool musHitC(int x, int y, int cx, int cy, int r) {
  return x >= cx - r && x <= cx + r && y >= cy - r && y <= cy + r;
}

static int musListRows() { int r = (mBotY - 8 - 48) / 30; return r < 1 ? 1 : r; }
static int musScanRows() { int r = (mBotY - 8 - 48) / 30; return r < 1 ? 1 : r; }

static void musPanel(LGFX_Sprite& s, int x, int y, int w, int h, int r, uint16_t col, uint8_t a) {
  nyxAaRR(s, x, y, w, h, r, blend565(T().bg, col, a));
}

// ---- MUS_FLAT_V1: helper gaya datar (tanpa gradasi / kaca / glow) ----
#define MUS_RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
static const uint16_t MUS_CVPAL[8] = {            // palet cover: warna solid, dipilih dari hash judul
  MUS_RGB(228, 87, 46),  MUS_RGB(242, 177, 52), MUS_RGB(46, 158, 131), MUS_RGB(58, 110, 165),
  MUS_RGB(214, 86, 138), MUS_RGB(91, 140, 62),  MUS_RGB(201, 193, 177), MUS_RGB(31, 122, 140)
};
static uint16_t musLn() { return blend565(T().bg, T().text, 60); }       // garis tipis / bingkai
static void musOutline(LGFX_Sprite& s, int x, int y, int w, int h, int r, uint16_t c) { nyxAaRRRing(s, x, y, w, h, r, c); }
static void musHead(LGFX_Sprite& s, const char* t) {                       // judul halaman + garis aksen pendek
  s.setTextSize(2); s.setTextColor(T().text); s.setCursor(12, mHdrY + 1); s.print(t);
  nyxAaRR(s, 12, mHdrY + 18, 28, 3, 1, T().accent);
}
static void musRowBg(LGFX_Sprite& s, int y, bool cur, bool prs) {         // MUS_DISC_V1: baris = pil lembut, tanpa garis pemisah
  int x = 12, w = SCR_W - 30;
  if (prs)      nyxAaRR(s, x, y + 1, w, 27, 9, blend565(T().bg, T().accent, 70));
  else if (cur) nyxAaRR(s, x, y + 1, w, 27, 9, blend565(T().bg, T().accent, 36));
  if (cur) nyxAaRR(s, x + 4, y + 8, 3, 13, 1, T().accent);
}
static void musChip(LGFX_Sprite& s, int x, int y, int w, int h) { nyxAaRR(s, x, y, w, h, h / 2, blend565(T().bg, T().text, 26)); }   // chip pil lembut
static void musBtnGhost(LGFX_Sprite& s, int x, int w) { nyxAaRR(s, x, mBotY, w, mBotH, mBotH / 2, blend565(T().bg, T().text, 24)); }
static void musBtnSolid(LGFX_Sprite& s, int x, int w, uint16_t c) { nyxAaRR(s, x, mBotY, w, mBotH, mBotH / 2, c); }
static void musArrow(LGFX_Sprite& s, int x, int w, bool up) {
  int cx = x + w / 2, cy = mBotY + mBotH / 2;
  if (up) nyxAaTri(s, cx, cy - 5, cx - 6, cy + 4, cx + 6, cy + 4, T().text);
  else    nyxAaTri(s, cx, cy + 5, cx - 6, cy - 4, cx + 6, cy - 4, T().text);
}

static void musSetVol(int v) {
  if (v < 0) v = 0; if (v > 127) v = 127;
  musVol = v; musPrefsDirty = true; musPrefsMs = millis();
}

// HSV (h 0..360, s,v 0..1) -> RGB565
static uint16_t musHsv(float h, float sat, float v) {
  h = fmodf(h, 360.f); if (h < 0) h += 360.f;
  float c = v * sat, x = c * (1.f - fabsf(fmodf(h / 60.f, 2.f) - 1.f)), m = v - c;
  float r = 0, g = 0, b = 0;
  int sec = (int)(h / 60.f);
  switch (sec) {
    case 0: r = c; g = x; break;  case 1: r = x; g = c; break;
    case 2: g = c; b = x; break;  case 3: g = x; b = c; break;
    case 4: r = x; b = c; break;  default: r = c; b = x; break;
  }
  int R = (int)((r + m) * 31), G = (int)((g + m) * 63), B = (int)((b + m) * 31);
  return (uint16_t)((R << 11) | (G << 5) | B);
}

// ---- ikon vektor ----   kind: 0 prev, 1 next, 2 play, 3 pause
static void musDrawIcon(LGFX_Sprite& s, int kind, int cx, int cy, uint16_t c) {
  { static const int ui[4] = { UIC_PREV, UIC_NEXT, UIC_PLAY, UIC_PAUSE };   // UI_ICONS_V1: ikon dari Icon Pack
    if (uiIconDraw(s, ui[(kind >= 0 && kind < 4) ? kind : 3], cx, cy, 15, c)) return; }
  switch (kind) {
    case 0: s.fillRect(cx - 9, cy - 8, 3, 16, c); nyxAaTri(s, cx + 8, cy - 8, cx + 8, cy + 8, cx - 6, cy, c); break;
    case 1: s.fillRect(cx + 6, cy - 8, 3, 16, c); nyxAaTri(s, cx - 8, cy - 8, cx - 8, cy + 8, cx + 6, cy, c); break;
    case 2: nyxAaTri(s, cx - 6, cy - 10, cx - 6, cy + 10, cx + 10, cy, c); break;
    default: s.fillRect(cx - 7, cy - 9, 5, 18, c); s.fillRect(cx + 2, cy - 9, 5, 18, c); break;
  }
}
static void musDrawShuffle(LGFX_Sprite& s, int cx, int cy, uint16_t c) {
  if (uiIconDraw(s, UIC_SHUFFLE, cx, cy, 13, c)) return;   // UI_ICONS_V1
  s.drawLine(cx - 9, cy - 5, cx + 4, cy + 5, c); s.drawLine(cx - 9, cy - 4, cx + 4, cy + 6, c);
  s.drawLine(cx - 9, cy + 5, cx + 4, cy - 5, c); s.drawLine(cx - 9, cy + 6, cx + 4, cy - 4, c);
  nyxAaTri(s, cx + 10, cy + 5, cx + 4, cy + 1, cx + 4, cy + 9, c);
  nyxAaTri(s, cx + 10, cy - 5, cx + 4, cy - 9, cx + 4, cy - 1, c);
}
static void musDrawRepeat(LGFX_Sprite& s, int cx, int cy, uint16_t c, bool one) {
  if (uiIconDraw(s, one ? UIC_REPEAT1 : UIC_REPEAT, cx, cy, 13, c)) return;   // UI_ICONS_V1
  if (one && uiIconDraw(s, UIC_REPEAT, cx, cy, 13, c)) {                       // pack tanpa "repeat-once": ulang biasa + angka 1
    s.setTextSize(1); s.setTextColor(c); s.setCursor(cx - 2, cy - 3); s.print("1"); return;
  }
  nyxAaRRRing(s, cx - 10, cy - 6, 20, 12, 4, c);
  s.fillRect(cx + 3, cy - 7, 7, 3, T().bg);
  s.fillRect(cx - 10, cy + 4, 7, 3, T().bg);
  nyxAaTri(s, cx + 9, cy - 5, cx + 3, cy - 9, cx + 3, cy - 1, c);
  nyxAaTri(s, cx - 9, cy + 5, cx - 3, cy + 1, cx - 3, cy + 9, c);
  if (one) { s.setTextSize(1); s.setTextColor(c); s.setCursor(cx - 2, cy - 3); s.print("1"); }
}
static void musDrawHeart(LGFX_Sprite& s, int cx, int cy, uint16_t c) {
  if (uiIconDraw(s, UIC_HEART, cx, cy, 10, c)) return;   // UI_ICONS_V1
  nyxAaCircle(s, cx - 3, cy - 2, 3, c);
  nyxAaCircle(s, cx + 3, cy - 2, 3, c);
  nyxAaTri(s, cx - 6, cy - 1, cx + 6, cy - 1, cx, cy + 6, c);
}
static void musDrawSpeaker(LGFX_Sprite& s, int cx, int cy, uint16_t c, int lvl) {
  if (lvl <= 0 ? uiIconDraw(s, UIC_VOL_OFF, cx, cy, 11, c)                                  // UI_ICONS_V1 (mati tak boleh jatuh ke ikon keras)
               : uiIconDrawAny(s, lvl == 1 ? UIC_VOL_LO : UIC_VOL_HI, UIC_VOL_HI, cx, cy, 11, c)) return;
  s.fillRect(cx - 7, cy - 3, 4, 6, c);
  nyxAaTri(s, cx - 3, cy - 3, cx + 2, cy - 7, cx + 2, cy + 7, c);
  nyxAaTri(s, cx - 3, cy - 3, cx + 2, cy + 7, cx - 3, cy + 3, c);
  if (lvl >= 1) s.drawLine(cx + 5, cy - 3, cx + 5, cy + 3, c);
  if (lvl >= 2) s.drawLine(cx + 8, cy - 6, cx + 8, cy + 6, c);
  if (lvl == 0) { s.drawLine(cx + 5, cy - 4, cx + 11, cy + 4, c); s.drawLine(cx + 5, cy + 4, cx + 11, cy - 4, c); }
}
static void musDrawSignal(LGFX_Sprite& s, int x, int y, int rssi) {
  int lvl = (rssi > -60) ? 4 : (rssi > -70) ? 3 : (rssi > -80) ? 2 : 1;
  for (int i = 0; i < 4; i++) {
    int h = 4 + i * 3;
    s.fillRect(x + i * 5, y + 13 - h, 3, h, i < lvl ? T().accent : blend565(T().bg, T().text, 50));
  }
}

static void musDrawLabel(LGFX_Sprite& s, const char* t, int x, int y, int w, int h, uint16_t col) {
  s.setTextSize(1); s.setTextColor(col);
  int tw = s.textWidth(t);
  s.setCursor(x + w / 2 - tw / 2, y + h / 2 - 4);
  s.print(t);
}
static void musTrunc(char* nm, int maxc) {
  if ((int)strlen(nm) > maxc && maxc > 3) { nm[maxc - 1] = 0; nm[maxc - 2] = '.'; nm[maxc - 3] = '.'; }
}

// ---- MUS_DISC_V1: piringan hitam berputar (menggantikan poster geometris) ----
// Label tengah = cover asli (ID3 / gambar di samping lagu / unduhan lagu online) yang ikut berputar;
// kalau belum ada cover = label berwarna dari hash judul + dua busur yang berputar. Alur piringan, kilau, bayangan lembut.
static void musArc(LGFX_Sprite& s, int cx, int cy, int r0, int r1, float a, float span, uint16_t col) {   // busur a..a+span (derajat), aman melewati 360
  a = fmodf(a, 360.f); if (a < 0) a += 360.f;
  float e = a + span;
  if (e <= 360.f) nyxAaArc(s, cx, cy, r0, r1, a, e, col);
  else { nyxAaArc(s, cx, cy, r0, r1, a, 360.f, col); nyxAaArc(s, cx, cy, r0, r1, 0.f, e - 360.f, col); }
}
static void musDrawDisc(LGFX_Sprite& s, int cx, int cy, int R, bool playing, uint32_t hsh, bool halo) {   // MUS_SLEEVE_V1: halo=false -> tanpa cahaya aksen
  const uint16_t VIN = MUS_RGB(22, 22, 26), GRV = MUS_RGB(42, 42, 48), RIM = MUS_RGB(70, 70, 78);
  uint16_t acc = musAcc();
  nyxAaCircle(s, cx, cy + 3, R + 3, blend565(T().bg, 0x0000, 30));                   // bayangan lembut
  if (halo) {
    nyxAaCircle(s, cx, cy, R + 6, blend565(T().bg, acc, playing ? 22 : 10));          // cahaya aksen tipis di sekeliling
    nyxAaCircle(s, cx, cy, R + 3, blend565(T().bg, acc, playing ? 38 : 18));
  }
  nyxAaCircle(s, cx, cy, R, VIN);
  nyxAaCircleRing(s, cx, cy, R, RIM);

  int rl = R * 48 / 100; if (rl < 10) rl = 10;                                         // jari-jari label
  bool cov = false;
  if (musCoverReady) {
    LGFX_Sprite* cv = musCvP[musCoverCur];
    if (cv->width() == MUS_COVER_SZ) {
      float z = (2.0f * rl) / MUS_COVER_SZ;                                            // cover persegi diputar, sudutnya dipotong cincin di bawah
      cv->pushRotateZoom(&s, (float)cx, (float)cy, musDiscAng, z, z);
      cov = true;
    }
  }
  if (cov) {
    int ro = rl * 3 / 2 + 1;                                                           // 0.707*2*rl = 1.41*rl < ro: semua sudut tertutup
    nyxAaArc(s, cx, cy, rl, ro, 0.f, 180.f, VIN);
    nyxAaArc(s, cx, cy, rl, ro, 180.f, 360.f, VIN);
  } else {
    uint16_t lc = MUS_CVPAL[hsh % 8];
    nyxAaCircle(s, cx, cy, rl, lc);
    musArc(s, cx, cy, rl / 3 + 2, rl - 2, musDiscAng,         100.f, blend565(lc, 0xFFFF, 80));    // dua busur: tanda putaran
    musArc(s, cx, cy, rl / 3 + 2, rl - 2, musDiscAng + 180.f, 100.f, blend565(lc, 0x0000, 70));
  }
  int gstep = (R >= 60) ? 4 : 3;
  for (int g = rl + 3; g < R - 2; g += gstep) nyxAaCircleRing(s, cx, cy, g, GRV);       // alur piringan
  uint16_t shW = blend565(VIN, 0xFFFF, 14), shN = blend565(VIN, 0xFFFF, 26);            // kilau diam, dua lapis: lebar redup + sempit terang
  musArc(s, cx, cy, rl + 3, R - 2, 292.f, 52.f, shW);
  musArc(s, cx, cy, rl + 3, R - 2, 112.f, 52.f, shW);
  musArc(s, cx, cy, rl + 3, R - 2, 306.f, 24.f, shN);
  musArc(s, cx, cy, rl + 3, R - 2, 126.f, 24.f, shN);
  nyxAaCircleRing(s, cx, cy, rl, blend565(VIN, 0xFFFF, 60));                            // tepi label
  int hr = R / 18; if (hr < 2) hr = 2;
  nyxAaCircle(s, cx, cy, hr, T().bg);                                                   // lubang tengah
}

// MUS_SLEEVE_V1: sampul album persegi di depan, piringan hitam menyembul dari atasnya (gaya mockup vinyl).
// Urutan gambar: piringan (label = cover, berputar) -> sampul menimpa separuh bawah piringan.
static void musDrawSleeve(LGFX_Sprite& s, int x, int y, int sl, uint16_t lc) {
  if (musCoverReady) {
    LGFX_Sprite* cv = musCvP[musCoverCur];
    if (cv->width() == MUS_COVER_SZ) {                                                 // cover asli memenuhi sampul
      float z = (float)sl / MUS_COVER_SZ;
      cv->pushRotateZoom(&s, x + sl / 2.0f, y + sl / 2.0f, 0.0f, z, z);
      nyxAaRRRing(s, x - 1, y - 1, sl + 2, sl + 2, 2, musLn());
      return;
    }
  }
  const uint16_t INK = MUS_RGB(22, 22, 26);                                            // tanpa cover: sampul gelap + pendar warna label
  const uint16_t LIN = blend565(INK, 0xFFFF, 150);
  nyxAaRR(s, x, y, sl, sl, 2, INK);
  s.setClipRect(x, y, sl, sl);
  nyxAaCircle(s, x + sl * 88 / 100, y + sl * 96 / 100, sl * 52 / 100, blend565(INK, lc, 70));
  nyxAaCircle(s, x + sl * 88 / 100, y + sl * 96 / 100, sl * 32 / 100, blend565(INK, lc, 130));
  s.clearClipRect();
  s.fillRect(x + sl / 10, y + sl * 34 / 100, sl * 62 / 100, 1, LIN);                   // garis tipis ala poster
  s.fillRect(x + sl / 10, y + sl * 46 / 100, sl * 36 / 100, 1, LIN);
  int ax = x + sl * 84 / 100, ay = y + sl * 16 / 100, al = sl * 10 / 100 + 2;          // panah kecil kanan atas
  s.drawLine(ax - al, ay + al, ax, ay, LIN);
  s.drawLine(ax - al, ay, ax, ay, LIN);
  s.drawLine(ax, ay, ax, ay + al, LIN);
  nyxAaRRRing(s, x - 1, y - 1, sl + 2, sl + 2, 2, musLn());
}

static void musDrawCover(LGFX_Sprite& s, bool playing, const char* title) {   // MUS_SLEEVE_V1
  uint32_t now = millis();
  float dt = musAnimMs ? (float)(now - musAnimMs) * 0.001f : 0.f;
  musAnimMs = now;
  if (dt > 0.25f) dt = 0.25f;
  if (playing) { musDiscAng += dt * 80.f; if (musDiscAng >= 360.f) musDiscAng -= 360.f; }   // ~4,5 dtk per putaran; berhenti saat jeda
  uint32_t hsh = 5381;
  for (const char* q = title; *q; q++) hsh = hsh * 33 + (uint8_t)*q;
  int S = mCovS;                                                                       // kotak komposisi (tinggi = sampul + piringan yg menyembul)
  int sl = S * 66 / 100; if (sl < 24) sl = 24;                                         // sisi sampul
  int sx = mCovX + (S - sl) / 2, sy = mCovY + S - sl;                                  // sampul rata bawah kotak, di tengah
  int R = sl * 46 / 100;                                                               // piringan sedikit lebih kecil dari sampul
  int dcx = sx + sl / 2, dcy = sy - sl * 5 / 100;                                      // pusat piringan sedikit di atas tepi atas sampul
  musDrawDisc(s, dcx, dcy, R, playing, hsh, false);
  musDrawSleeve(s, sx, sy, sl, MUS_CVPAL[hsh % 8]);
}

static void musDrawEq(LGFX_Sprite& s, bool playing) {   // MUS_SPECTRUM_V1: batang tipis rata-bawah, tinggi = spektrum audio yg sedang diputar
  if (mEqH <= 0) return;
  const int n = MUS_NB;
  int pitch = mEqW / n; if (pitch < 2) pitch = 2;
  int gap = pitch / 2; if (gap < 1) gap = 1;
  int bw = pitch - gap; if (bw < 1) bw = 1;
  int x0 = mEqX + (mEqW - (n * pitch - gap)) / 2;
  uint8_t raw[MUS_NB]; bool have = false;
  uint32_t now = millis();
  if (playing) {
    if (musOutSpk) {                                                    // speaker: PCM Helix di S3
      if (spkSpec.ready) { spkSpec.compute(raw); have = true; }
    } else if (musBandAt && (uint32_t)(now - musBandAt) < 400) {        // BT: spektrum dari CAM (puncak sejak gambar terakhir)
      for (int i = 0; i < n; i++) { raw[i] = musBandPk[i]; musBandPk[i] = 0; }
      have = true;
    } else if (musLoudAt && (uint32_t)(now - musLoudAt) < 600) {        // CAM lama: hanya energi + kecerahan -> bentuk miring sesuai lagu
      float ld = musLoudNow, br = musBrightNow;
      for (int i = 0; i < n; i++) {
        float x = (float)i / (float)(n - 1);
        float v = ld * 1.3f * ((1.f - x) * (1.f - br) + x * br * 1.4f + 0.15f);
        raw[i] = (uint8_t)(v < 0.f ? 0 : v > 1.f ? 255 : v * 255.f);
      }
      have = true;
    }
  }
  uint16_t col = musAcc();
  uint16_t dim = blend565(T().bg, T().text, 40);
  for (int i = 0; i < n; i++) {
    float tgt = have ? (float)raw[i] * (1.f / 255.f) : 0.f;
    musEq[i] += (tgt - musEq[i]) * (tgt > musEq[i] ? 0.8f : 0.35f);    // naik cepat, turun pelan
    int h = (int)(musEq[i] * (float)mEqH + 0.5f);
    int x = x0 + i * pitch;
    s.fillRect(x, mEqY + mEqH - 1, bw, 1, dim);                         // garis titik di dasar
    if (h > 1) s.fillRect(x, mEqY + mEqH - h, bw, h, col);
  }
}

static bool ryvChipRect(int* x, int* w);      // definisi di blok layar RYNE (bawah)
// JAM_UI_V1: chip "Online" di header pemutar (setelah chip RYNE; muncul kalau muat)
static bool musJamChipRect(int* x, int* w) {
  int rx, rw;
  int base = ryvChipRect(&rx, &rw) ? rx + rw + 6 : mDafX + mDafW + 6;
  *x = base; *w = 46; return *x + *w + 6 <= mTwsX;
}
// WINAMP_SKIN_V1: chip "Amp" di header pemutar lama (kembali ke skin Winamp). Ditaruh setelah chip Online kalau muat,
// kalau tidak setelah chip RYNE (di layar 320 px chip Online memang tidak muat).
static bool musAmpChipRect(int* x, int* w) {
  int jx, jw, rx, rw;
  int base = musJamChipRect(&jx, &jw) ? jx + jw + 6 : (ryvChipRect(&rx, &rw) ? rx + rw + 6 : mDafX + mDafW + 6);
  *x = base; *w = 40; return *x + *w + 6 <= mTwsX;
}
// MUS_EQ_V1: chip "EQ" di header pemutar lama (muncul kalau muat, setelah chip terakhir)
static bool musEqChipRect(int* x, int* w) {
  int ax, aw, jx, jw, rx, rw;
  int base = musAmpChipRect(&ax, &aw) ? ax + aw + 6 : (musJamChipRect(&jx, &jw) ? jx + jw + 6 : (ryvChipRect(&rx, &rw) ? rx + rw + 6 : mDafX + mDafW + 6));
  *x = base; *w = 32; return *x + *w + 6 <= mTwsX;
}
static void musDrawChips(LGFX_Sprite& s) {   // MUS_FLAT_V1: kotak berbingkai tipis
  musChip(s, mDafX, mHdrY, mDafW, mChipH);
  for (int i = 0; i < 3; i++) nyxAaRR(s, mDafX + 9, mHdrY + 5 + i * 4, 10, 2, 1, T().text);
  s.setTextSize(1); s.setTextColor(T().text);
  s.setCursor(mDafX + 26, mHdrY + 5); s.print(RPTR("Daftar"));
  { int cx, cw; if (ryvChipRect(&cx, &cw)) { musChip(s, cx, mHdrY, cw, mChipH); s.setTextColor(T().accent); s.setCursor(cx + (cw - 24) / 2, mHdrY + 5); s.print("RYNE"); s.setTextColor(T().text); } }
  { int jx, jw; if (musJamChipRect(&jx, &jw)) { musChip(s, jx, mHdrY, jw, mChipH); s.setTextColor(T().accent); s.setCursor(jx + (jw - 36) / 2, mHdrY + 5); s.print("Online"); s.setTextColor(T().text); } }   // JAM_UI_V1
  { int ax, aw; if (musAmpChipRect(&ax, &aw)) { musChip(s, ax, mHdrY, aw, mChipH); s.setTextColor(T().accent); s.setCursor(ax + (aw - 18) / 2, mHdrY + 5); s.print("Amp"); s.setTextColor(T().text); } }   // WINAMP_SKIN_V1

  { int ex, ew; if (musEqChipRect(&ex, &ew)) { musChip(s, ex, mHdrY, ew, mChipH); s.setTextColor(eqOn ? T().accent2 : T().accent); s.setCursor(ex + (ew - 12) / 2, mHdrY + 5); s.print("EQ"); s.setTextColor(T().text); } }   // MUS_EQ_V1
  const char* st; uint16_t col;
  char spkTxt[24];
  if (musOutSpk) {   // SPK_FFAT_V1: RAM internal bebas / blok terbesar (KB) -- bandingkan saat idle vs lagu main
    snprintf(spkTxt, sizeof(spkTxt), "SPK%s %uK/%uK", musUseFfat ? "-F" : "",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
    st = spkTxt; col = T().good;
  }
  else if (!musCamAlive)   { st = RPTR("Modul BT mati");     col = T().danger; }
  else if (musBtConn)      { st = RPTR("TWS terhubung");     col = T().good; }
  else if (musConnecting)  { st = RPTR("Menghubungkan...");  col = T().accent2; }
  else                     { st = "TWS putus";         col = T().subtext; }
  musChip(s, mTwsX, mHdrY, mTwsW, mChipH);
  bool blink = musConnecting && !musBtConn && ((millis() / 300) & 1);
  if (!blink) nyxAaCircle(s, mTwsX + 11, mHdrY + 9, 3, col);
  s.setTextColor(T().text); s.setCursor(mTwsX + 20, mHdrY + 5); s.print(st);
}

static bool musNetInPlst();                                                                        // MUS_PLST_V2 (definisi di blok playlist Online)
static void musNetPlstToggle();
static void musDrawPlPill(LGFX_Sprite& s, int x, int y, int w, int h, bool on, bool down);
static void musDrawPlayer(LGFX_Sprite& s) {
  bool playing = musLoaded && !musPaused;
  char title[64];
  musGetTitle(title, sizeof(title), musCur);
  if (musNetMode) { strncpy(title, musNetTitle, sizeof(title) - 1); title[sizeof(title) - 1] = 0; }   // JAM_UI_V1

  musDrawChips(s);
  musDrawCover(s, playing, title);
  if (mLand) {                                       // MUS_FLAT_V1: label status kecil di atas judul
    uint16_t lc = playing ? musAcc() : (uint16_t)T().subtext;
    nyxAaCircle(s, mTitX + 3, mCovY + 4, 3, lc);
    s.setTextSize(1); s.setTextColor(lc);
    s.setCursor(mTitX + 11, mCovY);
    s.print(musNetMode ? "ONLINE" : (playing ? RPTR("SEDANG DIPUTAR") : (musLoaded ? RPTR("DIJEDA") : RPTR("SIAP"))));
  }

  // judul: kalau muat -> diam di tengah/kiri. Kalau kepanjangan -> SATU salinan saja yang
  // bergeser (jeda di awal, geser ke kiri sampai ujung, jeda, lalu balik). Dulu 2 salinan
  // digambar bersamaan (efek loop) dan text-wrap masih aktif -> kelihatan seperti 2 judul.
  s.setTextSize(2); s.setTextColor(T().text);
  s.setTextWrap(false, false);
  int tw = s.textWidth(title);
  s.setClipRect(mTitX, mTitY - 1, mTitW, 19);
  if (tw <= mTitW) {
    int tx = mLand ? mTitX : mTitX + (mTitW - tw) / 2;
    s.setCursor(tx, mTitY); s.print(title);
  } else {
    int range = tw - mTitW + 6;                       // jarak geser total (piksel)
    const uint32_t TT_PAUSE = 1200, TT_MS_PER_PX = 30;
    uint32_t moveMs = (uint32_t)range * TT_MS_PER_PX;
    uint32_t ph = millis() % (2 * (TT_PAUSE + moveMs));
    int off;
    if (ph < TT_PAUSE)                    off = 0;
    else if (ph < TT_PAUSE + moveMs)      off = (int)((ph - TT_PAUSE) / TT_MS_PER_PX);
    else if (ph < 2 * TT_PAUSE + moveMs)  off = range;
    else                                  off = range - (int)((ph - 2 * TT_PAUSE - moveMs) / TT_MS_PER_PX);
    if (off < 0) off = 0; if (off > range) off = range;
    s.setCursor(mTitX - off, mTitY); s.print(title);
  }
  s.clearClipRect();
  s.setTextWrap(false, false);                        // samakan dgn baseline app lain (jangan bocorkan wrapY=true ke Home)

  // info
  char sub[64];
  int vp = musVibePct, vi = musVibeIdx;
  if (vi < 0 || vi >= RY_NV) vi = 6;
  if (mLand) {
    if (musLoaded && musKbps)
      snprintf(sub, sizeof(sub), "%d/%d   MP3 %ukbps  %u.%ukHz", musCur + 1, musListCount(),
               (unsigned)musKbps, (unsigned)(musSr / 1000), (unsigned)((musSr % 1000) / 100));
    else
      snprintf(sub, sizeof(sub), "%d/%d", musCur + 1, musListCount());
  } else {
    if (vp > 0) snprintf(sub, sizeof(sub), "%d/%d   %s %d%%", musCur + 1, musListCount(), RY_VIBE_NAME[vi], vp);
    else        snprintf(sub, sizeof(sub), "%d/%d", musCur + 1, musListCount());
  }
  const int plW = 76;                                  // MUS_PLST_V2: lebar tombol "+ Playlist"
  if (musNetMode) {                                    // JAM_UI_V1: artis + posisi di daftar online
    snprintf(sub, sizeof(sub), "%s  %d/%d", musNetArtist, (int)musNetCur + 1, jamCount());
    musTrunc(sub, (mTitW - plW - 12) / 6);
  }
  s.setTextSize(1); s.setTextColor(T().subtext);
  int sw = s.textWidth(sub);
  s.setCursor((mLand || musNetMode) ? mTitX : mTitX + (mTitW - sw) / 2, mSubY); s.print(sub);
  if (musNetMode) musDrawPlPill(s, mTitX + mTitW - plW, mSubY - 4, plW, 14, musNetInPlst(), false);   // MUS_PLST_V2
  if (!musNetMode) musDrawHeart(s, mTitX + mTitW - 8, mSubY + 4, musLiked ? (uint16_t)T().danger : blend565(T().bg, T().text, 70));

  if (!musOutSpk && !musCamAlive) {                    // diagnosa: apa yg masuk dari CAM?
    char dg[56];
    // muat 1 baris layar: f=frame sah, e=frame rusak, RAM = heap bebas/blok terbesar CAM pada status TERAKHIR sebelum diam, mati = detik sejak status terakhir
    snprintf(dg, sizeof(dg), RPTR("f%u e%u RAM%uK/%uK mati %us"), (unsigned)musRxFrames, (unsigned)musRxErr,
             (unsigned)musCamHeapKb, (unsigned)musCamBlkKb, (unsigned)((millis() - musLastStatusMs) / 1000));
    s.setTextColor(T().danger); s.setCursor(mTitX, mVibeY >= 0 ? mVibeY : mSubY + 11); s.print(dg);
  } else if (musRstMsg[0] && millis() - musRstAt < 120000) {   // CAM baru restart krn crash/brownout: tampil 2 menit
    s.setTextColor(T().danger); s.setCursor(mTitX, mVibeY >= 0 ? mVibeY : mSubY + 11); s.print(musRstMsg);
  } else if (mVibeY >= 0) {                            // baris vibe (RYNE)
    nyxAaCircle(s, mTitX + 3, mVibeY + 4, 3, T().accent2);
    char vb[40];
    if (vp > 0) snprintf(vb, sizeof(vb), "Vibe: %s %d%%", RY_VIBE_NAME[vi], vp);
    else        snprintf(vb, sizeof(vb), RPTR("Vibe: mempelajari..."));
    s.setTextColor(T().text); s.setCursor(mTitX + 12, mVibeY); s.print(vb);
  }

  musDrawEq(s, playing);

  // volume: garis tipis + penanda tegak (MUS_FLAT_V1: tanpa lingkaran)
  int lvl = (musVol == 0) ? 0 : (musVol < 64 ? 1 : 2);
  musDrawSpeaker(s, mVolIcX, mVolY + 7, T().subtext, lvl);
  nyxAaRR(s, mVolSX, mVolY + 5, mVolSW, 4, 2, blend565(T().bg, T().text, 40));
  int vf = (mVolSW * musVol) / 127;
  if (vf > 3) nyxAaRR(s, mVolSX, mVolY + 5, vf, 4, 2, T().text);
  nyxAaCircle(s, mVolSX + vf, mVolY + 7, 5, T().text);

  // progress + waktu: garis 4 px + penanda tegak
  char t1[12], t2[12];
  musFmtTime(t1, musLoaded ? musPlayedMs : 0);
  if (musNetMode && musLoaded && !musPaused && musPlayedMs == 0) strcpy(t1, RPTR("Memuat..."));   // MUS_UX_V1: lagu online belum mulai bunyi
  if (musLoaded && musDurMs > 0) musFmtTime(t2, musDurMs); else strcpy(t2, "--:--");
  s.setTextColor(T().text);
  s.setCursor(mBarX, mTimeY); s.print(t1);
  s.setTextColor(T().subtext);
  s.setCursor(mBarX + mBarW - s.textWidth(t2), mTimeY); s.print(t2);
  float pr = (musDurMs > 0) ? (float)musPlayedMs / (float)musDurMs : 0.f;
  if (pr > 1.f) pr = 1.f;
  int fw = (int)(pr * mBarW);
  if (!musLoaded) fw = 0;
  uint16_t pacc = musAcc();
  nyxAaRR(s, mBarX, mBarY + 1, mBarW, 4, 2, blend565(T().bg, T().text, 40));
  if (fw > 3) nyxAaRR(s, mBarX, mBarY + 1, fw, 4, 2, pacc);
  if (musLoaded) {
    nyxAaCircle(s, mBarX + fw, mBarY + 3, 7, blend565(T().bg, pacc, 80));     // knob: lingkaran + cincin lembut
    nyxAaCircle(s, mBarX + fw, mBarY + 3, 4, T().text);
  }

  // kontrol: ikon polos; Play = blok aksen persegi membulat
  if (musPressCtl >= 2) {                              // MUS_UX_V1: sorotan tombol yang sedang ditekan
    int px = (musPressCtl == 2) ? mPrevX : (musPressCtl == 3) ? mNextX : (musPressCtl == 4) ? mShufX : mRepX;
    nyxAaCircle(s, px, mCtlCY, 19, blend565(T().bg, T().text, 34));
  }
  int sm = musShufMode;
  musDrawShuffle(s, mShufX, mCtlCY, sm == 2 ? T().accent2 : (sm == 1 ? T().accent : T().subtext));
  if (sm == 1) nyxAaCircle(s, mShufX, mCtlCY + 16, 2, T().accent);
  if (sm == 2) { s.setTextSize(1); s.setTextColor(T().accent2); s.setCursor(mShufX - 6, mCtlCY + 11); s.print("AI"); }
  musDrawRepeat(s, mRepX, mCtlCY, musRepeat ? T().accent : T().subtext, musRepeat == 2);
  if (musRepeat) nyxAaCircle(s, mRepX, mCtlCY + 16, 2, T().accent);
  musDrawIcon(s, 0, mPrevX, mCtlCY, T().text);
  musDrawIcon(s, 1, mNextX, mCtlCY, T().text);
  uint16_t pa = musAcc();
  uint16_t pc = (musPressCtl == 1) ? blend565(pa, T().bg, 70) : pa;
  nyxAaCircle(s, mPlayX, mCtlCY, mPlayR + 6, blend565(T().bg, pa, 34));              // halo lembut
  nyxAaCircle(s, mPlayX, mCtlCY, mPlayR + 2, pc);
  musDrawIcon(s, playing ? 3 : 2, mPlayX, mCtlCY, T().bg);

  if (musPtrMode == 6) {                               // MUS_UX_V1: petunjuk geser kiri/kanan (melewati 50 px = siap)
    bool armed = abs(musPtrDx) >= 50, nxt = musPtrDx < 0;
    const char* lb = nxt ? RPTR("Berikutnya >>") : RPTR("<< Sebelumnya");
    int pw = 112, px = mCovX + mCovS / 2 - pw / 2, py = mCovY + mCovS / 2 - 10;
    if (mLand) px = mCovX + mCovS / 2 - pw / 2;
    nyxAaRR(s, px, py, pw, 20, 4, armed ? T().accent : blend565(T().bg, T().text, 60));
    musDrawLabel(s, lb, px, py, pw, 20, armed ? T().bg : T().text);
  }
}

// =====================================================================
//  MUS_COVER_V2: halaman "Cover besar" (musPage == 5). Dibuka dengan mengetuk cover di pemutar.
// =====================================================================
static int mBgX, mBgY, mBgS, mBgTx, mBgTy, mBgTw, mBgLines, mBgBarX, mBgBarY, mBgBarW, mBgCy, mBgPrevX, mBgPlayX, mBgNextX;
static void musLyPillRect(int* x, int* y, int* w, int* h);        // LYRICS_V1 (definisi di blok UI Lirik)
static void musLyDrawPill(LGFX_Sprite& s, uint16_t acc);
static void musLyOpen(int from);
static void musBigLayout() {
  int W = SCR_W, H = SCR_H;
  int top = 30, bot = H - BACK_H - 4;
  if (W >= H) {                                      // landscape: cover di kiri, teks + kontrol di kanan
    int bs = bot - top - 12; if (bs > 150) bs = 150; if (bs > W / 2 - 14) bs = W / 2 - 14;   // MUS_GLASS_V1: sisakan ruang utk kartu kaca
    mBgS = bs; mBgX = 12; mBgY = top + (bot - top - bs) / 2;
    mBgTx = mBgX + bs + 24; mBgTw = W - 14 - mBgTx; mBgTy = mBgY + 14;   // MUS_GLASS_V1: padding dalam kartu
    mBgLines = (bs >= 140) ? 3 : 2;
    mBgBarX = mBgTx; mBgBarW = mBgTw; mBgBarY = mBgY + bs - 52;
    mBgCy = mBgY + bs - 18;
    mBgPlayX = mBgTx + mBgTw / 2; mBgPrevX = mBgPlayX - 46; mBgNextX = mBgPlayX + 46;
  } else {                                           // portrait: cover di atas, teks + kontrol di bawah
    int bs = bot - top - 125; if (bs > W - 24) bs = W - 24; if (bs > 190) bs = 190; if (bs < 90) bs = 90;
    mBgS = bs; mBgX = (W - bs) / 2; mBgY = top + 4;
    mBgTx = 14; mBgTw = W - 28; mBgTy = mBgY + bs + 14;
    mBgLines = 2;
    mBgCy = bot - 24; mBgBarX = 14; mBgBarW = W - 28; mBgBarY = mBgCy - 46;
    mBgPlayX = W / 2; mBgPrevX = W / 2 - 62; mBgNextX = W / 2 + 62;
  }
}
// tulis teks dibungkus per huruf/kata sampai maxLines baris (baris terakhir diakhiri ".." kalau masih ada sisa); return jumlah baris
static int musWrapLines(LGFX_Sprite& s, const char* txt, int x, int y, int w, int lineH, int maxLines, uint16_t col) {
  char buf[64]; strncpy(buf, txt, sizeof(buf) - 1); buf[sizeof(buf) - 1] = 0;
  int len = (int)strlen(buf), pos = 0, drawn = 0;
  s.setTextColor(col);
  while (pos < len && drawn < maxLines) {
    char ln[64];
    int cut = 0;
    while (pos + cut < len) {                         // tambah satu huruf (UTF-8 utuh) selama masih muat
      int nx = cut + 1;
      while (pos + nx < len && ((uint8_t)buf[pos + nx] & 0xC0) == 0x80) nx++;
      memcpy(ln, buf + pos, nx); ln[nx] = 0;
      if (s.textWidth(ln) > w) break;
      cut = nx;
    }
    if (cut == 0) { cut = 1; while (pos + cut < len && ((uint8_t)buf[pos + cut] & 0xC0) == 0x80) cut++; }
    int brk = cut;
    if (pos + cut < len) { for (int k = cut; k > cut / 2; k--) if (buf[pos + k - 1] == ' ') { brk = k; break; } }   // utamakan putus di spasi
    memcpy(ln, buf + pos, brk); ln[brk] = 0;
    bool moreLeft = (pos + brk < len);
    if (drawn == maxLines - 1 && moreLeft) {
      int dotsW = s.textWidth("..");
      int n = (int)strlen(ln);
      while (n > 1 && s.textWidth(ln) + dotsW > w) { n--; while (n > 1 && ((uint8_t)ln[n] & 0xC0) == 0x80) n--; ln[n] = 0; }
      strcat(ln, "..");
    }
    s.setCursor(x, y + drawn * lineH); s.print(ln);
    pos += brk; while (pos < len && buf[pos] == ' ') pos++;
    drawn++;
  }
  return drawn;
}
// MUS_GLASS_V1: latar gradasi + bola cahaya dari warna cover, dipotong di bawah status bar
// MUS_GLASS_V2: cache kaca buram asli (latar cover yang di-blur + kartu frost). Memakai mesin kaca Home:
// wpbBuf/wpbBw/wpbBh + drawFrostCardBlur() (static di phone.ino, satu translation unit). Buffer wallpaper Home
// DISIMPAN lalu dikembalikan di sekitar pemanggilan, jadi Home tidak terganggu.
static LGFX_Sprite EXT_RAM_BSS_ATTR musGlC(&display);        // layar penuh, PSRAM
static bool     musGlOk = false;
static uint32_t musGlKey = 0, musGlFailKey = 0;
static void musGlassFree() {
  if (musGlOk || musGlC.getBuffer()) musGlC.deleteSprite();
  musGlOk = false; musGlKey = 0; musGlFailKey = 0;
}
#if WP_BLUR_CARD
// MUS_LIQUID_V1: liquid glass. Memakai wpbBuf/wpbBw/wpbBh yang dipinjam musGlassBuild (latar cover yang sudah di-blur).
// Tambah kejenuhan warna (x1.4 terhadap luma) pada piksel RGB565 native.
static uint16_t musSatBoost(uint16_t c) {
  int r = (c >> 11) & 0x1F, g = (c >> 6) & 0x1F, b = c & 0x1F;           // g diturunkan ke 5 bit
  int l = (r * 3 + g * 6 + b) / 10;
  r = l + ((r - l) * 358) / 256; g = l + ((g - l) * 358) / 256; b = l + ((b - l) * 358) / 256;
  if (r < 0) r = 0; if (r > 31) r = 31;
  if (g < 0) g = 0; if (g > 31) g = 31;
  if (b < 0) b = 0; if (b > 31) b = 31;
  return (uint16_t)((r << 11) | (((g << 1) | (g >> 4)) << 5) | b);
}
// Kartu / tombol liquid glass. Bentuk = rounded rect (x,y,w,h,r). tint = warna tint tipis (bukan susu).
static void musLiquidCard(LGFX_Sprite& s, int x, int y, int w, int h, int r, uint16_t tint) {
  if (w < 8 || h < 8 || y >= SCR_H || y + h <= 0) return;
  if (r > h / 2) r = h / 2;
  if (r > w / 2) r = w / 2;
  int E = 10; if (E > h / 3) E = h / 3; if (E > w / 3) E = w / 3;        // lebar pita bias tepi
  const float cx = (float)x + (float)w * 0.5f, cy = (float)y + (float)h * 0.5f;
  const float hx = (float)w * 0.5f, hy = (float)h * 0.5f, rr = (float)r;
  const uint16_t base = wpbAt(wpbBuf, wpbBw, wpbBh, x + w / 2, y + h / 2);
  const uint16_t midC = blend565(blend565(base, tint, 40), 0xFFFF, 14);
  nyxAaRR(s, x - 1, y + 5, w + 2, h, r + 1, blend565(base, 0x0000, 30));   // bayangan ambient
  nyxAaRR(s, x, y + 2, w, h, r, blend565(base, 0x0000, 56));               // bayangan kontak
  nyxAaRR(s, x, y, w, h, r, midC);                                         // siluet (tepi AA)
  nyxAaRRRing(s, x, y, w, h, r, blend565(midC, 0xFFFF, 36));               // cincin redup; piksel dalam ditimpa di bawah
  static uint16_t rowBE[WPB_MAX_W] EXT_RAM_BSS_ATTR;
  const int xl0 = x < 0 ? 0 : x, xr0 = (x + w) > SCR_W ? SCR_W : (x + w);
  if (xr0 - xl0 <= 0 || xr0 - xl0 > WPB_MAX_W) return;
  const int mA = x + E, mB = x + w - E;                                    // bagian tengah (tanpa bias) -> jalur cepat per baris
  for (int dy = 0; dy < h; dy++) {
    const int sy = y + dy;
    if (sy < 0 || sy >= SCR_H) continue;
    float f = 1.0f - ((float)dy / (float)h) / 0.45f; if (f < 0.0f) f = 0.0f;   // kilau lembut di 45% atas
    const uint32_t cp = wpbSpread(blend565(tint, 0xFFFF, (uint8_t)(40 + (int)(130.0f * f))));
    const uint32_t a5 = 5u + (uint32_t)(2.0f * f + 0.5f);                  // ~16-22% tint -> bening
    const bool bandRow = (dy < E) || (dy >= h - E);
    for (int px = xl0; px < xr0; ) {
      if (!bandRow && px >= mA && px < mB) {                               // tengah: 1:1, tanpa refraksi
        int e = mB < xr0 ? mB : xr0;
        wpbComposeSpan(wpbBuf, wpbBw, wpbBh, px, sy, e - px, cp, a5, rowBE + (px - xl0));
        px = e; continue;
      }
      const float fx = (float)px + 0.5f - cx, fy = (float)sy + 0.5f - cy;
      const float qx = fabsf(fx) - (hx - rr), qy = fabsf(fy) - (hy - rr);
      const float ox = qx > 0.0f ? qx : 0.0f, oy = qy > 0.0f ? qy : 0.0f;
      const float ol = sqrtf(ox * ox + oy * oy);
      const float sd = ol + fminf(fmaxf(qx, qy), 0.0f) - rr;               // jarak bertanda ke tepi (negatif = di dalam)
      if (sd > -0.5f) { rowBE[px - xl0] = wpbSwap((uint16_t)s.readPixel(px, sy)); px++; continue; }   // di luar bentuk: biarkan
      const float depth = -sd;
      float nx, ny;                                                        // normal ke luar
      if (ol > 0.001f) { nx = (fx < 0.0f ? -ox : ox) / ol; ny = (fy < 0.0f ? -oy : oy) / ol; }
      else if (qx > qy) { nx = (fx < 0.0f) ? -1.0f : 1.0f; ny = 0.0f; }
      else              { nx = 0.0f; ny = (fy < 0.0f) ? -1.0f : 1.0f; }
      float u = 0.0f; int spx = px, spy = sy;
      if (depth < (float)E) {                                              // refraksi: ambil latar dari titik yang digeser ke luar
        u = 1.0f - depth / (float)E;
        const float sh = (float)E * 1.15f * u * u;
        spx = px + (int)lroundf(nx * sh); spy = sy + (int)lroundf(ny * sh);
      }
      uint16_t pc = wpbMix(wpbAt(wpbBuf, wpbBw, wpbBh, spx, spy), cp, a5);
      if (u > 0.0f) pc = blend565(pc, 0xFFFF, (uint8_t)(u * u * 46.0f));   // pendar dalam di tepi
      if (depth < 2.6f) {                                                  // rim spekular dua arah (kiri-atas kuat, kanan-bawah sedang)
        float l1 = -(nx + ny) * 0.7071f; if (l1 < 0.0f) l1 = 0.0f;
        float l2 =  (nx + ny) * 0.7071f * 0.55f; if (l2 < 0.0f) l2 = 0.0f;
        float sp = 0.16f + 0.78f * l1 + 0.45f * l2; if (sp > 1.0f) sp = 1.0f;
        pc = blend565(pc, 0xFFFF, (uint8_t)(sp * (1.0f - depth / 2.6f) * 255.0f));
      }
      rowBE[px - xl0] = wpbSwap(pc); px++;
    }
    s.pushImage(xl0, sy, xr0 - xl0, 1, (const lgfx::swap565_t*)rowBE);
  }
}
static bool musGlassBuild(uint16_t acc, bool land) {
  const int W = SCR_W, H = SCR_H;
  const int bw = wpbDimW(W), bh = wpbDimH(H);
  if (bw > WPB_MAX_W || bw < 8 || bh < 8) return false;
  const size_t bytes = wpbBytes(W, H);
  if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < (size_t)W * H * 2 + bytes * 2 + 1200000UL) return false;   // sisakan PSRAM utk app lain
  uint16_t* a = (uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  uint16_t* b = (uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  int32_t* sums = (int32_t*)heap_caps_malloc((size_t)bw * 3 * sizeof(int32_t), MALLOC_CAP_8BIT);
  if (!a || !b || !sums) {
    if (a) heap_caps_free(a); if (b) heap_caps_free(b); if (sums) heap_caps_free(sums);
    return false;
  }
  const uint16_t bg = (uint16_t)T().bg;
  LGFX_Sprite* cv = musCoverReady ? musCvP[musCoverCur] : nullptr;
  const uint16_t* craw = (cv && cv->width() == MUS_COVER_SZ && cv->height() == MUS_COVER_SZ && cv->getColorDepth() == 16)
                         ? (const uint16_t*)cv->getBuffer() : nullptr;
  if (craw) {                                   // cover memenuhi layar (tepi panjang dipotong), lalu di-blur kuat
    const int cw = MUS_COVER_SZ;
    const float sc = (float)((bw > bh) ? bw : bh) / (float)cw;
    const float ox = ((float)bw - cw * sc) * 0.5f, oy = ((float)bh - cw * sc) * 0.5f;
    for (int y = 0; y < bh; y++) {
      int sy = (int)(((float)y - oy) / sc); if (sy < 0) sy = 0; if (sy >= cw) sy = cw - 1;
      for (int x = 0; x < bw; x++) {
        int sx = (int)(((float)x - ox) / sc); if (sx < 0) sx = 0; if (sx >= cw) sx = cw - 1;
        a[(size_t)y * bw + x] = wpbSwap(craw[(size_t)sy * cw + sx]);
      }
    }
  } else {                                      // tanpa cover asli: gradasi aksen + dua bola cahaya
    const long r1 = (long)bh * 28 / 100, r2 = (long)bh * 24 / 100;
    const long c1x = (long)bw * 22 / 100, c1y = (long)bh * 30 / 100, c2x = (long)bw * 82 / 100, c2y = (long)bh * 78 / 100;
    for (int y = 0; y < bh; y++) {
      uint8_t al = (uint8_t)(70 - (60 * y) / bh);
      for (int x = 0; x < bw; x++) {
        uint16_t c = blend565(bg, acc, al);
        long dx = x - c1x, dy = y - c1y; if (dx * dx + dy * dy < r1 * r1) c = blend565(c, acc, 60);
        dx = x - c2x; dy = y - c2y;      if (dx * dx + dy * dy < r2 * r2) c = blend565(c, acc, 48);
        a[(size_t)y * bw + x] = c;
      }
    }
  }
  wpbBlur(a, b, bw, bh, craw ? 7 : 3, 3, sums);
  if (craw) {                                   // gelapkan ~37% ke warna tema supaya teks tetap terbaca
    const uint32_t cp = wpbSpread(bg);
    for (size_t i = 0; i < (size_t)bw * bh; i++) a[i] = wpbMix(musSatBoost(a[i]), cp, 10);   // MUS_LIQUID_V1: lebih jenuh, gelap 31% (dulu 37%)
  }
  heap_caps_free(b); heap_caps_free(sums);

  musGlC.deleteSprite();
  musGlC.setPsram(true);
  musGlC.setColorDepth(16);
  if (!musGlC.createSprite(W, H)) { heap_caps_free(a); return false; }
  static uint16_t rowBE[WPB_MAX_W] EXT_RAM_BSS_ATTR;
  for (int y = 0; y < H; y++) {                 // latar buram -> sprite cache
    wpbComposeSpan(a, bw, bh, 0, y, W, 0, 0, rowBE);
    musGlC.pushImage(0, y, W, 1, (const lgfx::swap565_t*)rowBE);
  }
  uint16_t* sBuf = wpbBuf; int sBw = wpbBw, sBh = wpbBh;   // pinjam mesin kaca Home
  wpbBuf = a; wpbBw = bw; wpbBh = bh;
  const uint16_t tint = blend565(bg, acc, 60);
  if (land) {
    int ch = mBgS + 12, cy0 = mBgY - 6;
    musLiquidCard(musGlC, 4, cy0, mBgS + 16, ch, 14, tint);
    int rx = mBgTx - 8;
    musLiquidCard(musGlC, rx, cy0, SCR_W - 4 - rx, ch, 14, tint);
  } else {
    musLiquidCard(musGlC, mBgX - 8, mBgY - 6, mBgS + 16, mBgS + 8, 16, tint);
    int ty0 = mBgTy - 8, bot = SCR_H - BACK_H;
    musLiquidCard(musGlC, 6, ty0, SCR_W - 12, bot - ty0, 16, tint);
  }
  musLiquidCard(musGlC, mBgPrevX - 18, mBgCy - 18, 36, 36, 18, tint);
  musLiquidCard(musGlC, mBgNextX - 18, mBgCy - 18, 36, 36, 18, tint);
  wpbBuf = sBuf; wpbBw = sBw; wpbBh = sBh;
  heap_caps_free(a);
  return true;
}
#endif
// true = latar + kartu kaca sudah dipasang dari cache; false = pemanggil memakai jalur V1
static bool musGlassCacheDraw(LGFX_Sprite& s, uint16_t acc, bool land) {
#if WP_BLUR_CARD
  if (s.width() != SCR_W || s.height() != SCR_H) return false;
  uint32_t key = ((uint32_t)musCoverCur << 1) ^ (musCoverReady ? 1u : 0u) ^ ((uint32_t)musCoverTint << 8)
               ^ ((uint32_t)acc * 2654435761u) ^ ((uint32_t)T().bg << 3) ^ (land ? 0x5A5A0000u : 0u) ^ ((uint32_t)SCR_W << 20);
  if (key == musGlFailKey) return false;
  if (!musGlOk || key != musGlKey) {
    musGlOk = false;
    if (!musGlassBuild(acc, land)) { musGlassFree(); musGlFailKey = key; return false; }
    musGlOk = true; musGlKey = key; musGlFailKey = 0;
  }
  const uint16_t* raw = (const uint16_t*)musGlC.getBuffer();
  if (!raw) return false;
  s.pushImage(0, STATUS_H, SCR_W, SCR_H - STATUS_H, (const lgfx::swap565_t*)(raw + (size_t)STATUS_H * SCR_W));   // status bar tetap milik drawStatusBar
  return true;
#else
  (void)s; (void)acc; (void)land;
  return false;
#endif
}
// MUS_GLASS_V1
static void musGlassBg(LGFX_Sprite& s, uint16_t acc) {
  int y0 = STATUS_H, y1 = SCR_H;
  s.setClipRect(0, y0, SCR_W, y1 - y0);
  for (int y = y0; y < y1; y += 4) {
    uint8_t a = (uint8_t)(70 - (60 * (y - y0)) / (y1 - y0));          // atas lebih berwarna, bawah mendekati warna tema
    s.fillRect(0, y, SCR_W, 4, blend565((uint16_t)T().bg, acc, a));
  }
  nyxAaCircle(s, SCR_W * 22 / 100, SCR_H * 30 / 100, SCR_H * 28 / 100, blend565((uint16_t)T().bg, acc, 60));
  nyxAaCircle(s, SCR_W * 82 / 100, SCR_H * 78 / 100, SCR_H * 24 / 100, blend565((uint16_t)T().bg, acc, 48));
  s.clearClipRect();
}
// kartu kaca: warna dasar disampel dari latar yang sudah digambar, ditimpa putih tipis + bingkai + pantulan atas
static void musGlassCard(LGFX_Sprite& s, int x, int y, int w, int h, int r) {
  uint16_t base = glassSampleAvg(s, x, y, w, h, 3);
  uint16_t fill = blend565(base, 0xFFFF, 34);
  nyxAaRR(s, x, y, w, h, r, blend565(base, 0xFFFF, 90));
  nyxAaRR(s, x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : r, fill);
  s.drawFastHLine(x + r, y + 1, w - 2 * r, blend565(fill, 0xFFFF, 70));
}
static void musGlassDot(LGFX_Sprite& s, int cx, int cy, int r) {
  uint16_t base = s.readPixel(cx, cy - r + 2);
  nyxAaCircle(s, cx, cy, r, blend565(base, 0xFFFF, 90));
  nyxAaCircle(s, cx, cy, r - 1, blend565(base, 0xFFFF, 34));
}
static void musDrawBig(LGFX_Sprite& s) {
  musBigLayout();
  bool playing = musLoaded && !musPaused;
  char title[64];
  musGetTitle(title, sizeof(title), musCur);
  if (musNetMode) { strncpy(title, musNetTitle, sizeof(title) - 1); title[sizeof(title) - 1] = 0; }
  uint16_t acc = musAcc();
  bool land = (SCR_W >= SCR_H);

  bool glOk = musGlassCacheDraw(s, acc, land);       // MUS_GLASS_V2: latar buram + kartu frost dari cache
  if (!glOk) musGlassBg(s, acc);                     // MUS_GLASS_V1 (cadangan)
  if (glOk) {
    // kartu & tombol kaca sudah ada di cache
  } else if (land) {
    int ch = mBgS + 12, cy0 = mBgY - 6;
    musGlassCard(s, 4, cy0, mBgS + 16, ch, 14);
    int rx = mBgTx - 8;
    musGlassCard(s, rx, cy0, SCR_W - 4 - rx, ch, 14);
  } else {
    musGlassCard(s, mBgX - 8, mBgY - 6, mBgS + 16, mBgS + 8, 16);
    int ty0 = mBgTy - 8, bot = SCR_H - BACK_H;
    musGlassCard(s, 6, ty0, SCR_W - 12, bot - ty0, 16);
  }

  int sx = mCovX, sy = mCovY, ss = mCovS;            // pakai ulang musDrawCover (cover asli atau poster) dengan kotak besar
  mCovX = mBgX; mCovY = mBgY; mCovS = mBgS;
  musDrawCover(s, playing, title);
  mCovX = sx; mCovY = sy; mCovS = ss;

  s.setTextWrap(false, false);
  int ty = mBgTy;
  if (land) {                                        // label status kecil di atas judul
    s.setTextSize(1);
    uint16_t lc = playing ? acc : (uint16_t)T().subtext;
    nyxAaCircle(s, mBgTx + 3, mBgY + 4, 3, lc);
    s.setTextColor(lc); s.setCursor(mBgTx + 11, mBgY);
    s.print(musNetMode ? "ONLINE" : (playing ? RPTR("SEDANG DIPUTAR") : (musLoaded ? RPTR("DIJEDA") : RPTR("SIAP"))));
  }
  s.setTextSize(2);
  int n = musWrapLines(s, title, mBgTx, ty, mBgTw, 18, mBgLines, (uint16_t)T().text);
  char sub[64];
  if (musNetMode) snprintf(sub, sizeof(sub), "%s  %d/%d", musNetArtist, (int)musNetCur + 1, jamCount());
  else if (musLoaded && musKbps) snprintf(sub, sizeof(sub), "%d/%d   MP3 %ukbps", musCur + 1, musListCount(), (unsigned)musKbps);
  else snprintf(sub, sizeof(sub), "%d/%d", musCur + 1, musListCount());
  s.setTextSize(1);
  musTrunc(sub, mBgTw / 6);
  s.setTextColor(T().subtext);
  s.setCursor(mBgTx, ty + n * 18 + 4); s.print(sub);

  {                                                  // MUS_COVER_EQ_V1: visualizer spektrum di antara judul dan bar progres
    int eqBot = mBgBarY - 6;
    int eh = eqBot - (ty + n * 18 + 16);
    if (eh > 30) eh = 30;
    if (eh >= 6) {
      int sX = mEqX, sY = mEqY, sW = mEqW, sH = mEqH;
      mEqX = mBgBarX; mEqW = mBgBarW; mEqH = eh; mEqY = eqBot - eh;
      musDrawEq(s, playing);
      mEqX = sX; mEqY = sY; mEqW = sW; mEqH = sH;
    }
  }

  char t1[12], t2[12];                               // progres + waktu
  musFmtTime(t1, musLoaded ? musPlayedMs : 0);
  if (musLoaded && musDurMs > 0) musFmtTime(t2, musDurMs); else strcpy(t2, "--:--");
  float pr = (musDurMs > 0) ? (float)musPlayedMs / (float)musDurMs : 0.f;
  if (pr > 1.f) pr = 1.f;
  int fw = musLoaded ? (int)(pr * mBgBarW) : 0;
  nyxAaRR(s, mBgBarX, mBgBarY + 1, mBgBarW, 4, 2, blend565(T().bg, T().text, 40));
  if (fw > 3) nyxAaRR(s, mBgBarX, mBgBarY + 1, fw, 4, 2, acc);
  if (glOk && fw > 6) s.drawFastHLine(mBgBarX + 2, mBgBarY + 1, fw - 4, blend565(acc, 0xFFFF, 110));   // MUS_LIQUID_V1: kilau isi progres
  if (musLoaded) {
    nyxAaCircle(s, mBgBarX + fw, mBgBarY + 3, 7, blend565(T().bg, acc, 80));
    nyxAaCircle(s, mBgBarX + fw, mBgBarY + 3, 4, T().text);
  }
  s.setTextColor(T().text); s.setCursor(mBgBarX, mBgBarY + 11); s.print(t1);
  s.setTextColor(T().subtext); s.setCursor(mBgBarX + mBgBarW - s.textWidth(t2), mBgBarY + 11); s.print(t2);

  if (!glOk) { musGlassDot(s, mBgPrevX, mBgCy, 18); musGlassDot(s, mBgNextX, mBgCy, 18); }   // MUS_GLASS_V1 (cadangan)
  musDrawIcon(s, 0, mBgPrevX, mBgCy, T().text);      // kontrol
  musDrawIcon(s, 1, mBgNextX, mBgCy, T().text);
  uint16_t pc = (musPressCtl == 1) ? blend565(acc, T().bg, 70) : acc;
  nyxAaCircle(s, mBgPlayX, mBgCy, mPlayR + 6, blend565(s.readPixel(mBgPlayX, mBgCy - mPlayR - 8), acc, 70));   // MUS_GLASS_V1: halo ikut latar kaca
  nyxAaCircle(s, mBgPlayX, mBgCy, mPlayR + 2, pc);
  if (glOk) {                                        // MUS_LIQUID_V1: kilau cembung di separuh atas + ring terang
    const int R = mPlayR + 2, span = R * 2 / 3;
    for (int j = 0; j < span; j++) {
      int yy = mBgCy - R + 2 + j;
      float dyy = (float)(yy - mBgCy), q = (float)R * (float)R - dyy * dyy;
      if (q <= 0.0f) continue;
      int hw = (int)sqrtf(q) - 3; if (hw < 2) continue;
      s.drawFastHLine(mBgPlayX - hw, yy, hw * 2, blend565(pc, 0xFFFF, (uint8_t)(78 - (78 * j) / span)));
    }
    nyxAaRRRing(s, mBgPlayX - R, mBgCy - R, R * 2, R * 2, R, blend565(pc, 0xFFFF, 90));
  }
  musDrawIcon(s, playing ? 3 : 2, mBgPlayX, mBgCy, T().bg);
  musLyDrawPill(s, acc);                             // LYRICS_V1: tombol Lirik
}

static void musMiniEq(LGFX_Sprite& s, int x, int yBase, bool playing, uint16_t col) {
  uint32_t t = millis();
  for (int i = 0; i < 3; i++) {
    float f = playing ? (0.25f + 0.75f * fabsf(sinf(t * 0.006f * (1.f + 0.4f * i) + i * 2.1f))) : 0.2f;
    int h = 3 + (int)(f * 11);
    s.fillRect(x + i * 5, yBase - h, 3, h, col);
  }
}

static void musLsSet(float px);                       // MUS_UX_V1 (definisi di blok halaman Online)
static float musLsGet();
static void musLsDrawBar(LGFX_Sprite& s, int top, int bot, int n);
static void musDrawList(LGFX_Sprite& s) {   // MUS_FLAT_V1: baris datar + garis pemisah
  int n = musListCount();
  musLsSet(musLsGet());                             // MUS_UX_V1: rapikan posisi (daftar bisa menyusut)
  musHead(s, RPTR("Daftar Lagu"));
  char cnt[16]; snprintf(cnt, sizeof(cnt), RPTR("%d lagu"), n);
  s.setTextSize(1); s.setTextColor(T().subtext);
  s.setCursor(SCR_W - 12 - s.textWidth(cnt), mHdrY + 5); s.print(cnt);

  int maxc = (SCR_W - 80) / 6;
  int lTop = 48, lBot = mBotY - 4;
  if (n == 0) {                                     // MUS_UX_V1: layar kosong di tengah
    int cy = lTop + 34;
    nyxAaCircle(s, SCR_W / 2, cy, 20, blend565(T().bg, T().text, 28));
    nyxAaCircle(s, SCR_W / 2, cy, 6, blend565(T().bg, T().text, 70));
    musDrawLabel(s, RPTR("Tidak ada MP3 di folder /music"), 0, cy + 30, SCR_W, 12, T().text);
    musDrawLabel(s, RPTR("(atau di root SD). Taruh file lalu"), 0, cy + 46, SCR_W, 12, T().subtext);
    musDrawLabel(s, RPTR("buka ulang app ini."), 0, cy + 60, SCR_W, 12, T().subtext);
  }
  s.setClipRect(0, lTop, SCR_W, lBot - lTop);       // MUS_UX_V1: baris boleh terpotong di tepi saat digeser
  for (int r = 0; ; r++) {
    int idx = musListTop + r;
    if (idx >= n) break;
    int y = lTop + r * 30 - musLsFrac;
    if (y >= lBot) break;
    bool cur = (idx == musCur), prs = (idx == musPressRow);
    musRowBg(s, y, cur, prs);
    char num[12]; snprintf(num, sizeof(num), "%d", idx + 1);
    s.setTextSize(1); s.setTextColor(cur ? T().accent : T().subtext);
    s.setCursor(34 - s.textWidth(num), y + 10); s.print(num);
    char nm[64]; musGetTitle(nm, sizeof(nm), idx);
    musTrunc(nm, maxc);
    s.setTextColor(T().text); s.setCursor(46, y + 10); s.print(nm);
    if (cur) musMiniEq(s, SCR_W - 18 - 14, y + 22, musLoaded && !musPaused, T().accent);
  }
  s.clearClipRect();
  musLsDrawBar(s, lTop, lBot, n);                   // MUS_UX_V1: scrollbar mengikuti posisi piksel

  int bw3 = (SCR_W - 24 - 18) / 4;                  // JAM_UI_V1: 4 tombol (▲ ▼ Online Pemutar)
  int bx0 = 12, bx1 = 12 + bw3 + 6, bxJ = 12 + 2 * (bw3 + 6), bx2 = 12 + 3 * (bw3 + 6);
  musBtnGhost(s, bx0, bw3); musArrow(s, bx0, bw3, true);
  musBtnGhost(s, bx1, bw3); musArrow(s, bx1, bw3, false);
  musBtnGhost(s, bxJ, bw3); musDrawLabel(s, "Online", bxJ, mBotY, bw3, mBotH, T().accent);
  musBtnSolid(s, bx2, bw3, T().accent); musDrawLabel(s, RPTR("Pemutar"), bx2, mBotY, bw3, mBotH, T().bg);
}

// =====================================================================
//  JAM_UI_V1: halaman ONLINE (musPage == 4) -- cari / jelajah lagu Jamendo, ketuk = putar
// =====================================================================
#define MJ_GO_W 46
#define MJ_PL_W  96                                 // MUS_PLST_V2: lebar tombol Playlist di bar bawah
#define MJ_ADD_HIT 72                               // MUS_PLST_V2: area sentuh tombol +/- di kanan baris (px dari tepi kanan)
#define MJ_SRC_W 54                                 // AUDIUS_V1: chip sumber (Jamendo / Audius)
static int musJamSrcX() { return SCR_W - 12 - MJ_GO_W - 4 - MJ_SRC_W; }
static const char* const MJ_CHIP_LB[5]  = { "Hits", "Pop", "Rock", "Lofi", "Jazz" };
static const char* const MJ_CHIP_TAG[5] = { "", "pop", "rock", "lofi", "jazz" };

static bool musJamKbOn()  { return kbVisible && kbTarget == &musJamQuery; }
static int  musJamBoxY()  { return mHdrY - 2; }
static int  musJamChipY() { return mHdrY + 24; }
static int  musJamTopY()  { return mHdrY + 50; }
static int  musJamBot()   { return musJamKbOn() ? kbY() - 4 : mBotY - 4; }
static int  musJamRows()  { int r = (musJamBot() - musJamTopY()) / 30; return r < 0 ? 0 : r; }

// =====================================================================
//  MUS_UX_V1: geser daftar (Daftar Lagu & Online) dengan momentum, ketuk saat jari dilepas + sorotan baris;
//  di pemutar: sorotan tombol yang ditekan, geser kiri/kanan di cover/judul = lagu sebelum/berikut.
//  Posisi daftar = musListTop/musJamTop (baris pertama) + musLsFrac (0..29 px) -> semua kode lama tetap berlaku.
// =====================================================================
static bool  musLsActive() { return musPage == 1 || (musPage == 4 && !musJamKbOn()); }
static int   musLsTopY()   { return musPage == 4 ? musJamTopY() : 48; }
static int   musLsBotY()   { return musPage == 4 ? musJamBot()  : mBotY - 4; }
static int   musLsN()      { return musPage == 4 ? jamCount()   : musListCount(); }
static int&  musLsRow()    { return musPage == 4 ? musJamTop    : musListTop; }
static int   musLsMax()    { int m = musLsN() * 30 - 2 - (musLsBotY() - musLsTopY()); return m < 0 ? 0 : m; }
static float musLsGet()    { return (float)musLsRow() * 30.f + (float)musLsFrac; }
static void  musLsSet(float px) {
  float mx = (float)musLsMax();
  if (px > mx) px = mx;
  if (px < 0.f) px = 0.f;
  int r = (int)(px / 30.f);
  int f = (int)(px - (float)r * 30.f);
  if (f < 0) f = 0; if (f > 29) f = 29;
  musLsRow() = r; musLsFrac = f;
}
static int musLsRowAt(int y) {
  int rel = y - musLsTopY() + musLsFrac;
  if (rel < 0) return -1;
  int idx = musLsRow() + rel / 30;
  return (idx < musLsN()) ? idx : -1;
}
static void musLsDrawBar(LGFX_Sprite& s, int top, int bot, int n) {
  int vh = bot - top, total = n * 30 - 2, mx = total - vh;
  if (mx <= 0 || vh <= 4) return;
  int trackH = vh - 2, thumbH = (trackH * vh) / total;
  if (thumbH < 12) thumbH = 12;
  if (thumbH > trackH) thumbH = trackH;
  int thumbY = top + (int)((float)(trackH - thumbH) * musLsGet() / (float)mx);
  nyxAaRR(s, SCR_W - 9, top, 3, trackH, 1, blend565(T().bg, T().text, 30));
  nyxAaRR(s, SCR_W - 9, thumbY, 3, thumbH, 1, T().accent);
}
static void musLsGlideTick(uint32_t now) {
  musWaGlideTick(now);                           // WINAMP_SKIN_V1: playlist Amp meluncur
  if (!musLsGlide) return;
  if (!(musPage == 1 || musPage == 4) || musPtrMode == 3) { musLsGlide = false; musPtrVel = 0.f; return; }
  uint32_t dt = now - musLsGlideT;
  if (dt == 0) return;
  if (dt > 50) dt = 50;
  musLsGlideT = now;
  float px = musLsGet() + musPtrVel * (float)dt;
  if (px < 0.f || px > (float)musLsMax()) {
    float mx = (float)musLsMax();
    if (musPage == 1 && mx > 0.f) {                 // MUS_WRAP_V1: daftar lagu lokal -- lewat ujung = muter ke ujung seberang
      if (px > mx) { px -= mx; if (px > mx) px = 0.f; }
      else         { px += mx; if (px < 0.f) px = 0.f; }
    } else { musLsGlide = false; musPtrVel = 0.f; }   // mentok ujung: berhenti
  }
  musLsSet(px);
  musPtrVel *= (1.0f - 0.0045f * (float)dt);
  if (musPtrVel < 0.02f && musPtrVel > -0.02f) { musLsGlide = false; musPtrVel = 0.f; }
  needRedraw = true;
}
// jari menyentuh area daftar? true = ditangani (ketuk baru dijalankan saat jari dilepas)
static bool musLsDown(int x, int y) {
  if (!musLsActive()) return false;
  if (y < musLsTopY() || y >= musLsBotY()) return false;
  bool wasGliding = musLsGlide;
  musLsGlide = false; musPtrVel = 0.f;
  musPtrMode = wasGliding ? 2 : 1;                 // sentuhan yang menghentikan glide tidak boleh membuka lagu
  musPtrX0 = x; musPtrY0 = y; musPtrLastY = y;
  musPtrT0 = millis(); musPtrMoveT = musPtrT0;
  musPressRow = wasGliding ? -1 : musLsRowAt(y);
  needRedraw = true;
  return true;
}
// =====================================================================
//  MUS_PLST_V1 -- playlist lagu online (disimpan di NVS "music"/"plst"; hanya disentuh dari thread UI, bukan musTask)
//  Format: satu baris per lagu  judul \t artis \t detik \t url \t cover \n   (tab/baris-baru di dalam field diganti spasi)
// =====================================================================
#define MUS_PLST_CAP 8192
#define MUS_PLST_MAX 30
static char* musPlstBuf = nullptr;
static int   musPlstLen = 0;
static bool  musPlstOk  = false;

static bool musPlstEnsure() {
  if (musPlstOk) return true;
  if (!musPlstBuf) musPlstBuf = (char*)heap_caps_malloc(MUS_PLST_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!musPlstBuf) return false;
  musPlstLen = 0; musPlstBuf[0] = 0;
  Preferences p; p.begin("music", false);
  size_t n = p.getBytesLength("plst");
  if (n > 0 && n < (size_t)MUS_PLST_CAP) { musPlstLen = (int)p.getBytes("plst", musPlstBuf, n); if (musPlstLen < 0) musPlstLen = 0; musPlstBuf[musPlstLen] = 0; }
  p.end();
  musPlstOk = true;
  return true;
}
static bool musPlstSave() {
  Preferences p; p.begin("music", false);
  bool ok = true;
  if (musPlstLen > 0) ok = (p.putBytes("plst", musPlstBuf, (size_t)musPlstLen) == (size_t)musPlstLen);
  else p.remove("plst");
  p.end();
  return ok;
}
static int musPlstCount() {
  int n = 0;
  for (int i = 0; i < musPlstLen; i++) if (musPlstBuf[i] == '\n') n++;
  return n;
}
static void musPlstCp(char* dst, int cap, const char* src, int len) {
  if (len > cap - 1) len = cap - 1;
  if (len < 0) len = 0;
  memcpy(dst, src, (size_t)len); dst[len] = 0;
}
// indeks baris yang URL-nya sama, atau -1
static int musPlstFind(const char* url) {
  if (!url || !url[0] || !musPlstEnsure()) return -1;
  int ul = (int)strlen(url), n = 0;
  const char* p = musPlstBuf;
  while (*p) {
    const char* e = strchr(p, '\n'); if (!e) e = p + strlen(p);
    const char* f = p; int t = 0;
    while (f < e && t < 3) { if (*f == '\t') t++; f++; }
    const char* ue = f; while (ue < e && *ue != '\t') ue++;
    if ((int)(ue - f) == ul && strncmp(f, url, (size_t)ul) == 0) return n;
    n++;
    p = (*e) ? e + 1 : e;
  }
  return -1;
}
static void musPlstClean(char* t) { for (; *t; t++) if (*t == '\t' || *t == '\n' || *t == '\r') *t = ' '; }
// 1 = ditambah, 0 = sudah ada, -1 = gagal/tak ada URL, -2 = penuh, -3 = gagal simpan
// MUS_PLST_V2: versi mentah (judul/artis/durasi/url/cover diberikan langsung) supaya halaman player bisa menambah lagu yang sedang diputar
static int musPlstAddRaw(const char* title, const char* artist, int dur, const char* u, const char* img) {
  if (!musPlstEnsure()) return -1;
  if (!u || !u[0]) return -1;
  if (musPlstFind(u) >= 0) return 0;
  if (musPlstCount() >= MUS_PLST_MAX) return -2;
  char t[JAM_TITLE_LEN], a[JAM_ARTIST_LEN], im[JAM_IMG_LEN];
  strncpy(t, title ? title : "", sizeof(t) - 1);    t[sizeof(t) - 1] = 0;   musPlstClean(t);
  strncpy(a, artist ? artist : "", sizeof(a) - 1);  a[sizeof(a) - 1] = 0;   musPlstClean(a);
  strncpy(im, img ? img : "", sizeof(im) - 1);      im[sizeof(im) - 1] = 0; musPlstClean(im);
  static char line[JAM_TITLE_LEN + JAM_ARTIST_LEN + JAM_URL_LEN + JAM_IMG_LEN + 24] EXT_RAM_BSS_ATTR;
  int L = snprintf(line, sizeof(line), "%s\t%s\t%d\t%s\t%s\n", t, a, dur, u, im);
  if (L <= 0 || L >= (int)sizeof(line) || musPlstLen + L >= MUS_PLST_CAP) return -2;
  memcpy(musPlstBuf + musPlstLen, line, (size_t)L); musPlstLen += L; musPlstBuf[musPlstLen] = 0;
  if (!musPlstSave()) { musPlstLen -= L; musPlstBuf[musPlstLen] = 0; return -3; }
  return 1;
}
static int musPlstAddJam(int idx) { return musPlstAddRaw(jamTitle(idx), jamArtist(idx), (int)jamDurSec(idx), jamUrl(idx), jamImg(idx)); }
static bool musPlstRemoveAt(int n) {
  if (!musPlstEnsure() || n < 0) return false;
  const char* p = musPlstBuf; int k = 0;
  while (*p && k < n) { const char* e = strchr(p, '\n'); if (!e) return false; p = e + 1; k++; }
  if (!*p) return false;
  const char* e = strchr(p, '\n'); if (!e) e = p + strlen(p); else e++;
  int a = (int)(p - musPlstBuf), b = (int)(e - musPlstBuf);
  memmove(musPlstBuf + a, musPlstBuf + b, (size_t)(musPlstLen - b + 1));
  musPlstLen -= (b - a);
  return musPlstSave();
}
// muat playlist ke daftar online (jamTracks) supaya putar / berikutnya / cover memakai jalur yang sama
static void musPlstShow() {
  if (jamBusy()) { showToast(RPTR("Masih memuat...")); return; }
  if (!musPlstEnsure()) { showToast(RPTR("RAM tidak cukup")); return; }
  if (!jamTracks) jamTracks = (JamTrack*)heap_caps_malloc(sizeof(JamTrack) * JAM_MAX_TRACKS, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!jamTracks) { showToast(RPTR("RAM tidak cukup")); return; }
  int n = 0;
  const char* p = musPlstBuf;
  while (*p && n < JAM_MAX_TRACKS) {
    const char* e = strchr(p, '\n'); if (!e) e = p + strlen(p);
    JamTrack& t = jamTracks[n];
    t.title[0] = t.artist[0] = t.url[0] = t.img[0] = 0; t.durSec = 0;
    const char* q = p; int fi = 0;
    while (fi < 5 && q <= e) {
      const char* fe = q; while (fe < e && *fe != '\t') fe++;
      int len = (int)(fe - q);
      if (fi == 0) musPlstCp(t.title, sizeof(t.title), q, len);
      else if (fi == 1) musPlstCp(t.artist, sizeof(t.artist), q, len);
      else if (fi == 2) { char d[8]; musPlstCp(d, sizeof(d), q, len); t.durSec = (uint16_t)atoi(d); }
      else if (fi == 3) musPlstCp(t.url, sizeof(t.url), q, len);
      else              musPlstCp(t.img, sizeof(t.img), q, len);
      fi++; q = fe + 1;
    }
    if (t.url[0]) n++;
    p = (*e) ? e + 1 : e;
  }
  jamN = n; jamResF = n;
  musJamTag = -2; musJamOpened = true; musJamQuery = "";
  if (musJamKbOn()) { kbVisible = false; kbTarget = nullptr; }
  musJamTop = 0; musLsFrac = 0; needRedraw = true;
}
static void musPlstToastAdd(int r) {
  if (r == 1)       showToast(RPTR("Ditambahkan ke playlist"));
  else if (r == 0)  showToast(RPTR("Sudah ada di playlist"));
  else if (r == -2) showToast(RPTR("Playlist penuh"));
  else              showToast(RPTR("Gagal menyimpan playlist"));
}
// ketuk ikon di baris ke-idx daftar online: tambah / hapus
static void musPlstToggle(int idx) {
  if (idx < 0 || idx >= jamCount()) return;
  int at = musPlstFind(jamUrl(idx));
  if (at >= 0) {
    if (musPlstRemoveAt(at)) {
      showToast(RPTR("Dihapus dari playlist"));
      if (musJamTag == -2) { int keep = musJamTop; musPlstShow(); int mx = jamCount() - 1; if (mx < 0) mx = 0; musJamTop = keep < mx ? keep : mx; }
    } else showToast(RPTR("Gagal menyimpan playlist"));
  } else {
    musPlstToastAdd(musPlstAddJam(idx));
  }
  needRedraw = true;
}
// MUS_PLST_V2: lagu online yang sedang diputar sudah ada di playlist?
static bool musNetInPlst() { return musNetMode && musNetUrl[0] && musPlstFind(musNetUrl) >= 0; }
// MUS_PLST_V2: tombol "+ Playlist" di halaman player: tambah / hapus lagu yang sedang diputar
// (memakai salinan musNetUrl, bukan indeks daftar -> aman walau daftar Online sudah dicari ulang; daftar tidak dimuat ulang jadi indeks musNetCur tetap valid)
static void musNetPlstToggle() {
  if (!musNetMode || !musNetUrl[0]) { showToast(RPTR("Tidak ada lagu online")); return; }
  int at = musPlstFind(musNetUrl);
  if (at >= 0) {
    if (musPlstRemoveAt(at)) showToast(RPTR("Dihapus dari playlist"));
    else showToast(RPTR("Gagal menyimpan playlist"));
  } else {
    musPlstToastAdd(musPlstAddRaw(musNetTitle, musNetArtist, musNetDurSec, musNetUrl, musNetImg));
  }
  needRedraw = true;
}
// pil "+ Playlist" / "Di Playlist" untuk halaman player
static void musDrawPlPill(LGFX_Sprite& s, int x, int y, int w, int h, bool on, bool down) {
  uint16_t fg;
  if (on)        { nyxAaRR(s, x, y, w, h, h / 2, T().accent); fg = T().bg; }
  else if (down) { nyxAaRR(s, x, y, w, h, h / 2, blend565(T().bg, T().accent, 110)); fg = T().text; }
  else           { nyxAaRRRing(s, x, y, w, h, h / 2, musLn()); fg = T().text; }
  const char* lb = on ? RPTR("Di Playlist") : RPTR("+ Playlist");
  s.setTextSize(1); s.setTextColor(fg);
  s.setCursor(x + (w - s.textWidth(lb)) / 2, y + (h - 8) / 2); s.print(lb);
}
// MUS_PLST_V2: tombol di kanan baris: pil 44x22 (area sentuh MJ_ADD_HIT px, jauh lebih mudah dari ikon bulat 16 px).
//   "+" = belum di playlist, centang = sudah, "x" merah = hapus (hanya di tampilan Playlist)
static void musPlstBtn(LGFX_Sprite& s, int rowY, bool on, bool rem, bool down) {
  const int w = 44, h = 22;
  int x = SCR_W - 18 - 4 - w, y = rowY + 4, cx = x + w / 2, cy = y + h / 2;
  uint16_t gc;
  if (down)            { nyxAaRR(s, x, y, w, h, h / 2, blend565(T().bg, T().accent, 110)); gc = T().text; }
  else if (on && !rem) { nyxAaRR(s, x, y, w, h, h / 2, T().accent);                        gc = T().bg; }
  else if (rem)        { nyxAaRRRing(s, x, y, w, h, h / 2, T().danger);                     gc = T().danger; }
  else                 { nyxAaRRRing(s, x, y, w, h, h / 2, musLn());                        gc = T().text; }
  if (rem) {
    for (int d = 0; d < 2; d++) { s.drawLine(cx - 4 + d, cy - 4, cx + 4 + d, cy + 4, gc); s.drawLine(cx + 4 + d, cy - 4, cx - 4 + d, cy + 4, gc); }
  } else if (on) {
    s.drawLine(cx - 5, cy, cx - 2, cy + 4, gc);     s.drawLine(cx - 2, cy + 4, cx + 5, cy - 4, gc);
    s.drawLine(cx - 5, cy + 1, cx - 2, cy + 5, gc); s.drawLine(cx - 2, cy + 5, cx + 5, cy - 3, gc);
  } else {
    s.fillRect(cx - 5, cy - 1, 11, 2, gc); s.fillRect(cx - 1, cy - 5, 2, 11, gc);
  }
}

// jari bergeser (event held)
static void musPtrMove(int x, int y) {
  if (musPtrMode >= 7 && musPtrMode <= 9) { musWaMove(x, y); musPtrLastY = y; return; }   // WINAMP_SKIN_V1: playlist / volume Amp
  if (musPtrMode == 1 || musPtrMode == 2) {
    if (abs(y - musPtrY0) > 8) { musPtrMode = 3; musPressRow = -1; needRedraw = true; }
  }
  if (musPtrMode == 3) {
    uint32_t nw = millis(), dt = nw - musPtrMoveT;
    if (dt < 1) dt = 1;
    musPtrMoveT = nw;
    musPtrVel = musPtrVel * 0.5f + ((float)(musPtrLastY - y) / (float)dt) * 0.5f;
    musLsSet(musLsGet() + (float)(musPtrLastY - y));
    needRedraw = true;
  } else if (musPtrMode == 5 || musPtrMode == 6) {
    int dx = x - musPtrX0, dy = y - musPtrY0;
    musPtrDx = dx;
    if (musPtrMode == 5 && abs(dx) > 14 && abs(dx) > abs(dy)) musPtrMode = 6;
    else if (musPtrMode == 5 && abs(dy) > 24) musPtrMode = 0;     // geser tegak = batal
    if (musPtrMode == 6) needRedraw = true;
  }
  musPtrLastY = y;
}
// jari diangkat
static void musPtrUp() {
  int mode = musPtrMode, pr = musPressRow, dx = musPtrDx;
  uint32_t now = millis();
  musPtrMode = 0; musPressRow = -1; musPressCtl = 0; musPtrDx = 0;
  musWaPress = 0;                                                                 // WINAMP_SKIN_V1
  if (mode == 7 || mode == 8) {
    musWaUp(mode, pr, now);
  } else if (mode == 1 && pr >= 0 && now - musPtrT0 < 700 && pr < musLsN()) {            // ketuk baris
    if (musPage == 4 && musPtrX0 >= SCR_W - MJ_ADD_HIT) { musPlstToggle(pr); vibTap(); }   // MUS_PLST_V2: tombol +/- (area sentuh lebar)
    else {
    if (musPage == 4) musPost('J', pr, nullptr); else musPost('p', pr, nullptr);
    musPage = 0; vibTap();
    }
  } else if (mode == 3) {                                                         // lepas setelah geser -> meluncur
    if (now - musPtrMoveT < 90 && musLsMax() > 0) {
      if (musPtrVel > 3.0f) musPtrVel = 3.0f;
      if (musPtrVel < -3.0f) musPtrVel = -3.0f;
      if (musPtrVel > 0.05f || musPtrVel < -0.05f) { musLsGlide = true; musLsGlideT = now; }
    }
  } else if (mode == 5 && now - musPtrT0 < 700) {                                 // MUS_COVER_V2: ketuk cover = cover besar, ketuk judul = play/jeda
    if (musHit(musPtrX0, musPtrY0, mCovX - 4, mCovY - 4, mCovS + 8, mCovS + 8)) { musPage = 5; vibTap(); }
    else { musPost('u', 0, nullptr); vibTap(); }
  } else if (mode == 6) {                                                         // geser kiri = berikutnya, kanan = sebelumnya
    if (dx <= -50)     { musPost('n', 0, nullptr); vibTap(); }
    else if (dx >= 50) { musPost('b', 0, nullptr); vibTap(); }
  }
  needRedraw = true;
}


static void musJamFetch(const char* q, const char* tag) {
  if (WiFi.status() != WL_CONNECTED) { showToast(RPTR("WiFi belum terhubung")); return; }
  if (!jamSearchAsync(q, tag)) { showToast(jamBusy() ? RPTR("Masih memuat...") : RPTR("Gagal memulai pencarian")); return; }
  musJamTop = 0; musLsFrac = 0; needRedraw = true;
}
static void musOpenJam() {                          // dipakai chip header & tombol di Daftar
  musPage = 4; musJamTop = 0;
  musLsFrac = 0;
  if (!musJamOpened && jamCount() == 0 && !jamBusy()) { musJamOpened = true; musJamTag = 0; musJamFetch("", ""); }
  else if (musNetMode && musNetCur >= 0 && musNetCur < jamCount()) {           // MUS_UX_V1: buka di lagu yang sedang main
    int t = musNetCur - musJamRows() / 2; if (t < 0) t = 0;
    musJamTop = t; musLsSet(musLsGet());
  }
}
static void musJamSubmit() {
  if (musJamKbOn()) { kbVisible = false; kbTarget = nullptr; }
  String q = musJamQuery; q.trim();
  if (q.length() == 0) { musJamTag = 0; musJamFetch("", ""); return; }
  musJamTag = -1;
  if (WiFi.status() == WL_CONNECTED) shRecord(SH_JAM, q.c_str());   // SEARCH_HIST_V1
  musJamFetch(q.c_str(), "");
}

// AUDIUS_V1: ganti sumber Jamendo <-> Audius. Daftar lama dibuang; kalau ada ketikan, dicari lagi di sumber baru.
static void musJamSwitchSrc() {
  if (jamBusy()) { showToast(RPTR("Masih memuat...")); return; }
  if (musJamKbOn()) { kbVisible = false; kbTarget = nullptr; }
  jamSetSource(jamSrc == JAM_SRC_AUDIUS ? JAM_SRC_JAMENDO : JAM_SRC_AUDIUS);
  musPrefsDirty = true; musPrefsMs = millis();
  showToast(jamSrc == JAM_SRC_AUDIUS ? "Sumber: Audius" : "Sumber: Jamendo");
  musJamOpened = true;
  String q = musJamQuery; q.trim();
  if (q.length() > 0) { musJamTag = -1; musJamFetch(q.c_str(), ""); }
  else                { musJamTag = 0;  musJamFetch("", ""); }
}

// MUS_PLST_V2: mini-player di bar bawah halaman Online: lagu yang sedang main + progres; ketuk lingkaran = putar/jeda, ketuk sisanya = buka pemutar
static void musDrawMiniBar(LGFX_Sprite& s, int x, int w) {
  bool loaded = musLoaded, playing = musLoaded && !musPaused;
  char t1[64] = "", t2[40] = "";
  if (musNetMode) { strncpy(t1, musNetTitle, sizeof(t1) - 1); strncpy(t2, musNetArtist, sizeof(t2) - 1); }
  else if (loaded && musCur >= 0) { musGetTitle(t1, sizeof(t1), musCur); strncpy(t2, RPTR("Daftar lagu"), sizeof(t2) - 1); }
  if (!t1[0]) { strncpy(t1, RPTR("Belum ada lagu"), sizeof(t1) - 1); strncpy(t2, RPTR("Ketuk untuk buka pemutar"), sizeof(t2) - 1); }
  nyxAaRR(s, x, mBotY, w, mBotH, mBotH / 2, blend565(T().bg, T().accent, 48));
  int cx = x + 16, cy = mBotY + mBotH / 2;
  nyxAaCircle(s, cx, cy, 10, T().accent);
  if (playing) { s.fillRect(cx - 4, cy - 5, 3, 10, T().bg); s.fillRect(cx + 1, cy - 5, 3, 10, T().bg); }
  else         nyxAaTri(s, cx - 3, cy - 5, cx - 3, cy + 5, cx + 5, cy, T().bg);
  int maxc = (w - 34 - 24) / 6;
  musTrunc(t1, maxc); musTrunc(t2, maxc);
  s.setTextSize(1);
  s.setTextColor(T().text);    s.setCursor(x + 34, mBotY + 3);  s.print(t1);
  s.setTextColor(T().subtext); s.setCursor(x + 34, mBotY + 13); s.print(t2);
  int ax = x + w - 14;                                              // chevron: buka pemutar
  for (int d = 0; d < 2; d++) { s.drawLine(ax - 2 + d, cy - 5, ax + 2 + d, cy, T().subtext); s.drawLine(ax + 2 + d, cy, ax - 2 + d, cy + 5, T().subtext); }
  int lx = x + 34, lw = w - 34 - 24;                                // progres
  if (lw > 8) {
    nyxAaRR(s, lx, mBotY + mBotH - 5, lw, 2, 1, blend565(T().bg, T().text, 40));
    if (loaded && musDurMs > 0) {
      float pr = (float)musPlayedMs / (float)musDurMs; if (pr > 1.f) pr = 1.f;
      int fw = (int)(pr * lw); if (fw > 2) nyxAaRR(s, lx, mBotY + mBotH - 5, fw, 2, 1, T().accent);
    }
  }
}

static void musDrawJam(LGFX_Sprite& s) {
  uint16_t chip = musLn();
  bool kbOn = musJamKbOn();
  bool busy = jamBusy();
  s.setTextSize(1);

  // kotak cari + tombol Cari  (MUS_FLAT_V1: kotak datar, bingkai aksen saat mengetik)
  int by = musJamBoxY(), bx = 12, bw = musJamSrcX() - 4 - bx;     // AUDIUS_V1: ruang untuk chip sumber
  nyxAaRR(s, bx, by, bw, 22, 6, T().surface);
  nyxAaRRRing(s, bx, by, bw, 22, 6, kbOn ? (uint16_t)T().accent : chip);
  char q[48]; strncpy(q, musJamQuery.c_str(), sizeof(q) - 1); q[sizeof(q) - 1] = 0;
  musTrunc(q, (bw - (musJamQuery.length() > 0 ? 40 : 24)) / 6);   // MUS_UX_V1: ruang tombol x
  s.setTextColor(q[0] ? T().text : T().subtext);
  s.setCursor(bx + 10, by + 7); s.print(q[0] ? q : RPTR("cari lagu / artis"));
  if (kbOn && ((millis() / 500) & 1)) { int cw = q[0] ? s.textWidth(q) : 0; s.fillRect(bx + 10 + cw + 1, by + 5, 1, 12, T().accent); }
  if (musJamQuery.length() > 0) {                    // MUS_UX_V1: tombol hapus teks (x)
    int xx = bx + bw - 13, yy = by + 11;
    for (int d = 0; d < 2; d++) {
      s.drawLine(xx - 4 + d, yy - 4, xx + 4 + d, yy + 4, T().subtext);
      s.drawLine(xx + 4 + d, yy - 4, xx - 4 + d, yy + 4, T().subtext);
    }
  }
  nyxAaRRRing(s, musJamSrcX(), by, MJ_SRC_W, 22, 6, chip);          // AUDIUS_V1: chip sumber
  musDrawLabel(s, jamSrcName(), musJamSrcX(), by, MJ_SRC_W, 22, T().accent2);
  nyxAaRR(s, SCR_W - 12 - MJ_GO_W, by, MJ_GO_W, 22, 6, T().accent);
  musDrawLabel(s, busy ? "..." : RPTR("Cari"), SCR_W - 12 - MJ_GO_W, by, MJ_GO_W, 22, T().bg);

  // chip genre: terpilih = blok aksen, lain = bingkai tipis
  int cw5 = (SCR_W - 24 - 16) / 5, cy = musJamChipY();
  for (int i = 0; i < 5; i++) {
    int x = 12 + i * (cw5 + 4); bool on = (i == musJamTag);
    if (on) nyxAaRR(s, x, cy, cw5, 20, 6, T().accent);
    else    nyxAaRRRing(s, x, cy, cw5, 20, 6, chip);
    musDrawLabel(s, MJ_CHIP_LB[i], x, cy, cw5, 20, on ? T().bg : T().text);
  }

  // daftar
  int n = jamCount(), top = musJamTopY(), rows = musJamRows();
  musLsSet(musLsGet());                             // MUS_UX_V1: rapikan posisi
  if (n == 0) {
    int tY = top + 6;
    if (busy) {
      for (int r = 0; r < rows && r < 5; r++) {      // MUS_UX_V1: rangka berdenyut selagi memuat
        int y = top + r * 30;
        uint8_t a = 60 + (uint8_t)(50.f * (0.5f + 0.5f * sinf(millis() * 0.006f - r * 0.8f)));
        s.drawFastHLine(12, y + 29, SCR_W - 30, musLn());                       // MUS_FLAT_V1
        nyxAaRR(s, 16, y + 8, 12, 12, 2, blend565(T().bg, T().text, (uint8_t)(a / 4)));
        nyxAaRR(s, 46, y + 6, 90 + (r * 37) % 70, 6, 3, blend565(T().bg, T().text, 35));
        nyxAaRR(s, 46, y + 17, 60 + (r * 23) % 50, 5, 2, blend565(T().bg, T().text, 22));
      }
    } else if (musJamTag == -2) {                                              // MUS_PLST_V1
      s.setTextColor(T().text);    s.setCursor(12, tY);      s.print(RPTR("Playlist masih kosong."));
      s.setTextColor(T().subtext); s.setCursor(12, tY + 14); s.print(RPTR("Ketuk tombol + di lagu online, atau + Playlist di pemutar."));
    } else if (jamSrc == JAM_SRC_JAMENDO && strcmp(JAM_CLIENT_ID, "ISI_CLIENT_ID_KAMU") == 0) {   // AUDIUS_V1
      s.setTextColor(T().danger);  s.setCursor(12, tY);      s.print(RPTR("JAM_CLIENT_ID belum diisi."));
      s.setTextColor(T().subtext); s.setCursor(12, tY + 14); s.print(RPTR("Daftar gratis: devportal.jamendo.com"));
      s.setCursor(12, tY + 28);                              s.print(RPTR("Atau ketuk chip sumber -> Audius (tanpa kunci)."));
    } else if (WiFi.status() != WL_CONNECTED) {
      s.setTextColor(T().text);    s.setCursor(12, tY);      s.print(RPTR("WiFi belum terhubung."));
      s.setTextColor(T().subtext); s.setCursor(12, tY + 14); s.print(RPTR("Sambungkan lewat Setting, lalu ketuk Cari."));
    } else if (jamLastResult() < 0) {
      s.setTextColor(T().danger);  s.setCursor(12, tY);      { char em[40]; snprintf(em, sizeof(em), RPTR("Gagal ambil data %s."), jamSrcName()); s.print(jamLastResult() == -3 ? RPTR("RAM tidak cukup.") : em); }
      s.setTextColor(T().subtext); s.setCursor(12, tY + 14); s.print(RPTR("Ketuk Cari untuk mencoba lagi."));
    } else if (musJamOpened || musJamTag == -1) {
      s.setTextColor(T().subtext); s.setCursor(12, tY);      s.print(RPTR("Tidak ada hasil."));
    } else {
      s.setTextColor(T().subtext); s.setCursor(12, tY);      s.print(RPTR("Ketuk Cari atau pilih genre."));
    }
  }
  int maxc = (SCR_W - 46 - 112) / 6;  // MUS_PLST_V2: ruang tombol playlist (lebih lebar)
  int bot = musJamBot();
  s.setClipRect(0, top, SCR_W, bot - top);          // MUS_UX_V1: baris boleh terpotong di tepi saat digeser
  for (int r = 0; ; r++) {
    int idx = musJamTop + r;
    if (idx >= n) break;
    int y = top + r * 30 - musLsFrac;
    if (y >= bot) break;
    bool cur = (musNetMode && idx == musNetCur), prs = (idx == musPressRow);
    bool addPrs = prs && musPtrX0 >= SCR_W - MJ_ADD_HIT;                     // MUS_PLST_V2: yang ditekan tombolnya, bukan barisnya
    musRowBg(s, y, cur, prs && !addPrs);                                     // MUS_FLAT_V1
    char num[12]; snprintf(num, sizeof(num), "%d", idx + 1);
    s.setTextColor(cur ? T().accent : T().subtext);
    s.setCursor(34 - s.textWidth(num), y + 10); s.print(num);
    char nm[64]; strncpy(nm, jamTitle(idx), sizeof(nm) - 1); nm[sizeof(nm) - 1] = 0; musTrunc(nm, maxc);
    char ar[40]; strncpy(ar, jamArtist(idx), sizeof(ar) - 1); ar[sizeof(ar) - 1] = 0; musTrunc(ar, maxc);
    s.setTextColor(T().text);    s.setCursor(46, y + 4);  s.print(nm);
    s.setTextColor(T().subtext); s.setCursor(46, y + 15); s.print(ar);
    if (cur) musMiniEq(s, SCR_W - 18 - 14 - 24 - 32, y + 22, musLoaded && !musPaused, T().accent);
    else { int d = jamDurSec(idx); if (d > 0) { char dt[12]; musFmtTime(dt, (uint32_t)d * 1000u); s.setTextColor(T().subtext); s.setCursor(SCR_W - MJ_ADD_HIT - 6 - s.textWidth(dt), y + 10); s.print(dt); } }
    { bool inP = musPlstFind(jamUrl(idx)) >= 0;                              // MUS_PLST_V2
      musPlstBtn(s, y, inP, inP && musJamTag == -2, addPrs); }
  }
  s.clearClipRect();
  musLsDrawBar(s, top, bot, n);                     // MUS_UX_V1: scrollbar mengikuti posisi piksel

  if (!kbOn) {                                      // MUS_PLST_V2: bar bawah = [Playlist] + mini-player. Panah & tombol Pemutar dibuang (daftar bisa digeser, ketuk lagu sudah membuka pemutar)
    int plw = MJ_PL_W, mx = 12 + plw + 6, mw = SCR_W - 12 - mx;
    char lb[24]; int pc = musPlstEnsure() ? musPlstCount() : 0;
    if (pc > 0) snprintf(lb, sizeof(lb), "%s %d", RPTR("Playlist"), pc); else snprintf(lb, sizeof(lb), "%s", RPTR("Playlist"));
    if (musJamTag == -2) { musBtnSolid(s, 12, plw, T().accent2); musDrawLabel(s, lb, 12, mBotY, plw, mBotH, T().bg); }
    else                 { musBtnGhost(s, 12, plw);              musDrawLabel(s, lb, 12, mBotY, plw, mBotH, T().accent2); }
    musDrawMiniBar(s, mx, mw);
  }
}

// jari baru menyentuh halaman Online (keyboard sudah ditangani di musicTouch)
static void musJamTouch(int x, int y) {
  bool kbOn = musJamKbOn();
  int by = musJamBoxY();
  bool rowBox = (y >= by - 2 && y <= by + 24);
  if (rowBox && x >= SCR_W - 12 - MJ_GO_W - 4 && x <= SCR_W - 6) { vibTap(); musJamSubmit(); needRedraw = true; return; }
  if (rowBox && x >= musJamSrcX() - 2 && x < SCR_W - 12 - MJ_GO_W - 4) { vibTap(); musJamSwitchSrc(); needRedraw = true; return; }   // AUDIUS_V1
  if (rowBox && musJamQuery.length() > 0 && x >= musJamSrcX() - 4 - 22 && x < musJamSrcX() - 2) {   // MUS_UX_V1: tombol x
    musJamQuery = ""; vibTap(); needRedraw = true; return;
  }
  if (rowBox && x >= 12 && x < musJamSrcX() - 2) {
    if (kbOn) { kbVisible = false; kbTarget = nullptr; }
    else { kbTarget = &musJamQuery; kbVisible = true; kbMode = KB_LOWER; }
    vibTap(); needRedraw = true; return;
  }
  if (kbOn) { kbVisible = false; kbTarget = nullptr; needRedraw = true; return; }   // ketuk di luar = tutup keyboard

  int cy = musJamChipY(), cw5 = (SCR_W - 24 - 16) / 5;
  if (y >= cy - 2 && y <= cy + 22) {
    for (int i = 0; i < 5; i++) {
      int x0 = 12 + i * (cw5 + 4);
      if (x >= x0 - 2 && x <= x0 + cw5 + 2) { musJamTag = i; musJamQuery = ""; vibTap(); musJamFetch("", MJ_CHIP_TAG[i]); needRedraw = true; return; }
    }
  }
  int n = jamCount(), rows = musJamRows();
  if (musLsDown(x, y)) return;                      // MUS_UX_V1: daftar -- ketuk dijalankan saat jari dilepas, bisa digeser
  (void)n; (void)rows;
  int plw = MJ_PL_W, mx = 12 + plw + 6, mw = SCR_W - 12 - mx;      // MUS_PLST_V2: [Playlist] + mini-player
  if (musHit(x, y, 12, mBotY - 3, plw, mBotH + 6)) {                // Playlist: bolak-balik Playlist <-> Online (Hits)
    vibTap();
    if (musJamTag == -2) {
      if (WiFi.status() != WL_CONNECTED) showToast(RPTR("WiFi belum terhubung"));
      else { musJamTag = 0; musJamFetch("", ""); }
    } else musPlstShow();
    needRedraw = true; return;
  }
  if (musHit(x, y, mx, mBotY - 3, 36, mBotH + 6)) { musPost('u', 0, nullptr); vibTap(); needRedraw = true; return; }   // putar / jeda
  if (musHit(x, y, mx, mBotY - 3, mw, mBotH + 6))  { musPage = 0; vibTap(); needRedraw = true; return; }                  // buka pemutar
}

static void musDrawScan(LGFX_Sprite& s) {   // MUS_FLAT_V1
  musHead(s, RPTR("Cari TWS"));
  if (musScanning) {                                // radar
    int rcx = SCR_W - 24, rcy = mHdrY + 9;
    int ph = (int)((millis() / 90) % 12);
    nyxAaCircle(s, rcx, rcy, 3, T().accent);
    nyxAaCircleRing(s, rcx, rcy, 3 + ph, blend565(T().bg, T().accent, (uint8_t)(255 - ph * 20)));
    nyxAaCircleRing(s, rcx, rcy, 3 + ((ph + 6) % 12), blend565(T().bg, T().accent, (uint8_t)(255 - ((ph + 6) % 12) * 20)));
  }
  s.setTextSize(1);
  s.setCursor(12, 47);
  if (!musCamAlive) { s.setTextColor(T().danger); s.print(RPTR("Modul BT tidak terdeteksi (cek kabel)")); }
  else if (musScanning) {
    s.setTextColor(T().subtext);
    int d = (millis() / 300) % 4;
    s.print(RPTR("Memindai")); for (int i = 0; i < d; i++) s.print(".");
  } else {
    s.setTextColor(T().subtext);
    s.print(musScanCount); s.print(RPTR(" perangkat. Ketuk untuk menyambung."));
  }

  int rows = musScanRows();
  int maxc = (SCR_W - 90) / 6;
  for (int r = 0; r < rows && r < musScanCount; r++) {
    int y = 58 + r * 30;
    s.drawFastHLine(12, y + 29, SCR_W - 24, musLn());
    musDrawSignal(s, 20, y + 7, musScanRssi[r]);
    char nm[40]; strncpy(nm, musScanName[r], sizeof(nm) - 1); nm[sizeof(nm) - 1] = 0;
    musTrunc(nm, maxc);
    s.setTextSize(1); s.setTextColor(T().text); s.setCursor(48, y + 10); s.print(nm);
    char rs[8]; snprintf(rs, sizeof(rs), "%d", (int)musScanRssi[r]);
    s.setTextColor(T().subtext); s.setCursor(SCR_W - 20 - s.textWidth(rs), y + 10); s.print(rs);
  }
  int bw3s = (SCR_W - 24 - 12) / 3;
  musBtnGhost(s, 12, bw3s);
  musDrawLabel(s, RPTR("Pindai"), 12, mBotY, bw3s, mBotH, T().text);
  if (musOutSpk) { musBtnSolid(s, 12 + bw3s + 6, bw3s, T().good); }
  else           { musBtnGhost(s, 12 + bw3s + 6, bw3s); }
  musDrawLabel(s, musOutSpk ? RPTR("Output: SPK") : RPTR("Output: BT"), 12 + bw3s + 6, mBotY, bw3s, mBotH, musOutSpk ? T().bg : T().text);
  musBtnSolid(s, 12 + (bw3s + 6) * 2, bw3s, T().accent);
  musDrawLabel(s, RPTR("Pemutar"), 12 + (bw3s + 6) * 2, mBotY, bw3s, mBotH, T().bg);
}

// =====================================================================
//  LAYAR RYNE (musPage == 3): lihat "otak" RYNE v2 langsung di HP
//    Tab Vibe  : peluang 8 vibe + 13 sinyal (fitur) yang dipakai filter vibe
//    Tab Selera: bobot bandit (energi/kecerahan/dinamika x 8 vibe) + ketidakpastiannya
//    Tab Lagu  : peta lagu (energi x kecerahan), warna = skor suka, + daftar paling disukai
//  Membaca engine langsung (tanpa kunci) -> hanya untuk tampilan; semua indeks dibatasi.
// =====================================================================
static uint8_t ryvTab = 0;
static int16_t ryvCell = -1;
static char    ryvInfo[96] EXT_RAM_BSS_ATTR = "";
static const char* const RYV_FEAT[RY_NF] = { "skip 10m", "skip 2m", "tuntas", "lama", "volume", "tren vol", "ulang-1", "energi", "cerah", "dinamik", "malam", "interaksi", "|tren vol|" };
static const char* const RYV_AX[3] = { "energi", "cerah", "dinamik" };

struct RyvG { int ax, ay, aw, ah, bx, by, bw, bh, fy; };
static RyvG ryg;                          // geometri layar RYNE (global: tipe struct/RyneEngine tidak boleh ada di signature fungsi -- prototipe otomatis Arduino ada di atas definisinya)
static void ryvGeom() {
  RyvG& g = ryg; g.ax = 8; g.aw = SCR_W - 16; g.ay = mHdrY; g.ah = backY() - 4 - g.ay;
  g.bx = g.ax; g.bw = g.aw; g.by = g.ay + 22; g.fy = g.ay + g.ah - 20; g.bh = g.fy - 2 - g.by;
}
static void ryvTabRect(int i, int* x, int* y, int* w, int* h) {
  ryvGeom(); const RyvG& g = ryg; int gap = 4, tw = (g.aw - 2 * gap) / 3;
  *x = g.ax + i * (tw + gap); *y = g.ay; *w = tw; *h = 18;
}
static bool ryvChipRect(int* x, int* w) {            // chip "RYNE" di header pemutar (kalau muat)
  *x = mDafX + mDafW + 6; *w = 46; return *x + *w + 6 <= mTwsX;
}
static uint16_t ryvCol(float v, float m, uint16_t base) {   // positif = aksen, negatif = merah
  float a = sqrtf(fabsf(v) / (m > 1e-6f ? m : 1e-6f)); if (a > 1.0f) a = 1.0f;
  return blend565(base, v >= 0 ? (uint16_t)T().accent : (uint16_t)T().danger, (uint8_t)(a * 255.0f));
}

// deretan batang: unipolar (peluang) atau bipolar (-1..1)
static void ryvBars(LGFX_Sprite& s, int x, int y, int w, int h, int n, const char* const* names, const float* v, bool bipolar, int hi) {
  int lw = 66, rowH = h / n; if (rowH < 8) rowH = 8;
  int bx = x + lw, bw = w - lw - (bipolar ? 0 : 28); if (bw < 10) bw = 10;
  s.setTextSize(1);
  for (int i = 0; i < n; i++) {
    int ry = y + i * rowH; uint16_t tc = (hi == i) ? (uint16_t)T().text : (uint16_t)T().subtext;
    s.setTextColor(tc); s.setCursor(x, ry + (rowH - 8) / 2); s.print(names[i]);
    int bh = rowH - 3; if (bh > 8) bh = 8; int by = ry + (rowH - bh) / 2;
    s.fillRect(bx, by, bw, bh, T().surface);
    float f = v[i]; if (!(f == f)) f = 0;
    if (bipolar) {
      if (f > 1) f = 1; if (f < -1) f = -1;
      int half = bw / 2, cx = bx + half, len = (int)(fabsf(f) * half); if (len < 1 && f != 0) len = 1;
      if (len > 0) s.fillRect(f >= 0 ? cx : cx - len, by, len, bh, f >= 0 ? (uint16_t)T().accent : (uint16_t)T().danger);
      s.drawLine(cx, by - 1, cx, by + bh, T().divider);
    } else {
      if (f > 1) f = 1; if (f < 0) f = 0;
      int len = (int)(f * bw + 0.5f);
      if (len > 0) s.fillRect(bx, by, len, bh, hi == i ? (uint16_t)T().accent : blend565(T().bg, T().text, 110));   // MUS_FLAT_V1
      char b[8]; snprintf(b, sizeof(b), "%d%%", (int)(f * 100.f + 0.5f));
      s.setTextColor(tc); s.setCursor(bx + bw + 3, ry + (rowH - 8) / 2); s.print(b);
    }
  }
}

static void ryvDrawVibe(LGFX_Sprite& s) {
  const RyvG& g = ryg; RyneEngine* R = ryne;
  float pv[RY_NV], ft[RY_NF]; memcpy(pv, R->pv, sizeof(pv)); memcpy(ft, R->feat, sizeof(ft));
  int top = R->vibeTop(); if (top < 0 || top >= RY_NV) top = 0;
  s.setTextSize(1); s.setTextColor(T().accent);
  if (g.bw >= g.bh) {
    int hw = (g.bw - 12) / 2, x2 = g.bx + hw + 12;
    s.setCursor(g.bx, g.by); s.print(RPTR("Peluang vibe")); s.setCursor(x2, g.by); s.print(RPTR("Sinyal (fitur)"));
    ryvBars(s, g.bx, g.by + 11, hw, g.bh - 11, RY_NV, RY_VIBE_NAME, pv, false, top);
    ryvBars(s, x2, g.by + 11, hw, g.bh - 11, RY_NF, RYV_FEAT, ft, true, -1);
  } else {
    int h1 = (g.bh - 22) * RY_NV / (RY_NV + RY_NF);
    s.setCursor(g.bx, g.by); s.print(RPTR("Peluang vibe"));
    ryvBars(s, g.bx, g.by + 11, g.bw, h1, RY_NV, RY_VIBE_NAME, pv, false, top);
    s.setTextColor(T().accent); s.setCursor(g.bx, g.by + 13 + h1); s.print(RPTR("Sinyal (fitur)"));
    ryvBars(s, g.bx, g.by + 24 + h1, g.bw, g.bh - 24 - h1, RY_NF, RYV_FEAT, ft, true, -1);
  }
}

// --- tab Selera: mu = Ainv * bv, 3 sumbu x (8 vibe + umum) ---
static void ryvMu(float* mu) {
  RyneEngine* R = ryne;
  for (int i = 0; i < RY_D; i++) { float a = 0; for (int j = 0; j < RY_D; j++) a += R->Ainv[i * RY_D + j] * R->bv[j]; mu[i] = (a == a) ? a : 0.f; }
}
static inline int ryvIdx(int r, int c) { return c < RY_NV ? 4 + 8 * r + c : 1 + r; }
static void ryvGridGeom(int* x0, int* yA, int* yB, int* cw, int* rh) {
  const RyvG& g = ryg;
  int c = (g.bw - 52) / 9, h = (g.bh - 34) / 6; if (h > 22) h = 22; if (h < 8) h = 8;
  *cw = c; *rh = h; *x0 = g.bx + 52; *yA = g.by + 20; *yB = *yA + 3 * h + 14;
}
static void ryvDrawTaste(LGFX_Sprite& s) {
  const RyvG& g = ryg; RyneEngine* R = ryne;
  float mu[RY_D]; ryvMu(mu);
  float mA = 1e-3f, sMax = 1e-3f, sd[RY_D];
  for (int i = 0; i < RY_D; i++) { float v = fabsf(mu[i]); if (v > mA && i > 0) mA = v; float d = R->Ainv[i * RY_D + i]; sd[i] = d > 0 ? sqrtf(d) : 0.f; if (i > 0 && sd[i] > sMax) sMax = sd[i]; }
  int x0, yA, yB, cw, rh; ryvGridGeom(&x0, &yA, &yB, &cw, &rh);
  s.setTextSize(1); s.setTextColor(T().accent); s.setCursor(g.bx, g.by); s.print(RPTR("Selera: biru = suka, merah = tidak"));
  s.setTextColor(T().subtext);
  for (int c = 0; c < 9; c++) { char h[4] = "Um"; if (c < RY_NV) { memcpy(h, RY_VIBE_NAME[c], 3); h[3] = 0; } s.setCursor(x0 + c * cw + (cw - (int)strlen(h) * 6) / 2, g.by + 11); s.print(h); }
  for (int r = 0; r < 3; r++) {
    s.setTextColor(T().subtext); s.setCursor(g.bx, yA + r * rh + (rh - 8) / 2); s.print(RYV_AX[r]);
    s.setCursor(g.bx, yB + r * rh + (rh - 8) / 2); s.print(RYV_AX[r]);
    for (int c = 0; c < 9; c++) {
      int k = ryvIdx(r, c);
      s.fillRect(x0 + c * cw, yA + r * rh, cw - 1, rh - 1, ryvCol(mu[k], mA, T().surface));
      float a = sd[k] / sMax; if (a > 1) a = 1;
      s.fillRect(x0 + c * cw, yB + r * rh, cw - 1, rh - 1, blend565((uint16_t)T().surface, (uint16_t)T().accent2, (uint8_t)(a * 255.f)));
    }
  }
  s.setTextColor(T().accent); s.setCursor(g.bx, yB - 11); s.print(RPTR("Keraguan: terang = belum yakin"));
  if (ryvCell >= 0) {
    int part = ryvCell / 100, r = (ryvCell % 100) / 10, c = ryvCell % 10, yy = part ? yB : yA;
    s.drawRect(x0 + c * cw - 1, yy + r * rh - 1, cw + 1, rh + 1, T().text);
  }
}

// --- tab Lagu: peta energi x kecerahan + daftar paling disukai ---
static void ryvScatterGeom(int* px, int* py, int* ps, int* lx, int* ly, int* lw, int* lh) {
  const RyvG& g = ryg;
  if (g.bw >= g.bh) { int p = g.bh - 12; if (p > g.bw / 2 - 6) p = g.bw / 2 - 6; *ps = p; *px = g.bx + 2; *py = g.by + 11; *lx = g.bx + p + 14; *ly = g.by; *lw = g.bw - p - 14; *lh = g.bh; }
  else { int p = g.bw - 4, p2 = g.bh * 55 / 100; if (p2 < p) p = p2; *ps = p; *px = g.bx + (g.bw - p) / 2; *py = g.by + 11; *lx = g.bx; *ly = *py + p + 4; *lw = g.bw; *lh = g.by + g.bh - *ly; }
}
static void ryvDrawSongs(LGFX_Sprite& s) {
  const RyvG& g = ryg; RyneEngine* R = ryne;
  int px, py, ps, lx, ly, lw, lh; ryvScatterGeom(&px, &py, &ps, &lx, &ly, &lw, &lh);
  int n = R->nPl; if (n > RY_MAXPL) n = RY_MAXPL; if (n < 0) n = 0;
  s.setTextSize(1); s.setTextColor(T().accent); s.setCursor(g.bx, g.by); s.print(RPTR("Lagu: x = energi, y = kecerahan"));
  s.drawRect(px, py, ps, ps, T().divider);
  s.drawLine(px + ps / 2, py, px + ps / 2, py + ps - 1, T().surface2); s.drawLine(px, py + ps / 2, px + ps - 1, py + ps / 2, T().surface2);
  for (int i = 0; i < n; i++) {
    int e = R->idx2ent[i]; if (e < 0 || e >= RY_MAXENT) continue;
    RyEnt E = R->ent[e]; if (E.fcnt == 0) continue;
    float m = E.alpha / (E.alpha + E.beta + 1e-6f), v = (m - 0.5f) * 3.f; if (v > 1) v = 1; if (v < -1) v = -1;
    int x = px + 2 + (int)(fminf(fmaxf(E.e, 0.f), 1.f) * (ps - 5)), y = py + ps - 3 - (int)(fminf(fmaxf(E.b, 0.f), 1.f) * (ps - 5));
    int rr = 2 + (E.plays >= 3) + (E.plays >= 8);
    nyxAaCircle(s, x, y, rr, blend565((uint16_t)T().subtext, v >= 0 ? (uint16_t)T().accent : (uint16_t)T().danger, (uint8_t)(fabsf(v) * 255.f)));
    if (E.flags & 1) nyxAaCircleRing(s, x, y, rr + 2, T().good);
    if (ryvCell == i) nyxAaCircleRing(s, x, y, rr + 4, T().text);
  }
  s.setTextColor(T().accent); s.setCursor(lx, ly); s.print(RPTR("Paling disukai"));
  bool used[RY_MAXPL]; memset(used, 0, sizeof(used));
  int rows = (lh - 12) / 10; if (rows > 8) rows = 8;
  for (int r = 0; r < rows; r++) {
    int bi = -1; float bm = -1.f;
    for (int i = 0; i < n; i++) {
      if (used[i]) continue; int e = R->idx2ent[i]; if (e < 0 || e >= RY_MAXENT) continue;
      RyEnt E = R->ent[e]; if (E.plays == 0) continue;
      float m = E.alpha / (E.alpha + E.beta + 1e-6f); if (m > bm) { bm = m; bi = i; }
    }
    if (bi < 0) break;
    used[bi] = true;
    char t[40], pc[8]; musGetTitle(t, sizeof(t), bi); musTrunc(t, (lw - 30) / 6);
    snprintf(pc, sizeof(pc), "%d%%", (int)(bm * 100.f + 0.5f));
    s.setTextColor(T().text); s.setCursor(lx, ly + 12 + r * 10); s.print(pc);
    s.setTextColor(T().subtext); s.setCursor(lx + 28, ly + 12 + r * 10); s.print(t);
  }
}

static void ryvDraw(LGFX_Sprite& s) {
  ryvGeom(); const RyvG& g = ryg;
  static const char* const tn[3] = { "Vibe", "Selera", "Lagu" };
  s.setTextSize(1);
  for (int i = 0; i < 3; i++) {
    int x, y, w, h; ryvTabRect(i, &x, &y, &w, &h); bool on = (ryvTab == i);
    if (on) nyxAaRR(s, x, y, w, h, 5, T().accent); else nyxAaRRRing(s, x, y, w, h, 5, musLn());   // MUS_FLAT_V1
    s.setTextColor(on ? (uint16_t)T().bg : (uint16_t)T().text); s.setCursor(x + (w - (int)strlen(RPTR(tn[i])) * 6) / 2, y + 5); s.print(RPTR(tn[i]));
  }
  RyneEngine* R = ryne;
  if (!R) {
    s.setTextColor(T().subtext); s.setCursor(g.bx, g.by + 8); s.print(RPTR("RYNE belum aktif."));
    s.setCursor(g.bx, g.by + 22); s.print(RPTR("Buka Daftar & putar lagu dulu."));
    return;
  }
  if (ryvTab == 0) ryvDrawVibe(s); else if (ryvTab == 1) ryvDrawTaste(s); else ryvDrawSongs(s);
  char b[96], ln[96];
  if (ryvInfo[0]) { strncpy(b, ryvInfo, sizeof(b) - 1); b[sizeof(b) - 1] = 0; }
  else if (ryvTab == 0) { int t = R->vibeTop(); if (t < 0 || t >= RY_NV) t = 0; snprintf(b, sizeof(b), RPTR("Vibe: %s, yakin %d%%"), RY_VIBE_NAME[t], (int)(R->vibeConf() * 100.f + 0.5f)); }
  else strcpy(b, ryvTab == 1 ? RPTR("Ketuk sel utk nilainya") : RPTR("Ketuk titik utk detail lagu"));
  int mc = g.aw / 6; if (mc > 90) mc = 90;
  strncpy(ln, b, mc); ln[mc] = 0;
  s.setTextColor(T().text); s.setCursor(g.ax, g.fy); s.print(ln);
  snprintf(b, sizeof(b), RPTR("pembaruan %u | lagu %d | eksplorasi %d%%"), (unsigned)R->nUpd, R->nPl, (int)((0.04f + 0.12f * expf(-(float)R->nUpd / 150.f)) * 100.f + 0.5f));
  strncpy(ln, b, mc); ln[mc] = 0;
  s.setTextColor(T().subtext); s.setCursor(g.ax, g.fy + 10); s.print(ln);
}

static void ryvTouch(int x, int y) {
  for (int i = 0; i < 3; i++) {
    int tx, ty, tw, th; ryvTabRect(i, &tx, &ty, &tw, &th);
    if (x >= tx && x < tx + tw && y >= ty && y < ty + th + 4) { ryvTab = (uint8_t)i; ryvCell = -1; ryvInfo[0] = 0; vibTap(); needRedraw = true; return; }
  }
  RyneEngine* R = ryne; if (!R) return;
  ryvGeom();
  if (ryvTab == 1) {
    int x0, yA, yB, cw, rh; ryvGridGeom(&x0, &yA, &yB, &cw, &rh);
    int c = (x - x0) / cw; if (x < x0 || c < 0 || c >= 9) return;
    int part = -1, r = 0;
    if (y >= yA && y < yA + 3 * rh) { part = 0; r = (y - yA) / rh; } else if (y >= yB && y < yB + 3 * rh) { part = 1; r = (y - yB) / rh; }
    if (part < 0) return;
    float mu[RY_D]; ryvMu(mu); int k = ryvIdx(r, c); float d = R->Ainv[k * RY_D + k]; if (d < 0) d = 0;
    ryvCell = (int16_t)(part * 100 + r * 10 + c);
    snprintf(ryvInfo, sizeof(ryvInfo), "%s x %s: %+.2f (+-%.2f)", c < RY_NV ? RY_VIBE_NAME[c] : "Umum", RYV_AX[r], mu[k], sqrtf(d));
    needRedraw = true;
  } else if (ryvTab == 2) {
    int px, py, ps, lx, ly, lw, lh; ryvScatterGeom(&px, &py, &ps, &lx, &ly, &lw, &lh);
    int n = R->nPl; if (n > RY_MAXPL) n = RY_MAXPL; int bi = -1, bd = 14 * 14;
    for (int i = 0; i < n; i++) {
      int e = R->idx2ent[i]; if (e < 0 || e >= RY_MAXENT) continue;
      RyEnt E = R->ent[e]; if (E.fcnt == 0) continue;
      int sx = px + 2 + (int)(fminf(fmaxf(E.e, 0.f), 1.f) * (ps - 5)), sy = py + ps - 3 - (int)(fminf(fmaxf(E.b, 0.f), 1.f) * (ps - 5));
      int d2 = (x - sx) * (x - sx) + (y - sy) * (y - sy); if (d2 < bd) { bd = d2; bi = i; }
    }
    if (bi < 0) return;
    RyEnt E = R->ent[R->idx2ent[bi]]; char t[40]; musGetTitle(t, sizeof(t), bi); musTrunc(t, 22);
    ryvCell = (int16_t)bi;
    snprintf(ryvInfo, sizeof(ryvInfo), "%s | suka %d%% | %dx | e%.2f c%.2f", t, (int)(E.alpha / (E.alpha + E.beta + 1e-6f) * 100.f + 0.5f), (int)E.plays, E.e, E.b);
    needRedraw = true;
  }
}

// =====================================================================
//  WINAMP_SKIN_V1 -- skin pemutar bergaya "Winamp klasik" (musSkin == 1).
//  Jendela utama: bilah judul, LCD hijau (waktu 7-segmen + spektrum), judul berjalan, volume bersegmen,
//  garis seek, tombol transport berbevel, SHUF/REP, lalu jendela PLAYLIST yang bisa digeser dengan momentum.
//  Gambar murni persegi (fillRect/garis) tanpa anti-alias -> murah dan renyah seperti aslinya.
//  Catatan: spektrum = animasi (bukan analisis audio asli); garis seek hanya tampilan (firmware belum punya seek).
// =====================================================================
static const uint16_t WA_FACE    = MUS_RGB(62, 65, 82);
static const uint16_t WA_FACE_DN = MUS_RGB(44, 46, 60);
static const uint16_t WA_HI      = MUS_RGB(142, 146, 168);
static const uint16_t WA_LO      = MUS_RGB(16, 17, 24);
static const uint16_t WA_TB      = MUS_RGB(30, 32, 46);
static const uint16_t WA_STRIPE  = MUS_RGB(74, 80, 112);
static const uint16_t WA_BLACK   = MUS_RGB(0, 0, 0);
static const uint16_t WA_LCD     = MUS_RGB(0, 232, 0);
static const uint16_t WA_LCD_DIM = MUS_RGB(0, 150, 0);
static const uint16_t WA_LCD_OFF = MUS_RGB(0, 38, 0);
static const uint16_t WA_ICON    = MUS_RGB(214, 218, 234);
static const uint16_t WA_AMBER   = MUS_RGB(255, 190, 0);
static const uint16_t WA_RED     = MUS_RGB(226, 56, 40);
static const uint16_t WA_SEL     = MUS_RGB(0, 0, 150);
static const uint16_t WA_PRESS   = MUS_RGB(0, 70, 0);
static const uint16_t WA_GROOVE  = MUS_RGB(10, 11, 16);

static int  waX, waY, waW, waMainB, waTbH;
static int  waTbBX[4], waTbBY, waTbBW, waTbBH;   // MUS_EQ_V1: BT RY SK EQ
static void musEqOpen();                          // MUS_EQ_V1 (definisi di blok UI EQ, dekat drawMusic)
static int  waL1X, waL1Y, waL1W, waL1H, waDigW, waDigH, waDigT, waDigG, waDigX, waDigTot, waSpecH;
static int  waL2X, waL2Y, waL2W, waL2H, waTitSz;
static int  waVolX, waVolY, waVolW, waVolH, waVolLblW;
static int  waSkX, waSkY, waSkW, waSkH, waThW;
EXT_RAM_BSS_ATTR static int  waBY, waBH, waBW, waBX[6];
static int  waTgY, waTgW, waTgX[2];
static int  waPlY, waPlB, waStrH, waRowH, waListX, waListY, waListW, waListH;
static bool waBig, waSide;
static int  waP;                     // jarak dalam LCD (4 besar / 3 kecil)

static void musWaLayout() {
  const int W = SCR_W, H = SCR_H;
  waBig = (W >= 400); waSide = (W >= 300);
  waX = 4; waY = 24; waW = W - 8;
  const int pad = 6, ix = waX + pad, iw = waW - 2 * pad;
  waP = waBig ? 4 : 3;
  waTbH = waBig ? 18 : 14;
  int y = waY + waTbH + waP;
  waTbBW = waBig ? 30 : 26; waTbBH = waTbH - 4; waTbBY = waY + 2;
  for (int i = 0; i < 4; i++) waTbBX[i] = waX + waW - 4 - (4 - i) * waTbBW - (3 - i) * 2;   // MUS_EQ_V1

  waDigH = waBig ? 30 : 22; waDigW = waBig ? 17 : 12; waDigT = waBig ? 3 : 2; waDigG = waBig ? 3 : 2;
  waSpecH = waBig ? 16 : 12;
  waDigTot = 4 * waDigW + waDigT * 2 + 4 * waDigG;
  const int l1h = waBig ? 58 : 42;
  waL1X = ix; waL1Y = y; waL1H = l1h;
  waL2H = l1h; waTitSz = waBig ? 2 : 1;
  if (waSide) {
    waL1W = waBig ? 156 : 122;
    waL2X = ix + waL1W + 4; waL2Y = y; waL2W = iw - waL1W - 4;
    y += l1h;
  } else {
    waL1W = iw;
    waL2X = ix; waL2Y = y + l1h + 4; waL2W = iw;
    y = waL2Y + waL2H;
  }
  waDigX = waL1X + (waL1W - waDigTot) / 2 + (waBig ? 6 : 4);

  waVolH = waBig ? 12 : 9; waVolLblW = 22;
  waVolY = waL2Y + waL2H - waVolH - waP;
  waVolX = waL2X + 6 + waVolLblW + 4; waVolW = waL2W - (waVolX - waL2X) - 6;

  waSkX = ix; waSkW = iw; waSkH = waBig ? 12 : 8; waSkY = y + waP + 1; waThW = waBig ? 30 : 22;
  waBH = waBig ? 26 : 20; waBY = waSkY + waSkH + waP + 1;
  waBW = waBig ? 42 : (waSide ? 32 : 26);
  for (int i = 0; i < 6; i++) waBX[i] = ix + i * (waBW + 2);
  int bEnd = waBX[5] + waBW;
  int avail = ix + iw - bEnd - 8;
  waTgW = (avail - 3) / 2;
  int tgMax = waBig ? 50 : 40;
  if (waTgW > tgMax) waTgW = tgMax;
  if (waTgW < 18) waTgW = 18;
  waTgY = waBY; waTgX[1] = ix + iw - waTgW; waTgX[0] = waTgX[1] - 3 - waTgW;
  waMainB = waBY + waBH + (waBig ? 6 : 4);

  waPlY = waMainB + waP; waPlB = H - BACK_H - 7;
  waStrH = waBig ? 14 : 11; waRowH = waBig ? 18 : 15;
  waListX = waX + 4; waListY = waPlY + waStrH + 2; waListW = waW - 8;
  waListH = waPlB - 3 - waListY; if (waListH < waRowH) waListH = waRowH;
}

// MUS_PLST_V2: tombol "+ Playlist" di LCD judul Amp (hanya lagu online; menggantikan teks "--kbps --kHz" yang selalu kosong untuk stream)
static void waPlRect(int* x, int* y, int* w, int* h) {
  *w = waBig ? 84 : 72; *h = waBig ? 16 : 12;
  *x = waL2X + (waBig ? 8 : 6);
  *y = waL2Y + (waBig ? 23 : 12);
}

// ---- primitif ----
static void waBevel(LGFX_Sprite& s, int x, int y, int w, int h, bool raised) {
  uint16_t hi = raised ? WA_HI : WA_LO, lo = raised ? WA_LO : WA_HI;
  s.drawFastHLine(x, y, w, hi);         s.drawFastVLine(x, y, h, hi);
  s.drawFastHLine(x, y + h - 1, w, lo); s.drawFastVLine(x + w - 1, y, h, lo);
}
static void waBtn(LGFX_Sprite& s, int x, int y, int w, int h, bool down) {
  s.fillRect(x, y, w, h, down ? WA_FACE_DN : WA_FACE);
  waBevel(s, x, y, w, h, !down);
}
static void waStripes(LGFX_Sprite& s, int x, int y, int w, int h) {
  s.fillRect(x, y, w, h, WA_TB);
  for (int yy = y + 1; yy < y + h - 1; yy += 2) s.drawFastHLine(x, yy, w, WA_STRIPE);
}
static uint16_t waGrad(int k, int n) {            // hijau -> kuning -> merah (spektrum & volume)
  float t = n > 1 ? (float)k / (float)(n - 1) : 0.f;
  int r, g;
  if (t < 0.5f) { r = 40 + (int)(360.f * t); g = 200; }
  else          { r = 220 + (int)(60.f * (t - 0.5f)); g = 200 - (int)(320.f * (t - 0.5f)); }
  if (r > 255) r = 255; if (g < 30) g = 30;
  return MUS_RGB(r, g, 0);
}
static void waDigit(LGFX_Sprite& s, int x, int y, int w, int h, int t, int d, uint16_t on, uint16_t off) {
  static const uint8_t M[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
  uint8_t m = (d >= 0 && d <= 9) ? M[d] : 0;
  int hh = h / 2;
  int sx[7] = {x + 1, x + w - t, x + w - t, x + 1, x, x, x + 1};
  int sy[7] = {y, y + 1, y + hh, y + h - t, y + hh, y + 1, y + hh - t / 2};
  int sw[7] = {w - 2, t, t, w - 2, t, t, w - 2};
  int sh[7] = {t, hh - 1, hh - 1, t, hh - 1, hh - 1, t};
  for (int i = 0; i < 7; i++) s.fillRect(sx[i], sy[i], sw[i], sh[i], ((m >> i) & 1) ? on : off);
}
static void waDrawTime(LGFX_Sprite& s, uint32_t ms, bool neg) {
  uint32_t sec = ms / 1000;
  int mm = (int)((sec / 60) % 100), ss = (int)(sec % 60);
  int x = waDigX, y = waL1Y + waP, colW = waDigT * 2;
  if (neg) s.fillRect(x - 8, y + waDigH / 2 - waDigT / 2, 6, waDigT, WA_LCD);
  waDigit(s, x, y, waDigW, waDigH, waDigT, mm / 10, WA_LCD, WA_LCD_OFF); x += waDigW + waDigG;
  waDigit(s, x, y, waDigW, waDigH, waDigT, mm % 10, WA_LCD, WA_LCD_OFF); x += waDigW + waDigG;
  s.fillRect(x + (colW - waDigT) / 2, y + waDigH / 3 - waDigT / 2, waDigT, waDigT, WA_LCD);
  s.fillRect(x + (colW - waDigT) / 2, y + (2 * waDigH) / 3 - waDigT / 2, waDigT, waDigT, WA_LCD);
  x += colW + waDigG;
  waDigit(s, x, y, waDigW, waDigH, waDigT, ss / 10, WA_LCD, WA_LCD_OFF); x += waDigW + waDigG;
  waDigit(s, x, y, waDigW, waDigH, waDigT, ss % 10, WA_LCD, WA_LCD_OFF);
}
static void waDrawState(LGFX_Sprite& s, bool playing, bool paused) {      // ikon kecil kiri-atas LCD
  int cx = waL1X + 9, cy = waL1Y + waP + waDigH / 2;
  if (playing)      nyxAaTri(s, cx - 3, cy - 5, cx - 3, cy + 5, cx + 4, cy, WA_LCD);
  else if (paused)  { s.fillRect(cx - 4, cy - 5, 3, 10, WA_AMBER); s.fillRect(cx + 1, cy - 5, 3, 10, WA_AMBER); }
  else              s.fillRect(cx - 4, cy - 4, 8, 8, WA_LCD_DIM);
}
static void waSpec(LGFX_Sprite& s, int x, int y, int w, int h, bool playing) {
  uint32_t now = millis();
  float dt = musWaAnimT ? (float)(now - musWaAnimT) * 0.001f : 0.f;
  musWaAnimT = now;
  if (dt > 0.25f) dt = 0.25f;
  const int step = waBig ? 7 : 4, bw = waBig ? 5 : 3, segH = 2, segs = h / segH;
  int nb = w / step; if (nb > 24) nb = 24; if (nb < 4) nb = 4;
  int x0 = x + (w - (nb * step - (step - bw))) / 2;
  for (int i = 0; i < nb; i++) {
    float tgt = 0.f;
    if (playing) {
      float f = 1.f - 0.5f * (float)i / (float)nb;
      tgt = f * (0.2f + 0.8f * fabsf(sinf(now * 0.0021f * (1.f + 0.23f * i) + i * 1.7f) * cosf(now * 0.0013f + i * 0.9f)));
    }
    float& e = musWaEq[i];
    float k = dt * 16.f; if (k > 1.f) k = 1.f;
    if (tgt > e) e += (tgt - e) * k; else { e -= dt * 1.4f; if (e < tgt) e = tgt; }
    float& pk = musWaPk[i];
    if (e >= pk) pk = e; else { pk -= dt * 0.45f; if (pk < e) pk = e; }
    int lv = (int)(e * segs + 0.5f), pI = (int)(pk * segs + 0.5f) - 1;
    int bx = x0 + i * step;
    for (int q = 0; q < lv && q < segs; q++) s.fillRect(bx, y + h - (q + 1) * segH, bw, segH - 1, waGrad(q, segs));
    if (pI >= lv && pI < segs && pI >= 0) s.fillRect(bx, y + h - (pI + 1) * segH, bw, segH - 1, MUS_RGB(214, 214, 214));
  }
}
static void waMarquee(LGFX_Sprite& s, const char* txt, int x, int y, int w, int sz, uint16_t col) {
  s.setTextSize(sz); s.setTextColor(col); s.setTextWrap(false, false);
  int tw = s.textWidth(txt);
  s.setClipRect(x, y - 1, w, sz * 8 + 2);
  waScrolling = tw > w;   // SCROLL_TEKS_V1
  if (tw <= w) { s.setCursor(x, y); s.print(txt); }
  else {
    int range = tw - w + 8;
    const uint32_t PAUSE = 1200, MSPX = 28;
    uint32_t mv = (uint32_t)range * MSPX;
    uint32_t ph = millis() % (2 * (PAUSE + mv));
    int off;
    if (ph < PAUSE)                  off = 0;
    else if (ph < PAUSE + mv)        off = (int)((ph - PAUSE) / MSPX);
    else if (ph < 2 * PAUSE + mv)    off = range;
    else                             off = range - (int)((ph - 2 * PAUSE - mv) / MSPX);
    if (off < 0) off = 0; if (off > range) off = range;
    s.setCursor(x - off, y); s.print(txt);
  }
  s.clearClipRect();
}
static void waIcon(LGFX_Sprite& s, int kind, int cx, int cy, uint16_t c) {   // 0 prev, 1 play, 2 pause, 3 stop, 4 next, 5 eject
  int h = waBig ? 5 : 4;
  switch (kind) {
    case 0: s.fillRect(cx - h, cy - h, 2, 2 * h + 1, c); nyxAaTri(s, cx + h, cy - h, cx + h, cy + h, cx - h + 3, cy, c); break;
    case 1: nyxAaTri(s, cx - h + 1, cy - h - 1, cx - h + 1, cy + h + 1, cx + h + 1, cy, c); break;
    case 2: s.fillRect(cx - h, cy - h, 3, 2 * h + 1, c); s.fillRect(cx + h - 2, cy - h, 3, 2 * h + 1, c); break;
    case 3: s.fillRect(cx - h, cy - h, 2 * h + 1, 2 * h + 1, c); break;
    case 4: s.fillRect(cx + h - 1, cy - h, 2, 2 * h + 1, c); nyxAaTri(s, cx - h, cy - h, cx - h, cy + h, cx + h - 3, cy, c); break;
    default: nyxAaTri(s, cx - h, cy + 1, cx + h, cy + 1, cx, cy - h - 1, c); s.fillRect(cx - h, cy + 3, 2 * h + 1, 2, c); break;
  }
}
static void waToggle(LGFX_Sprite& s, int x, const char* lbl, bool on, bool down) {
  bool dn = on || down;
  waBtn(s, x, waTgY, waTgW, waBH, dn);
  s.setTextSize(1); s.setTextColor(on ? WA_LCD : WA_ICON);
  int tw = s.textWidth(lbl);
  s.setCursor(x + (waTgW - tw) / 2 + (dn ? 1 : 0), waTgY + (waBH - 8) / 2 + (dn ? 1 : 0));
  s.print(lbl);
}
static void waTbBtn(LGFX_Sprite& s, int i, const char* lbl, bool down) {
  int x = waTbBX[i], y = waTbBY;
  waBtn(s, x, y, waTbBW, waTbBH, down);
  s.setTextSize(1); s.setTextColor(WA_ICON);
  int tw = s.textWidth(lbl), o = down ? 1 : 0;
  if (i == 0) {                                      // BT: titik status TWS di kiri teks
    uint16_t dc;
    if (musOutSpk)                      dc = MUS_RGB(70, 150, 255);
    else if (!musCamAlive)              dc = WA_RED;
    else if (musBtConn)                 dc = WA_LCD;
    else if (musConnecting)             dc = ((millis() / 300) & 1) ? WA_AMBER : WA_LCD_OFF;
    else                                dc = MUS_RGB(120, 124, 140);
    s.fillRect(x + 4 + o, y + waTbBH / 2 - 1 + o, 3, 3, dc);
    s.setCursor(x + 9 + o, y + (waTbBH - 8) / 2 + o);
  } else {
    s.setCursor(x + (waTbBW - tw) / 2 + o, y + (waTbBH - 8) / 2 + o);
  }
  s.print(lbl);
}

// ---- playlist ----
static int waListN()   { return musNetMode ? jamCount() : musListCount(); }
static int waListCur() { return musNetMode ? (int)musNetCur : musCur; }
static int waMax(int n) { int m = n * waRowH - (waListH - 2); return m < 0 ? 0 : m; }
static void waRowText(char* out, int cap, int idx) {
  char tt[72];
  if (musNetMode) snprintf(tt, sizeof(tt), "%s - %s", jamTitle(idx), jamArtist(idx));
  else            musGetTitle(tt, sizeof(tt), idx);
  snprintf(out, cap, "%d. %s", idx + 1, tt);
}
static void waDrawList(LGFX_Sprite& s) {
  int n = waListN(), cur = waListCur();
  s.fillRect(waX, waPlY, waW, waPlB - waPlY, WA_FACE);
  waStripes(s, waX + 3, waPlY + 2, waW - 6, waStrH - 1);
  s.setTextSize(1); s.setTextColor(MUS_RGB(224, 208, 140));
  { const char* lb = "PLAYLIST"; int tw = s.textWidth(lb);
    s.fillRect(waX + 7, waPlY + 3, tw + 8, waStrH - 3, WA_TB);
    s.setCursor(waX + 11, waPlY + 2 + (waStrH - 8) / 2); s.print(lb); }
  { char cb[24]; snprintf(cb, sizeof(cb), "%d/%d", (cur >= 0 && cur < n) ? cur + 1 : 0, n);
    int tw = s.textWidth(cb);
    s.fillRect(waX + waW - 11 - tw - 4, waPlY + 3, tw + 8, waStrH - 3, WA_TB);
    s.setCursor(waX + waW - 11 - tw, waPlY + 2 + (waStrH - 8) / 2); s.print(cb); }

  s.fillRect(waListX, waListY, waListW, waListH, WA_BLACK);
  waBevel(s, waListX, waListY, waListW, waListH, false);

  float mx = (float)waMax(n);
  if (cur != musWaLastCur && musPtrMode != 8 && !musWaGlide) {          // lagu berganti -> pusatkan baris aktif
    musWaLastCur = cur;
    if (cur >= 0 && cur < n) musWaPx = (float)(cur * waRowH - (waListH - waRowH) / 2);
  }
  if (musWaPx > mx) musWaPx = mx;
  if (musWaPx < 0.f) musWaPx = 0.f;

  s.setClipRect(waListX + 1, waListY + 1, waListW - 2, waListH - 2);
  s.setTextSize(1); s.setTextWrap(false, false);
  if (n <= 0) {
    s.setTextColor(WA_LCD_DIM);
    const char* em = RPTR("Daftar kosong");
    s.setCursor(waListX + (waListW - s.textWidth(em)) / 2, waListY + waListH / 2 - 4); s.print(em);
  } else {
    int first = (int)(musWaPx / (float)waRowH), frac = (int)musWaPx - first * waRowH;
    int maxc = (waListW - 14) / 6;
    char row[96];
    for (int r = 0; ; r++) {
      int idx = first + r, yy = waListY + 1 - frac + r * waRowH;
      if (idx >= n || yy >= waListY + waListH) break;
      bool isCur = (idx == cur), isPrs = (idx == musPressRow && musPtrMode == 7);
      if (isCur)      s.fillRect(waListX + 1, yy, waListW - 2, waRowH, WA_SEL);
      else if (isPrs) s.fillRect(waListX + 1, yy, waListW - 2, waRowH, WA_PRESS);
      waRowText(row, sizeof(row), idx);
      musTrunc(row, maxc);
      s.setTextColor(isCur ? (uint16_t)0xFFFF : WA_LCD);
      s.setCursor(waListX + 5, yy + (waRowH - 8) / 2); s.print(row);
    }
  }
  s.clearClipRect();
  if (mx > 0.f) {                                                       // scrollbar
    int th = waListH - 4, bh = (th * (waListH - 2)) / (n * waRowH);
    if (bh < 10) bh = 10; if (bh > th) bh = th;
    int by = waListY + 2 + (int)((float)(th - bh) * musWaPx / mx);
    s.fillRect(waListX + waListW - 6, waListY + 2, 4, th, WA_GROOVE);
    s.fillRect(waListX + waListW - 6, by, 4, bh, MUS_RGB(118, 124, 150));
  }
  waBevel(s, waX, waPlY, waW, waPlB - waPlY, true);
}

// ---- jendela utama ----
static void musWaDraw(LGFX_Sprite& s) {
  musWaLayout();
  bool loaded = musLoaded, playing = musLoaded && !musPaused;
  s.setTextWrap(false, false);
  s.fillRect(waX, waY, waW, waMainB - waY, WA_FACE);

  // bilah judul
  waStripes(s, waX + 3, waY + 2, waW - 6, waTbH - 3);
  s.setTextSize(1); s.setTextColor(MUS_RGB(224, 208, 140));
  { const char* lb = "NYX AMP"; int tw = s.textWidth(lb);
    s.fillRect(waX + 7, waY + 3, tw + 8, waTbH - 5, WA_TB);
    s.setCursor(waX + 11, waY + (waTbH - 8) / 2); s.print(lb); }
  waTbBtn(s, 0, "BT", musWaPress == 9);
  waTbBtn(s, 1, "RY", musWaPress == 10);
  waTbBtn(s, 2, "SK", musWaPress == 11);
  waTbBtn(s, 3, "EQ", musWaPress == 13);   // MUS_EQ_V1

  // LCD 1: waktu + spektrum
  s.fillRect(waL1X, waL1Y, waL1W, waL1H, WA_BLACK);
  waBevel(s, waL1X, waL1Y, waL1W, waL1H, false);
  uint32_t shown = loaded ? musPlayedMs : 0; bool neg = false;
  if (musWaRemain && loaded && musDurMs > 0) { shown = (musDurMs > musPlayedMs) ? (musDurMs - musPlayedMs) : 0; neg = true; }
  waDrawTime(s, shown, neg);
  waDrawState(s, playing, loaded && musPaused);
  waSpec(s, waL1X + 4, waL1Y + waP + waDigH + waP, waL1W - 8, waSpecH, playing);

  // LCD 2: judul berjalan, info, volume
  s.fillRect(waL2X, waL2Y, waL2W, waL2H, WA_BLACK);
  waBevel(s, waL2X, waL2Y, waL2W, waL2H, false);
  char title[72], mq[112];
  if (musNetMode) { snprintf(title, sizeof(title), "%s - %s", musNetArtist, musNetTitle); snprintf(mq, sizeof(mq), "%d. %s", (int)musNetCur + 1, title); }
  else { char t0[64]; musGetTitle(t0, sizeof(t0), musCur); snprintf(mq, sizeof(mq), "%d. %s", musCur + 1, t0); }
  waMarquee(s, mq, waL2X + 6, waL2Y + (waBig ? 5 : 3), waL2W - 12, waTitSz, WA_LCD);
  {
    char inf[40];
    if (loaded && musKbps) snprintf(inf, sizeof(inf), "%ukbps %u.%ukHz", (unsigned)musKbps, (unsigned)(musSr / 1000), (unsigned)((musSr % 1000) / 100));
    else                   snprintf(inf, sizeof(inf), "--kbps --kHz");
    s.setTextSize(1); s.setTextColor(WA_LCD_DIM);
    int iy = waL2Y + (waBig ? 26 : 14);
    if (musNetMode) {                                                          // MUS_PLST_V2
      int px, py, pw, ph; waPlRect(&px, &py, &pw, &ph);
      bool inP = musNetInPlst(), dn = (musWaPress == 12);
      waBtn(s, px, py, pw, ph, dn);
      const char* pl = inP ? RPTR("Di Playlist") : RPTR("+ Playlist");
      s.setTextColor(inP ? WA_LCD : WA_ICON);
      s.setCursor(px + (pw - s.textWidth(pl)) / 2 + (dn ? 1 : 0), py + (ph - 8) / 2 + (dn ? 1 : 0)); s.print(pl);
      s.setTextColor(WA_LCD_DIM);
    } else { s.setCursor(waL2X + 6, iy); s.print(inf); }
    const char* tag = musNetMode ? "NET" : (musOutSpk ? "SPK" : (musBtConn ? "TWS" : "---"));
    s.setCursor(waL2X + waL2W - 6 - s.textWidth(tag), iy); s.print(tag);
    s.setTextColor(musVol == 0 ? WA_RED : WA_LCD);
    s.setCursor(waL2X + 6, waVolY + (waVolH - 8) / 2); s.print("VOL");
    int nt = waVolW / 4; if (nt < 1) nt = 1;
    int lit = (musVol * nt + 63) / 127;
    for (int i = 0; i < nt; i++) s.fillRect(waVolX + i * 4, waVolY, 3, waVolH, i < lit ? waGrad(i, nt) : WA_LCD_OFF);
  }

  // garis seek (tampilan saja)
  s.fillRect(waSkX, waSkY, waSkW, waSkH, WA_GROOVE);
  waBevel(s, waSkX, waSkY, waSkW, waSkH, false);
  if (loaded) {
    float pr = (musDurMs > 0) ? (float)musPlayedMs / (float)musDurMs : 0.f;
    if (pr > 1.f) pr = 1.f; if (pr < 0.f) pr = 0.f;
    int tx = waSkX + 1 + (int)((float)(waSkW - 2 - waThW) * pr);
    s.fillRect(waSkX + 2, waSkY + waSkH / 2 - 1, tx - waSkX - 1, 2, WA_LCD_DIM);
    waBtn(s, tx, waSkY + 1, waThW, waSkH - 2, false);
    s.drawFastVLine(tx + waThW / 2, waSkY + 3, waSkH - 6, WA_LO);
  }

  // tombol transport
  for (int i = 0; i < 6; i++) {
    bool dn = (musWaPress == i + 1);
    waBtn(s, waBX[i], waBY, waBW, waBH, dn);
    uint16_t ic = WA_ICON;
    if (i == 1 && playing) ic = WA_LCD;
    if (i == 2 && loaded && musPaused) ic = WA_AMBER;
    static const uint8_t KIND[6] = {0, 1, 2, 3, 4, 5};
    waIcon(s, KIND[i], waBX[i] + waBW / 2 + (dn ? 1 : 0), waBY + waBH / 2 + (dn ? 1 : 0), ic);
  }
  {
    bool narrow = waTgW < 30;
    const char* sl = musShufMode == 2 ? "AI" : (narrow ? "SH" : "SHUF");
    const char* rl = musRepeat == 2 ? (narrow ? "R1" : "REP1") : (narrow ? "RP" : "REP");
    waToggle(s, waTgX[0], sl, musShufMode != 0, musWaPress == 7);
    waToggle(s, waTgX[1], rl, musRepeat != 0, musWaPress == 8);
  }
  waBevel(s, waX, waY, waW, waMainB - waY, true);

  waDrawList(s);
}

// ---- sentuh ----
static int waVolFromX(int x) {
  int v = ((x - waVolX) * 127) / (waVolW > 0 ? waVolW : 1);
  return v < 0 ? 0 : (v > 127 ? 127 : v);
}
static void musWaMove(int x, int y) {
  if (musPtrMode == 9) { int v = waVolFromX(x); if (v != musVol) { musSetVol(v); needRedraw = true; } return; }
  if (musPtrMode == 7 && abs(y - musPtrY0) > 8) { musPtrMode = 8; musPressRow = -1; needRedraw = true; }
  if (musPtrMode == 8) {
    uint32_t nw = millis(), dt = nw - musPtrMoveT;
    if (dt < 1) dt = 1;
    musPtrMoveT = nw;
    musWaVel = musWaVel * 0.5f + ((float)(musPtrLastY - y) / (float)dt) * 0.5f;
    musWaPx += (float)(musPtrLastY - y);
    float mx = (float)waMax(waListN());
    if (musWaPx > mx) musWaPx = mx;
    if (musWaPx < 0.f) musWaPx = 0.f;
    needRedraw = true;
  }
}
static void musWaUp(int mode, int pr, uint32_t now) {
  if (mode == 7 && pr >= 0 && now - musPtrT0 < 700 && pr < waListN()) {          // ketuk baris = putar
    musWaLastCur = pr;                                                            // jangan melompatkan daftar setelah ketuk
    musPost(musNetMode ? 'J' : 'p', pr, nullptr); vibTap();
  } else if (mode == 8 && now - musPtrMoveT < 90 && waMax(waListN()) > 0) {       // lepas setelah geser -> meluncur
    if (musWaVel > 3.f) musWaVel = 3.f;
    if (musWaVel < -3.f) musWaVel = -3.f;
    if (musWaVel > 0.05f || musWaVel < -0.05f) { musWaGlide = true; musWaGlideT = now; }
  }
}
static void musWaGlideTick(uint32_t now) {
  if (!musWaGlide) return;
  if (musPage != 0 || (musSkin != 1 && musSkin != 2) || musPtrMode == 8) { musWaGlide = false; musWaVel = 0.f; return; }
  musWaLayout();
  uint32_t dt = now - musWaGlideT;
  if (dt == 0) return;
  if (dt > 50) dt = 50;
  musWaGlideT = now;
  float mx = (float)waMax(waListN());
  float px = musWaPx + musWaVel * (float)dt;
  if (px < 0.f || px > mx) { musWaGlide = false; musWaVel = 0.f; if (px < 0.f) px = 0.f; if (px > mx) px = mx; }
  musWaPx = px;
  musWaVel *= (1.0f - 0.0045f * (float)dt);
  if (musWaVel < 0.02f && musWaVel > -0.02f) { musWaGlide = false; musWaVel = 0.f; }
  needRedraw = true;
}
static void musWaTouch(int x, int y, bool held, bool isNew) {
  (void)held;
  musWaLayout();
  if (!isNew) { musPtrMove(x, y); return; }                    // geser: mode 7/8/9 ditangani musWaMove
  if (isBack(x, y)) { navBack(); return; }

  if (y >= waY - 2 && y <= waY + waTbH + 3) {                  // bilah judul: BT / RY / SK
    for (int i = 0; i < 4; i++) {   // MUS_EQ_V1: 4 tombol
      if (!musHit(x, y, waTbBX[i] - 2, waY - 2, waTbBW + 4, waTbH + 6)) continue;
      vibTap(); needRedraw = true; musWaPress = (i == 3) ? 13 : 9 + i;
      if (i == 0)      { musPage = 2; musPost('a', 0, nullptr); musWaPress = 0; }
      else if (i == 1) { musPage = 3; ryvTab = 0; ryvCell = -1; ryvInfo[0] = 0; musWaPress = 0; }
      else if (i == 3) { musEqOpen(); }   // MUS_EQ_V1
      else             { musSkin = (musSkin == 1) ? 2 : (musSkin == 2 ? 0 : 1); if (musSkin) musSkinLast = musSkin; musPrefsDirty = true; musPrefsMs = millis(); musWaPress = 0; showToast(musSkin == 1 ? RPTR("Skin: Amp Klasik") : (musSkin == 2 ? RPTR("Skin: Amp Modern") : RPTR("Skin: Pemutar"))); }   // WINAMP_MODERN_V1
      return;
    }
    return;
  }
  if (musHit(x, y, waVolX - 4, waVolY - 5, waVolW + 8, waVolH + 10)) {          // volume: geser
    musPtrMode = 9; musPtrX0 = x; musPtrY0 = y; musPtrLastY = y;
    int v = waVolFromX(x); if (v != musVol) musSetVol(v);
    needRedraw = true; return;
  }
  if (musHit(x, y, waL2X + 2, waVolY - 5, waVolLblW + 6, waVolH + 10)) {         // label VOL: bisu / kembalikan
    if (musVol > 0) { musMuteVol = musVol; musSetVol(0); } else musSetVol(musMuteVol > 0 ? musMuteVol : 80);
    vibTap(); needRedraw = true; return;
  }
  if (musNetMode) {                                            // MUS_PLST_V2: + Playlist
    int px, py, pw, ph; waPlRect(&px, &py, &pw, &ph);
    if (musHit(x, y, px - 6, py - 2, pw + 12, ph + 3)) { musWaPress = 12; vibTap(); musNetPlstToggle(); needRedraw = true; return; }
  }
  for (int i = 0; i < 6; i++) {                                // tombol transport
    if (!musHit(x, y, waBX[i], waBY - 3, waBW, waBH + 6)) continue;
    musWaPress = i + 1; vibTap(); needRedraw = true;
    switch (i) {
      case 0: musPost('b', 0, nullptr); break;
      case 1:
        if (!musLoaded || musPaused) musPost('u', 0, nullptr);
        else if (musNetMode)         musPost('J', (int)musNetCur, nullptr);
        else                         musPost('p', musCur, nullptr);
        break;
      case 2: if (musLoaded) musPost('u', 0, nullptr); break;
      case 3: musPost('s', 0, nullptr); break;
      case 4: musPost('n', 0, nullptr); break;
      default: musWaPress = 0; musOpenJam(); break;            // eject = buka Online
    }
    return;
  }
  for (int i = 0; i < 2; i++) {                                // SHUF / REP
    if (!musHit(x, y, waTgX[i], waTgY - 3, waTgW, waBH + 6)) continue;
    musWaPress = 7 + i; vibTap(); needRedraw = true;
    if (i == 0) {
      musShufMode = (musShufMode + 1) % 3; musPrefsDirty = true; musPrefsMs = millis();
      showToast(musShufMode == 0 ? RPTR("Acak: mati") : (musShufMode == 1 ? RPTR("Acak: biasa") : RPTR("Acak: AI (RYNE)")));
    } else {
      musRepeat = (musRepeat + 1) % 3; musPrefsDirty = true; musPrefsMs = millis();
    }
    return;
  }
  if (musHit(x, y, waDigX - 12, waL1Y, waDigTot + 24, waP + waDigH + waP)) {       // ketuk angka waktu = berjalan <-> sisa
    musWaRemain = !musWaRemain; vibTap(); needRedraw = true; return;
  }
  if (musHit(x, y, waL2X, waL2Y, waL2W, waL2H)) {                              // ketuk LCD judul = cover besar
    musPage = 5; vibTap(); needRedraw = true; return;
  }
  if (musHit(x, y, waListX, waListY, waListW, waListH)) {                      // playlist: tekan -> ketuk (saat lepas) atau geser
    bool wasGliding = musWaGlide;
    musWaGlide = false; musWaVel = 0.f;
    musPtrMode = 7; musPtrX0 = x; musPtrY0 = y; musPtrLastY = y;
    musPtrT0 = millis(); musPtrMoveT = musPtrT0;
    int rel = y - (waListY + 1) + (int)musWaPx, idx = rel / waRowH;
    musPressRow = (wasGliding || rel < 0 || idx >= waListN()) ? -1 : idx;
    needRedraw = true; return;
  }
}

// =====================================================================
//  WINAMP_MODERN_V1 -- skin "Amp Modern" (musSkin == 2): tata letak sama dengan skin Amp klasik (semua koordinat dari
//  musWaLayout, jadi hit-test sentuh TIDAK berubah), tapi digambar mulus ala Nyx OS: panel membulat, tombol pil,
//  segmen waktu membulat, spektrum & volume & seek berupa bar halus (bukan LED kotak). Warna = tema aktif (T()):
//  accent2 (teal pada tema Nyx) untuk data, accent (violet) hanya untuk tombol play & baris terpilih.
// =====================================================================
static void waPanelM(LGFX_Sprite& s, int x, int y, int w, int h, int r, uint16_t fill) {
  nyxAaRR(s, x, y, w, h, r, T().divider);
  nyxAaRR(s, x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : r, fill);
}
static void waDigitM(LGFX_Sprite& s, int x, int y, int w, int h, int t, int d, uint16_t on, uint16_t off) {
  static const uint8_t M[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
  uint8_t m = (d >= 0 && d <= 9) ? M[d] : 0;
  int hh = h / 2;
  int sx[7] = {x + t, x + w - t, x + w - t, x + t, x, x, x + t};                       // a b c d e f g
  int sy[7] = {y, y + 1, y + hh + 1, y + h - t, y + hh + 1, y + 1, y + hh - t / 2};
  int sw[7] = {w - 2 * t, t, t, w - 2 * t, t, t, w - 2 * t};
  int sh[7] = {t, hh - 2, hh - 2, t, hh - 2, hh - 2, t};
  for (int i = 0; i < 7; i++) {
    int r = (sw[i] < sh[i] ? sw[i] : sh[i]) / 2; if (r < 1) r = 1;
    nyxAaRR(s, sx[i], sy[i], sw[i], sh[i], r, ((m >> i) & 1) ? on : off);
  }
}
static void waDrawTimeM(LGFX_Sprite& s, uint32_t ms, bool neg) {
  uint32_t sec = ms / 1000;
  int mm = (int)((sec / 60) % 100), ss = (int)(sec % 60);
  int x = waDigX, y = waL1Y + waP, colW = waDigT * 2;
  uint16_t on = T().accent2, off = blend565(T().surface, T().accent2, 30);
  if (neg) nyxAaRR(s, x - 8, y + waDigH / 2 - waDigT / 2, 6, waDigT, 1, on);
  waDigitM(s, x, y, waDigW, waDigH, waDigT, mm / 10, on, off); x += waDigW + waDigG;
  waDigitM(s, x, y, waDigW, waDigH, waDigT, mm % 10, on, off); x += waDigW + waDigG;
  nyxAaRR(s, x + (colW - waDigT) / 2, y + waDigH / 3 - waDigT / 2, waDigT, waDigT, waDigT / 2, on);
  nyxAaRR(s, x + (colW - waDigT) / 2, y + (2 * waDigH) / 3 - waDigT / 2, waDigT, waDigT, waDigT / 2, on);
  x += colW + waDigG;
  waDigitM(s, x, y, waDigW, waDigH, waDigT, ss / 10, on, off); x += waDigW + waDigG;
  waDigitM(s, x, y, waDigW, waDigH, waDigT, ss % 10, on, off);
}
static void waDrawStateM(LGFX_Sprite& s, bool playing, bool paused) {
  int cx = waL1X + 9, cy = waL1Y + waP + waDigH / 2;
  if (playing)     nyxAaTri(s, cx - 3, cy - 5, cx - 3, cy + 5, cx + 4, cy, T().accent2);
  else if (paused) { nyxAaRR(s, cx - 4, cy - 5, 3, 10, 1, T().subtext); nyxAaRR(s, cx + 1, cy - 5, 3, 10, 1, T().subtext); }
  else             nyxAaCircle(s, cx, cy, 3, T().subtext);
}
static void waSpecM(LGFX_Sprite& s, int x, int y, int w, int h, bool playing) {
  uint32_t now = millis();
  float dt = musWaAnimT ? (float)(now - musWaAnimT) * 0.001f : 0.f;
  musWaAnimT = now;
  if (dt > 0.25f) dt = 0.25f;
  const int step = waBig ? 7 : 4, bw = step - 2;
  int nb = w / step; if (nb > 24) nb = 24; if (nb < 4) nb = 4;
  int x0 = x + (w - (nb * step - (step - bw))) / 2;
  for (int i = 0; i < nb; i++) {
    float tgt = 0.f;
    if (playing) {
      float f = 1.f - 0.5f * (float)i / (float)nb;
      tgt = f * (0.2f + 0.8f * fabsf(sinf(now * 0.0021f * (1.f + 0.23f * i) + i * 1.7f) * cosf(now * 0.0013f + i * 0.9f)));
    }
    float& e = musWaEq[i];
    float k = dt * 16.f; if (k > 1.f) k = 1.f;
    if (tgt > e) e += (tgt - e) * k; else { e -= dt * 1.4f; if (e < tgt) e = tgt; }
    float& pk = musWaPk[i];
    if (e >= pk) pk = e; else { pk -= dt * 0.45f; if (pk < e) pk = e; }
    int bx = x0 + i * step;
    int bh = (int)(e * (float)h + 0.5f); if (bh < bw) bh = bw;                       // diam: titik bulat kecil
    uint16_t col = (e < 0.03f) ? blend565(T().surface, T().accent2, 70) : blend565(T().accent2, 0xFFFF, (uint8_t)(e * 110.f));
    nyxAaRR(s, bx, y + h - bh, bw, bh, bw / 2, col);
    int py = y + h - (int)(pk * (float)h + 0.5f) - 3;
    if (pk > e + 0.06f && py >= y) nyxAaRR(s, bx, py, bw, 2, 1, blend565(T().surface, T().text, 150));
  }
}
static void waTbBtnM(LGFX_Sprite& s, int i, const char* lbl, bool down) {
  int x = waTbBX[i], y = waTbBY, o = down ? 1 : 0;
  nyxAaRR(s, x, y, waTbBW, waTbBH, waTbBH / 2, down ? T().divider : blend565(T().surface, T().text, 22));
  s.setTextSize(1); s.setTextColor(T().text);
  int tw = s.textWidth(lbl);
  if (i == 0) {                                      // BT: titik status TWS
    uint16_t dc;
    if (musOutSpk)                      dc = T().accent2;
    else if (!musCamAlive)              dc = T().danger;
    else if (musBtConn)                 dc = T().good;
    else if (musConnecting)             dc = ((millis() / 300) & 1) ? T().accent2 : T().subtext;
    else                                dc = T().subtext;
    nyxAaCircle(s, x + 7 + o, y + waTbBH / 2 + o, 2, dc);
    s.setCursor(x + 12 + o, y + (waTbBH - 8) / 2 + o);
  } else {
    s.setCursor(x + (waTbBW - tw) / 2 + o, y + (waTbBH - 8) / 2 + o);
  }
  s.print(lbl);
}
static void waToggleM(LGFX_Sprite& s, int x, const char* lbl, bool on, bool down) {
  nyxAaRR(s, x, waTgY, waTgW, waBH, waBH / 2, down ? T().divider : T().surface2);
  if (on) nyxAaRRRing(s, x, waTgY, waTgW, waBH, waBH / 2, T().accent2);
  s.setTextSize(1); s.setTextColor(on ? T().accent2 : T().text);
  int tw = s.textWidth(lbl);
  s.setCursor(x + (waTgW - tw) / 2, waTgY + (waBH - 8) / 2);
  s.print(lbl);
}
static void waDrawListM(LGFX_Sprite& s) {
  int n = waListN(), cur = waListCur();
  waPanelM(s, waX, waPlY, waW, waPlB - waPlY, 10, T().surface);
  s.setTextSize(1); s.setTextColor(T().subtext);
  s.setCursor(waX + 10, waPlY + 2 + (waStrH - 8) / 2); s.print("PLAYLIST");
  { char cb[24]; snprintf(cb, sizeof(cb), "%d/%d", (cur >= 0 && cur < n) ? cur + 1 : 0, n);
    s.setCursor(waX + waW - 10 - s.textWidth(cb), waPlY + 2 + (waStrH - 8) / 2); s.print(cb); }

  float mx = (float)waMax(n);
  if (cur != musWaLastCur && musPtrMode != 8 && !musWaGlide) {
    musWaLastCur = cur;
    if (cur >= 0 && cur < n) musWaPx = (float)(cur * waRowH - (waListH - waRowH) / 2);
  }
  if (musWaPx > mx) musWaPx = mx;
  if (musWaPx < 0.f) musWaPx = 0.f;

  s.setClipRect(waListX + 1, waListY + 1, waListW - 2, waListH - 2);
  s.setTextSize(1); s.setTextWrap(false, false);
  if (n <= 0) {
    s.setTextColor(T().subtext);
    const char* em = RPTR("Daftar kosong");
    s.setCursor(waListX + (waListW - s.textWidth(em)) / 2, waListY + waListH / 2 - 4); s.print(em);
  } else {
    int first = (int)(musWaPx / (float)waRowH), frac = (int)musWaPx - first * waRowH;
    int maxc = (waListW - 20) / 6;
    char row[96];
    for (int r = 0; ; r++) {
      int idx = first + r, yy = waListY + 1 - frac + r * waRowH;
      if (idx >= n || yy >= waListY + waListH) break;
      bool isCur = (idx == cur), isPrs = (idx == musPressRow && musPtrMode == 7);
      if (isCur)      nyxAaRR(s, waListX + 2, yy + 1, waListW - 10, waRowH - 2, (waRowH - 2) / 2, T().accent);
      else if (isPrs) nyxAaRR(s, waListX + 2, yy + 1, waListW - 10, waRowH - 2, (waRowH - 2) / 2, T().surface2);
      waRowText(row, sizeof(row), idx);
      musTrunc(row, maxc);
      s.setTextColor(isCur ? T().bg : T().text);
      s.setCursor(waListX + 9, yy + (waRowH - 8) / 2); s.print(row);
    }
  }
  s.clearClipRect();
  if (mx > 0.f) {
    int th = waListH - 6, bh = (th * (waListH - 2)) / (n * waRowH);
    if (bh < 10) bh = 10; if (bh > th) bh = th;
    int by = waListY + 3 + (int)((float)(th - bh) * musWaPx / mx);
    nyxAaRR(s, waListX + waListW - 6, by, 3, bh, 1, blend565(T().surface, T().text, 70));
  }
}
static void musWaDrawM(LGFX_Sprite& s) {
  musWaLayout();
  const uint16_t cBg = T().bg, cPan = T().surface, cPan2 = T().surface2, cAc = T().accent, cTl = T().accent2, cTx = T().text, cSb = T().subtext, cDv = T().divider;
  bool loaded = musLoaded, playing = musLoaded && !musPaused;
  s.setTextWrap(false, false);
  s.fillRect(waX, waY, waW, waPlB - waY, cBg);

  // bilah judul
  s.setTextSize(1); s.setTextColor(cTx);
  { const char* lb = "NYX AMP"; int tw = s.textWidth(lb);
    s.setCursor(waX + 6, waY + (waTbH - 8) / 2); s.print(lb);
    int lx = waX + 6 + tw + 8, lw = waTbBX[0] - 6 - lx;
    if (lw > 4) nyxAaRR(s, lx, waY + waTbH / 2 - 1, lw, 2, 1, cDv); }
  waTbBtnM(s, 0, "BT", musWaPress == 9);
  waTbBtnM(s, 1, "RY", musWaPress == 10);
  waTbBtnM(s, 2, "SK", musWaPress == 11);
  waTbBtnM(s, 3, "EQ", musWaPress == 13);   // MUS_EQ_V1

  // panel 1: waktu + spektrum
  waPanelM(s, waL1X, waL1Y, waL1W, waL1H, 8, cPan);
  uint32_t shown = loaded ? musPlayedMs : 0; bool neg = false;
  if (musWaRemain && loaded && musDurMs > 0) { shown = (musDurMs > musPlayedMs) ? (musDurMs - musPlayedMs) : 0; neg = true; }
  waDrawTimeM(s, shown, neg);
  waDrawStateM(s, playing, loaded && musPaused);
  waSpecM(s, waL1X + 6, waL1Y + waP + waDigH + waP, waL1W - 12, waSpecH, playing);

  // panel 2: judul berjalan, info, volume
  waPanelM(s, waL2X, waL2Y, waL2W, waL2H, 8, cPan);
  char title[72], mq[112];
  if (musNetMode) { snprintf(title, sizeof(title), "%s - %s", musNetArtist, musNetTitle); snprintf(mq, sizeof(mq), "%d. %s", (int)musNetCur + 1, title); }
  else { char t0[64]; musGetTitle(t0, sizeof(t0), musCur); snprintf(mq, sizeof(mq), "%d. %s", musCur + 1, t0); }
  waMarquee(s, mq, waL2X + 8, waL2Y + (waBig ? 5 : 3), waL2W - 16, waTitSz, cTl);
  {
    char inf[40];
    if (loaded && musKbps) snprintf(inf, sizeof(inf), "%ukbps %u.%ukHz", (unsigned)musKbps, (unsigned)(musSr / 1000), (unsigned)((musSr % 1000) / 100));
    else                   snprintf(inf, sizeof(inf), "--kbps --kHz");
    s.setTextSize(1); s.setTextColor(cSb);
    int iy = waL2Y + (waBig ? 26 : 14);
    if (musNetMode) { int px, py, pw, ph; waPlRect(&px, &py, &pw, &ph); musDrawPlPill(s, px, py, pw, ph, musNetInPlst(), musWaPress == 12); }   // MUS_PLST_V2
    else            { s.setCursor(waL2X + 8, iy); s.print(inf); }
    const char* tag = musNetMode ? "NET" : (musOutSpk ? "SPK" : (musBtConn ? "TWS" : "---"));
    s.setTextColor(cTl);
    s.setCursor(waL2X + waL2W - 8 - s.textWidth(tag), iy); s.print(tag);
    s.setTextColor(musVol == 0 ? T().danger : cSb);
    s.setCursor(waL2X + 8, waVolY + (waVolH - 8) / 2); s.print("VOL");
    int vh = waVolH > 8 ? 8 : waVolH, vy = waVolY + (waVolH - vh) / 2;
    nyxAaRR(s, waVolX, vy, waVolW, vh, vh / 2, cDv);
    int kx = waVolX + (waVolW * musVol) / 127;
    if (kx < waVolX + vh / 2) kx = waVolX + vh / 2;
    if (kx > waVolX + waVolW - vh / 2) kx = waVolX + waVolW - vh / 2;
    if (musVol > 0) nyxAaRR(s, waVolX, vy, kx - waVolX + vh / 2, vh, vh / 2, cTl);
    nyxAaCircle(s, kx, vy + vh / 2, vh / 2 + 1, cTx);
  }

  // seek (tampilan saja)
  {
    int th = 4, ty = waSkY + (waSkH - th) / 2;
    nyxAaRR(s, waSkX, ty, waSkW, th, 2, cDv);
    if (loaded) {
      float pr = (musDurMs > 0) ? (float)musPlayedMs / (float)musDurMs : 0.f;
      if (pr > 1.f) pr = 1.f; if (pr < 0.f) pr = 0.f;
      int kr = waSkH / 2 - 1; if (kr < 3) kr = 3;
      int kx = waSkX + kr + (int)((float)(waSkW - 2 * kr) * pr);
      nyxAaRR(s, waSkX, ty, kx - waSkX + 1, th, 2, cTl);
      nyxAaCircle(s, kx, waSkY + waSkH / 2, kr, cTx);
    }
  }

  // tombol transport (pil)
  for (int i = 0; i < 6; i++) {
    bool dn = (musWaPress == i + 1), isPlay = (i == 1);
    uint16_t bg = isPlay ? (dn ? blend565(cAc, cBg, 70) : cAc) : (dn ? cDv : cPan2);
    nyxAaRR(s, waBX[i], waBY, waBW, waBH, waBH / 2, bg);
    uint16_t ic = isPlay ? cBg : cTx;
    if (i == 2 && loaded && musPaused) ic = cTl;
    waIcon(s, i, waBX[i] + waBW / 2 + (dn ? 1 : 0), waBY + waBH / 2 + (dn ? 1 : 0), ic);
  }
  {
    bool narrow = waTgW < 30;
    const char* sl = musShufMode == 2 ? "AI" : (narrow ? "SH" : "SHUF");
    const char* rl = musRepeat == 2 ? (narrow ? "R1" : "REP1") : (narrow ? "RP" : "REP");
    waToggleM(s, waTgX[0], sl, musShufMode != 0, musWaPress == 7);
    waToggleM(s, waTgX[1], rl, musRepeat != 0, musWaPress == 8);
  }

  waDrawListM(s);
}


// =====================================================================
//  LYRICS_V1 UI: halaman Lirik (musPage == 6). Dibuka dari tombol "LIRIK" di halaman Cover besar.
//  Mulus: baris aktif ditentukan waktu lagu (diinterpolasi antar-update), gulir mengejar target dengan easing
//  (bebas frame-rate), sorot & pudar ditentukan jarak baris ke tengah layar (tanpa lompatan), masuk dengan fade.
//  Geser jari = gulir manual; 2,5 dtk setelah dilepas gulir kembali mengikuti lagu.
// =====================================================================
#define LY_LH   20          // tinggi satu baris teks (ukuran 2)
#define LY_CW   12          // lebar satu huruf (ukuran 2, font monospace)
#define LY_GAP  14          // jarak antar-lirik
#define LY_SUB  3           // maks sub-baris per lirik (sisanya dipotong)
static int   lyHdrY, lyVTop, lyVBot, lyBarY, lyCyC, lyPlayX, lyPrevX, lyNextX;
static float lyScroll = 0.f;
static bool  lyScrollInit = false, lyDrag = false, lyMoved = false, lyUser = false;
static int   lyDragY0 = 0, lyDragLastY = 0, lyFrom = 0;
static uint32_t lyAnimT = 0, lyOpenMs = 0, lyDocFadeMs = 0, lyUserT = 0, lySeenVer = 0xFFFFFFFFu, lyLayVer = 0xFFFFFFFFu;
static uint32_t lyPrevPlayed = 0, lyPrevAt = 0;
static int   lyLayCpl = -1, lyTotalH = 0;
static int32_t lyYTop[LRC_MAX_LINES] EXT_RAM_BSS_ATTR;
static int32_t lyHgt[LRC_MAX_LINES]  EXT_RAM_BSS_ATTR;

static void musLyGeom() {
  int W = SCR_W, H = SCR_H;
  int top = 30, bot = H - BACK_H - 4;
  lyHdrY = top + 4; lyVTop = top + 22;
  lyCyC = bot - 22; lyBarY = lyCyC - 34; lyVBot = lyBarY - 8;
  int sp = (W >= H) ? 74 : 62;
  lyPlayX = W / 2; lyPrevX = W / 2 - sp; lyNextX = W / 2 + sp;
}
static void musLyOpen(int from) {
  musPage = 6; lyFrom = from;
  lyOpenMs = millis(); lyAnimT = 0; lyUser = false; lyDrag = false;
  lyScrollInit = false;
  needRedraw = true;
}
// waktu lagu (ms) yang mulus: musPlayedMs hanya diperbarui berkala, di antaranya diinterpolasi
static uint32_t musLyNow(uint32_t now) {
  uint32_t pm = musPlayedMs;
  if (pm != lyPrevPlayed) { lyPrevPlayed = pm; lyPrevAt = now; }
  uint32_t t = pm;
  if (musLoaded && !musPaused && pm > 0) { uint32_t d = now - lyPrevAt; if (d > 350) d = 350; t += d; }
  return t;
}
// PETLYRIC_V2: perkiraan suku kata & tempo lagu (ms per suku kata)
static int musLySyl(const char* s) {
  int n = 0; bool vow = false;
  for (; *s; s++) { const bool v = strchr("aiueoyAIUEOY", *s) != nullptr; if (v && !vow) n++; vow = v; }
  return n;
}
static uint32_t musLyTempo() {
  static uint32_t ver = 0xFFFFFFFFu, val = 350;
  if (ver == lyDocVer) return val;
  ver = lyDocVer; val = 350;
  const LyDoc* d = lyCur;
  uint16_t hist[60] = {0}; int cnt = 0;                   // kotak 20 ms, sampai 1200 ms
  for (int i = 0; i + 1 < d->n; i++) {
    const int syl = musLySyl(d->text + d->ln[i].off);
    const uint32_t gap = d->ln[i + 1].ms - d->ln[i].ms;
    if (syl < 3 || gap > 8000) continue;
    uint32_t b = gap / syl / 20; if (b > 59) b = 59;
    hist[b]++; cnt++;
  }
  for (int i = 0, acc = 0; cnt && i < 60; i++) { acc += hist[i]; if (acc * 5 >= cnt * 2) { val = i * 20 + 10; break; } }   // persentil 40
  return val;
}
// PETLYRIC_V1: baris lirik aktif untuk Accretion Pet (false = tidak ada lirik tersinkron)
bool musPetLyric(char* out, int cap, uint32_t* el, uint32_t* dur) {
  const LyDoc* d = lyCur;
  if (lyState != LY_OK || !d->synced || d->n <= 0) return false;
  int32_t tt = (int32_t)musLyNow(millis()) + acpLyricShift;   // PETLYRIC_V2: geser sinkron (minus = lirik lebih lambat)
  const uint32_t t = tt < 0 ? 0 : (uint32_t)tt;
  const int i = lrcFindLine(d->ln, d->n, t);
  if (i < 0) return false;
  const char* s = d->text + d->ln[i].off;
  lrcFoldAscii(s, strlen(s), out, cap);                   // font pet hanya ASCII
  *el = t - d->ln[i].ms;
  uint32_t len = i + 1 < d->n ? d->ln[i + 1].ms - d->ln[i].ms : 4000;
  const uint32_t sing = (uint32_t)musLySyl(s) * musLyTempo();   // PETLYRIC_V2: sisa waktu dianggap jeda
  const uint32_t maxSing = len * 19 / 20;
  *dur = sing && sing < maxSing ? sing : maxSing;
  return true;
}
static void musLyLayout() {
  int cpl = (SCR_W - 32) / LY_CW;
  if (cpl == lyLayCpl && lyLayVer == lyDocVer) return;
  lyLayCpl = cpl; lyLayVer = lyDocVer;
  const LyDoc* d = lyCur;
  int y = 0, st[4], ln[4];
  for (int i = 0; i < d->n; i++) {
    int sub = lrcWrap(d->text + d->ln[i].off, cpl, LY_SUB, st, ln);
    lyYTop[i] = y; lyHgt[i] = sub * LY_LH;
    y += sub * LY_LH + LY_GAP;
  }
  lyTotalH = y > LY_GAP ? y - LY_GAP : 0;
}
static float lyEase(float f) { if (f < 0.f) f = 0.f; if (f > 1.f) f = 1.f; return f * f * (3.f - 2.f * f); }
static uint8_t lyA(float f) { if (f < 0.f) f = 0.f; if (f > 1.f) f = 1.f; return (uint8_t)(f * 255.f); }
static void musLyCenterMsg(LGFX_Sprite& s, const char* m, int dy, uint16_t col, int sz) {
  s.setTextSize(sz);
  int cpl = (SCR_W - 24) / (6 * sz), st[4], ln[4];
  int n = lrcWrap(m, cpl, 3, st, ln);
  int lh = 8 * sz + 4, y = (lyVTop + lyVBot) / 2 - (n * lh) / 2 + dy;
  s.setTextColor(col);
  for (int i = 0; i < n; i++) {
    char tmp[64]; int L = ln[i]; if (L > 62) L = 62;
    memcpy(tmp, m + st[i], L); tmp[L] = 0;
    s.setCursor((SCR_W - L * 6 * sz) / 2, y + i * lh); s.print(tmp);
  }
}
// tombol kecil "LIRIK" di halaman Cover besar (digambar & dites sentuh dengan kotak yang sama)
static void musLyPillRect(int* x, int* y, int* w, int* h) {
  *w = 52; *h = 20; *x = SCR_W - 14 - *w;
  *y = (SCR_W >= SCR_H) ? (mBgY - 2) : 32;
}
static void musLyDrawPill(LGFX_Sprite& s, uint16_t acc) {
  int x, y, w, h; musLyPillRect(&x, &y, &w, &h);
  musOutline(s, x, y, w, h, h / 2, (lyState == LY_OK) ? acc : blend565(T().bg, T().text, 90));
  s.setTextSize(1);
  s.setTextColor((lyState == LY_OK) ? acc : (uint16_t)T().subtext);
  s.setCursor(x + (w - 5 * 6) / 2, y + (h - 8) / 2); s.print("LIRIK");
}

static void musLyDraw(LGFX_Sprite& s) {
  musLyGeom();
  uint32_t now = millis();
  float dt = lyAnimT ? (float)(now - lyAnimT) : 16.f; lyAnimT = now;
  if (dt > 100.f) dt = 100.f; if (dt < 1.f) dt = 1.f;
  uint16_t acc = musAcc(), bg = T().bg, tx = T().text;
  bool playing = musLoaded && !musPaused;
  int W = SCR_W, vh = lyVBot - lyVTop, cyv = lyVTop + vh / 2;
  if (lySeenVer != lyDocVer) { lySeenVer = lyDocVer; lyDocFadeMs = now; lyScrollInit = false; }
  float fade = lyEase(fminf((float)(now - lyOpenMs) / 320.f, (float)(now - lyDocFadeMs) / 380.f));
  bool animating = fade < 1.f;
  const LyDoc* d = lyCur;
  int st = lyState;

  // ---- header: judul - artis (kiri), penanda jenis (kanan) ----
  {
    char h[112];
    if (lyArtist[0]) snprintf(h, sizeof(h), "%s - %s", lyTitle, lyArtist); else snprintf(h, sizeof(h), "%s", lyTitle);
    musTrunc(h, (W - 28 - 46) / 6);
    s.setTextSize(1); s.setTextColor(blend565(bg, tx, lyA(0.9f * fade + 0.1f)));
    s.setCursor(14, lyHdrY + 2); s.print(h);
    const char* tag = (st == LY_OK && d->synced) ? "LRC" : ((st == LY_OK) ? "TXT" : "");
    if (tag[0]) { s.setTextColor(acc); s.setCursor(W - 14 - 18, lyHdrY + 2); s.print(tag); }
  }

  // ---- isi ----
  if (st == LY_OK && d->n > 0) {
    musLyLayout();
    uint32_t t = musLyNow(now);
    float target; int cur = -1;
    if (d->synced) {
      cur = lrcFindLine(d->ln, d->n, t);
      int ci = cur < 0 ? 0 : cur;
      target = (float)lyYTop[ci] + (float)lyHgt[ci] * 0.5f;
    } else {                                              // teks biasa: gulir sebanding dengan progres lagu
      float f = (musDurMs > 0) ? (float)t / (float)musDurMs : 0.f;
      if (f < 0.f) f = 0.f; if (f > 1.f) f = 1.f;
      float a = (float)lyHgt[0] * 0.5f, b = (float)lyYTop[d->n - 1] + (float)lyHgt[d->n - 1] * 0.5f;
      target = a + (b - a) * f;
    }
    if (!lyScrollInit) { lyScroll = target; lyScrollInit = true; }
    if (lyUser && !lyDrag && now - lyUserT > 2500) lyUser = false;
    if (lyDrag) animating = true;
    else if (lyUser) { if (now - lyUserT < 2600) animating = false; }
    else {
      float k = 1.f - expf(-dt / 120.f);
      lyScroll += (target - lyScroll) * k;
      if (fabsf(target - lyScroll) < 0.4f) lyScroll = target; else animating = true;
    }
    uint16_t cIn = blend565(bg, tx, 96), cAct = blend565(acc, tx, 70);
    s.setClipRect(0, lyVTop, W, vh);
    s.setTextSize(2); s.setTextWrap(false, false);
    int cpl = lyLayCpl;
    for (int i = 0; i < d->n; i++) {
      float yc = (float)cyv + ((float)lyYTop[i] + (float)lyHgt[i] * 0.5f - lyScroll);
      float top = yc - (float)lyHgt[i] * 0.5f;
      if (top > (float)lyVBot) break;
      if (top + (float)lyHgt[i] < (float)lyVTop) continue;
      float dc = fabsf(yc - (float)cyv);
      float w = lyEase(1.f - dc / ((float)LY_LH * 1.6f));                      // 1 di tengah -> 0 dua baris jauhnya
      float fe = lyEase(((float)vh * 0.5f - dc) / ((float)vh * 0.32f));        // pudar di tepi atas/bawah
      uint16_t col = blend565(cIn, cAct, lyA(w));
      col = blend565(bg, col, lyA(fe * fade));
      const char* tx0 = d->text + d->ln[i].off;
      int sb[4], ln[4];
      int sub = lrcWrap(tx0, cpl, LY_SUB, sb, ln);
      s.setTextColor(col);
      if (!tx0[0]) {                                                           // jeda instrumental
        s.setCursor((W - 3 * LY_CW) / 2, (int)(top + 2)); s.print("...");
      } else for (int k2 = 0; k2 < sub; k2++) {
        char tmp[64]; int L = ln[k2]; if (L > 62) L = 62;
        memcpy(tmp, tx0 + sb[k2], L); tmp[L] = 0;
        if (k2 == LY_SUB - 1 && sb[k2] + ln[k2] < (int)strlen(tx0) && L > 2) { tmp[L - 1] = '.'; tmp[L - 2] = '.'; }   // dipotong
        s.setCursor((W - L * LY_CW) / 2, (int)(top + (float)(k2 * LY_LH) + 2.f)); s.print(tmp);
      }
      if (d->synced && i == cur && fe > 0.2f) nyxAaCircle(s, 7, (int)yc, 3, blend565(bg, acc, lyA(fe * fade)));   // penanda lagu sedang di sini
    }
    s.clearClipRect();
  } else {
    uint16_t sub = blend565(bg, (uint16_t)T().subtext, lyA(fade));
    char m[64];
    if (st == LY_FS || st == LY_WAIT || st == LY_NET) {
      int dots = (int)((now / 350) % 4);
      snprintf(m, sizeof(m), RPTR("Mencari lirik%.*s"), dots, "...");
      musLyCenterMsg(s, m, 0, blend565(bg, tx, lyA(0.8f * fade)), 2);
      animating = true;
    } else if (st == LY_MISS) {
      musLyCenterMsg(s, RPTR("Lirik tidak ditemukan"), -14, blend565(bg, tx, lyA(0.85f * fade)), 2);
      musLyCenterMsg(s, lyLocal ? RPTR("Ketuk untuk coba lagi, atau taruh file .lrc bernama sama di samping lagu") : RPTR("Ketuk untuk coba lagi"), 30, sub, 1);
    } else if (st == LY_ERR) {
      musLyCenterMsg(s, lyErr == 1 ? RPTR("WiFi belum terhubung") : (lyErr == 2 ? RPTR("RAM tidak cukup") : RPTR("Gagal mengambil lirik")), -14, blend565(bg, tx, lyA(0.85f * fade)), 2);
      musLyCenterMsg(s, RPTR("Ketuk untuk coba lagi"), 30, sub, 1);
    } else if (st == LY_INSTR) {
      musLyCenterMsg(s, "Instrumental", 0, blend565(bg, tx, lyA(0.85f * fade)), 2);
    } else {
      musLyCenterMsg(s, RPTR("Belum ada lagu diputar"), 0, sub, 2);
    }
  }

  // ---- progres + kontrol (gaya sama dengan Cover besar) ----
  {
    int bx = 14, bw = W - 28;
    float pr = (musDurMs > 0) ? (float)musPlayedMs / (float)musDurMs : 0.f;
    if (pr > 1.f) pr = 1.f;
    int fw = musLoaded ? (int)(pr * bw) : 0;
    nyxAaRR(s, bx, lyBarY + 1, bw, 4, 2, blend565(bg, tx, 40));
    if (fw > 3) nyxAaRR(s, bx, lyBarY + 1, fw, 4, 2, acc);
    char t1[12], t2[12];
    musFmtTime(t1, musLoaded ? musPlayedMs : 0);
    if (musLoaded && musDurMs > 0) musFmtTime(t2, musDurMs); else strcpy(t2, "--:--");
    s.setTextSize(1);
    s.setTextColor(tx);                s.setCursor(bx, lyBarY + 11); s.print(t1);
    s.setTextColor(T().subtext);       s.setCursor(bx + bw - s.textWidth(t2), lyBarY + 11); s.print(t2);
    musDrawIcon(s, 0, lyPrevX, lyCyC, tx);
    musDrawIcon(s, 1, lyNextX, lyCyC, tx);
    uint16_t pc = (musPressCtl == 1) ? blend565(acc, bg, 70) : acc;
    nyxAaCircle(s, lyPlayX, lyCyC, mPlayR + 2, pc);
    musDrawIcon(s, playing ? 3 : 2, lyPlayX, lyCyC, bg);
  }
  lyAnimating = animating;
}

static void musLyTouch(int x, int y, bool held, bool isNew) {
  musLyGeom();
  if (!isNew && !held) {                                   // jari diangkat
    if (lyDrag) {
      lyDrag = false;
      if (lyMoved) lyUserT = millis();
      else if (lyState == LY_MISS || lyState == LY_ERR) { musLyRetry(); vibTap(); }
      needRedraw = true;
    }
    musPressCtl = 0;
    return;
  }
  if (isNew) {
    if (isBack(x, y)) { musPage = lyFrom; lyDrag = false; needRedraw = true; return; }
    if (musHitC(x, y, lyPlayX, lyCyC, mPlayR + 8)) { musPost('u', 0, nullptr); musPressCtl = 1; vibTap(); needRedraw = true; return; }
    if (musHitC(x, y, lyPrevX, lyCyC, 22)) { musPost('b', 0, nullptr); vibTap(); needRedraw = true; return; }
    if (musHitC(x, y, lyNextX, lyCyC, 22)) { musPost('n', 0, nullptr); vibTap(); needRedraw = true; return; }
    if (y >= lyVTop && y <= lyVBot) { lyDrag = true; lyMoved = false; lyDragY0 = y; lyDragLastY = y; return; }
    if (y < lyVTop) { musPage = lyFrom; needRedraw = true; }     // ketuk header = kembali
    return;
  }
  if (held && lyDrag) {
    if (abs(y - lyDragY0) > 6) lyMoved = true;
    if (lyMoved && lyState == LY_OK && lyCur->n > 0) {
      lyScroll -= (float)(y - lyDragLastY);
      float lo = (float)lyHgt[0] * 0.5f - 24.f;
      float hi = (float)lyYTop[lyCur->n - 1] + (float)lyHgt[lyCur->n - 1] * 0.5f + 24.f;
      if (lyScroll < lo) lyScroll = lo; if (lyScroll > hi) lyScroll = hi;
      lyUser = true; lyUserT = millis();
      needRedraw = true;
    }
    lyDragLastY = y;
  }
}

// =====================================================================
//  MUS_EQ_V1 -- halaman Equalizer (musPage == 7): 7 slider vertikal + preset.
//  Dibuka dari tombol "EQ" di bilah judul skin Amp (atau chip "EQ" di pemutar lama).
//  Hanya berlaku utk output SPK (audio BT lewat CAM tidak melewati musEq.h).
// =====================================================================
static int eqDrag  = -1;   // kolom slider yg sedang digeser (-1 = tidak ada)
static int eqPress = -1;   // preset yg sedang ditekan (efek tekan), -1 = tidak ada
static int eqX0, eqColW, eqTrkY0, eqTrkY1, eqChipY, eqChipW, eqChipH, eqPerRow, eqHdrY, eqHdrH, eqTgX, eqTgW;

static void musEqLayout() {
  const int W = SCR_W, H = SCR_H;
  const int top = 26, bot = H - 30;                 // 30 px bawah = home bar (ketuk = kembali)
  eqColW = (W - 24) / EQ_NB;
  eqX0 = (W - eqColW * EQ_NB) / 2;
  eqPerRow = (W >= 300) ? 5 : 3;
  const int rows = (EQ_NPRE + 1 + eqPerRow - 1) / eqPerRow;
  eqChipH = 20;
  eqChipW = (W - 24 - (eqPerRow - 1) * 3) / eqPerRow;
  eqChipY = bot - (rows * eqChipH + (rows - 1) * 3);
  eqHdrY = top; eqHdrH = 20;
  eqTgW = 50; eqTgX = W - 12 - eqTgW;
  eqTrkY0 = top + eqHdrH + 4 + 18;                  // ruang label dB di atas jalur
  eqTrkY1 = eqChipY - 8 - 20;                       // ruang label frekuensi di bawah jalur
  if (eqTrkY1 - eqTrkY0 < 40) eqTrkY1 = eqTrkY0 + 40;
}

static void musEqOpen() {
  musPage = 7; eqDrag = -1; eqPress = -1; musWaPress = 0; needRedraw = true;
}

static void musEqDraw(LGFX_Sprite& s) {
  musEqLayout();
  const uint16_t cTx = T().text, cSb = T().subtext, cAc = T().accent, cAc2 = T().accent2, cDv = T().divider, cS2 = T().surface2;
  const bool on = eqOn;
  s.setTextWrap(false, false);
  s.setTextSize(1);

  // header: judul + nama preset + saklar ON/OFF
  s.setTextColor(cTx); s.setCursor(12, eqHdrY + 6); s.print("EQUALIZER");
  { const char* nm = (eqPreset >= 0) ? EQ_PNAME[eqPreset] : "Custom";
    s.setTextColor(on ? cAc2 : cSb); s.setCursor(12 + 9 * 6 + 8, eqHdrY + 6); s.print(nm); }
  nyxAaRR(s, eqTgX, eqHdrY, eqTgW, eqHdrH - 2, (eqHdrH - 2) / 2, on ? cAc : cS2);
  { const char* t = on ? "ON" : "OFF"; int tw = s.textWidth(t);
    s.setTextColor(on ? T().bg : cSb); s.setCursor(eqTgX + (eqTgW - tw) / 2, eqHdrY + 5); s.print(t); }

  // 7 slider vertikal
  const int ym = (eqTrkY0 + eqTrkY1) / 2, half = (eqTrkY1 - eqTrkY0) / 2;
  const uint16_t cTrack = blend565(T().bg, cTx, 40);
  const uint16_t cFill  = on ? cAc : blend565(T().bg, cSb, 120);
  for (int i = 0; i < EQ_NB; i++) {
    const int cx = eqX0 + i * eqColW + eqColW / 2;
    const int g = eqGain[i];
    const int ty = ym - (g * half) / EQ_DBMAX;
    s.fillRect(cx - 2, eqTrkY0, 4, eqTrkY1 - eqTrkY0 + 1, cTrack);
    if (g > 0)      s.fillRect(cx - 2, ty, 4, ym - ty + 1, cFill);
    else if (g < 0) s.fillRect(cx - 2, ym, 4, ty - ym + 1, cFill);
    s.fillRect(cx - 8, ym, 17, 1, cSb);                                   // garis 0 dB
    const bool dr = (eqDrag == i);
    nyxAaCircle(s, cx, ty, dr ? 9 : 7, on ? cAc : cSb);
    nyxAaCircle(s, cx, ty, dr ? 4 : 3, T().bg);
    char b[8];
    if (g == 0) { b[0] = '0'; b[1] = 0; } else snprintf(b, sizeof(b), "%+d", g);
    int tw = s.textWidth(b);
    s.setTextColor((g != 0 && on) ? cTx : cSb); s.setCursor(cx - tw / 2, eqTrkY0 - 18); s.print(b);
    tw = s.textWidth(EQ_FLBL[i]);
    s.setTextColor(cSb); s.setCursor(cx - tw / 2, eqTrkY1 + 11); s.print(EQ_FLBL[i]);
  }

  // preset
  for (int p = 0; p <= EQ_NPRE; p++) {                        // indeks EQ_NPRE = chip Custom
    const int col = p % eqPerRow, row = p / eqPerRow;
    const int x = 12 + col * (eqChipW + 3), y = eqChipY + row * (eqChipH + 3);
    const bool sel = (eqPreset == (p == EQ_NPRE ? -1 : p)), dn = (eqPress == p);
    nyxAaRR(s, x, y, eqChipW, eqChipH, eqChipH / 2, dn ? cDv : cS2);
    if (sel) nyxAaRRRing(s, x, y, eqChipW, eqChipH, eqChipH / 2, on ? cAc2 : cSb);
    const char* nm = (p == EQ_NPRE) ? "Custom" : EQ_PNAME[p]; int tw = s.textWidth(nm);
    s.setTextColor((sel && on) ? cAc2 : cTx); s.setCursor(x + (eqChipW - tw) / 2, y + (eqChipH - 8) / 2); s.print(nm);
  }

  if (!musOutSpk) {                                                       // EQ tidak menyentuh jalur Bluetooth
    const char* h = RPTR("EQ works on SPK output only");
    int tw = s.textWidth(h);
    s.setTextColor(T().danger); s.setCursor((SCR_W - tw) / 2, SCR_H - 24); s.print(h);
  }
}

static void musEqPrefsMark() { musPrefsDirty = true; musPrefsMs = millis(); }

static void musEqSetFromY(int i, int y) {
  const int ym = (eqTrkY0 + eqTrkY1) / 2, half = (eqTrkY1 - eqTrkY0) / 2;
  int g = (int)lroundf((float)(ym - y) * (float)EQ_DBMAX / (float)(half > 0 ? half : 1));
  if (g < -EQ_DBMAX) g = -EQ_DBMAX;
  if (g > EQ_DBMAX) g = EQ_DBMAX;
  if (g == eqGain[i]) return;
  eqSetGain(i, g);
  if (!eqOn) { eqOn = true; eqSeq++; }                                    // menggeser slider = menyalakan EQ
  if (g == 0) vibTap();                                                   // klik halus saat tepat di 0 dB
  needRedraw = true; musEqPrefsMark();
}

static void musEqTouch(int x, int y, bool held, bool isNew) {
  musEqLayout();
  if (!isNew && !held) { eqDrag = -1; eqPress = -1; needRedraw = true; return; }     // jari diangkat
  if (!isNew) { if (eqDrag >= 0) musEqSetFromY(eqDrag, y); return; }                 // geser
  eqDrag = -1; eqPress = -1;
  if (isBack(x, y)) { musPage = 0; needRedraw = true; return; }
  if (musHit(x, y, eqTgX - 8, eqHdrY - 4, eqTgW + 16, eqHdrH + 8)) { eqToggle(); musEqPrefsMark(); vibTap(); needRedraw = true; return; }
  if (y >= eqChipY - 3) {
    for (int p = 0; p <= EQ_NPRE; p++) {
      const int col = p % eqPerRow, row = p / eqPerRow;
      const int cx0 = 12 + col * (eqChipW + 3), cy0 = eqChipY + row * (eqChipH + 3);
      if (!musHit(x, y, cx0 - 1, cy0 - 1, eqChipW + 2, eqChipH + 2)) continue;
      if (p == EQ_NPRE) eqApplyCustom(); else eqApplyPreset(p);
      eqPress = p; musEqPrefsMark(); vibTap(); needRedraw = true; return;
    }
    return;
  }
  if (y >= eqTrkY0 - 22 && y <= eqTrkY1 + 22 && x >= eqX0) {
    const int c = (x - eqX0) / eqColW;
    if (c >= 0 && c < EQ_NB) { eqDrag = c; musEqSetFromY(c, y); needRedraw = true; }
  }
}

void drawMusic(LGFX_Sprite& s) {
  musCalcLayout();
  if (musPage != 5) musGlassFree();   // MUS_GLASS_V2: cache kaca hanya hidup selama halaman cover besar terbuka
  if (lvaOn(SCR_MUSIC) && lvtCompose(s, SCR_MUSIC)) return;   // LVAPPS_V1
  appBg(s); drawStatusBar(s);
  if (musPage == 1)      musDrawList(s);
  else if (musPage == 2) musDrawScan(s);
  else if (musPage == 3) ryvDraw(s);
  else if (musPage == 4) musDrawJam(s);          // JAM_UI_V1
  else if (musPage == 5) musDrawBig(s);          // MUS_COVER_V2
  else if (musPage == 6) musLyDraw(s);           // LYRICS_V1
  else if (musPage == 7) musEqDraw(s);           // MUS_EQ_V1
  else if (musSkin == 1) musWaDraw(s);           // WINAMP_SKIN_V1
  else if (musSkin == 2) musWaDrawM(s);          // WINAMP_MODERN_V1
  else                   musDrawPlayer(s);
  if (musPage == 4 && musJamKbOn()) { shDraw(s, SH_JAM, musJamQuery.c_str(), musJamBoxY() + 26); drawKb(s); } else drawBack(s);
  drawToast(s);
}

void musicTouch(int x, int y, bool held, bool isNew) {
  if (lvaOn(SCR_MUSIC) && lvtUse()) return;   // LVAPPS_V1
  musCalcLayout();
  if (isNew) musUiTouch++;                          // sinyal 'interaksi' utk RYNE
  if (musPage == 7) { musEqTouch(x, y, held, isNew); return; }   // MUS_EQ_V1
  if (musPage == 6) { musLyTouch(x, y, held, isNew); return; }   // LYRICS_V1: halaman lirik menangani semua sentuhan (termasuk jari diangkat)
  if (!isNew && !held) { musPtrUp(); return; }      // MUS_UX_V1: jari diangkat

  if (musPage == 0 && (musSkin == 1 || musSkin == 2)) { musWaTouch(x, y, held, isNew); return; }   // WINAMP_MODERN_V1   // WINAMP_SKIN_V1: skin Amp menangani semua sentuhan halaman pemutar

  // slider volume: boleh di-drag (event held)
  if (musPage == 0 && (isNew || held) && musHit(x, y, mVolSX - 6, mVolY - 4, mVolSW + 12, 20)) {
    musSetVol(((x - mVolSX) * 127) / (mVolSW > 0 ? mVolSW : 1));
    needRedraw = true; return;
  }
  if (!isNew) { musPtrMove(x, y); return; }          // MUS_UX_V1: geser

  if (musPage == 4 && musJamKbOn() && y >= kbY() - 2) { kbTouch(x, y); needRedraw = true; return; }   // JAM_UI_V1: keyboard dulu (area-nya menimpa tombol Kembali)
  if (musPage == 4 && musJamKbOn()) {                          // SEARCH_HIST_V1
    int r = shTouch(SH_JAM, musJamQuery.c_str(), musJamQuery, x, y, musJamBoxY() + 26);
    if (r == 2) musJamSubmit();
    if (r) { needRedraw = true; return; }
  }

  if (isBack(x, y)) {
    if (musPage != 0) { if (musJamKbOn()) { kbVisible = false; kbTarget = nullptr; } musPage = 0; needRedraw = true; }
    else navBack();
    return;
  }

  if (musPage == 5) {                               // MUS_COVER_V2: cover besar -- kontrol; ketuk di tempat lain = kembali
    musBigLayout();
    { int px, py, pw, ph; musLyPillRect(&px, &py, &pw, &ph); if (musHit(x, y, px - 8, py - 8, pw + 16, ph + 16)) { musLyOpen(5); vibTap(); return; } }   // LYRICS_V1
    if (musHitC(x, y, mBgPlayX, mBgCy, mPlayR + 8)) { musPost('u', 0, nullptr); musPressCtl = 1; vibTap(); needRedraw = true; return; }
    if (musHitC(x, y, mBgPrevX, mBgCy, 22)) { musPost('b', 0, nullptr); vibTap(); needRedraw = true; return; }
    if (musHitC(x, y, mBgNextX, mBgCy, 22)) { musPost('n', 0, nullptr); vibTap(); needRedraw = true; return; }
    musPage = 0; vibTap(); needRedraw = true; return;
  }
  if (musPage == 3) { ryvTouch(x, y); return; }
  if (musPage == 4) { musJamTouch(x, y); return; }   // JAM_UI_V1

  if (musPage == 1) {
    int n = musListCount(), rows = musListRows();
    if (musLsDown(x, y)) return;                    // MUS_UX_V1: daftar -- ketuk dijalankan saat jari dilepas, bisa digeser
    int bw3 = (SCR_W - 24 - 18) / 4;                // JAM_UI_V1: 4 tombol
    int bx0 = 12, bx1 = 12 + bw3 + 6, bxJ = 12 + 2 * (bw3 + 6), bx2 = 12 + 3 * (bw3 + 6);
    if (musHit(x, y, bx0, mBotY, bw3, mBotH)) { float px = musLsGet(); musLsSet(px <= 0.5f ? (float)musLsMax() : px - (float)(rows * 30)); vibTap(); needRedraw = true; return; }   // MUS_WRAP_V1: di paling atas -> loncat ke paling bawah
    if (musHit(x, y, bx1, mBotY, bw3, mBotH)) { float px = musLsGet(); musLsSet(px >= (float)musLsMax() - 0.5f ? 0.f : px + (float)(rows * 30)); vibTap(); needRedraw = true; return; }   // MUS_WRAP_V1: di paling bawah -> balik ke atas
    if (musHit(x, y, bxJ, mBotY, bw3, mBotH)) { musOpenJam(); vibTap(); needRedraw = true; return; }
    if (musHit(x, y, bx2, mBotY, bw3, mBotH)) { musPage = 0; vibTap(); needRedraw = true; return; }
    return;
  }

  if (musPage == 2) {
    int rows = musScanRows();
    for (int r = 0; r < rows && r < musScanCount; r++) {
      if (musHit(x, y, 12, 58 + r * 30, SCR_W - 24, 28)) {
        musPost('c', 0, musScanName[r]);
        showToast(RPTR("Menghubungkan...")); musPage = 0; vibTap(); needRedraw = true; return;
      }
    }
    int bw3s = (SCR_W - 24 - 12) / 3;
    if (musHit(x, y, 12, mBotY, bw3s, mBotH)) { musPost('a', 0, nullptr); vibTap(); needRedraw = true; return; }
    if (musHit(x, y, 12 + bw3s + 6, mBotY, bw3s, mBotH)) {         // ganti output BT <-> speaker
      musPost('s', 0, nullptr);                                     // hentikan lagu yg sedang jalan di output lama
      musOutSpk = !musOutSpk; musPrefsDirty = true; musPrefsMs = millis(); vibTap();
      showToast(musOutSpk ? RPTR("Output: speaker") : RPTR("Output: Bluetooth"));
      needRedraw = true; return;
    }
    if (musHit(x, y, 12 + (bw3s + 6) * 2, mBotY, bw3s, mBotH)) { musPage = 0; vibTap(); needRedraw = true; return; }
    return;
  }

  // ---- halaman pemutar ----
  if (musHit(x, y, mDafX, mHdrY - 3, mDafW, mChipH + 6)) { musPage = 1; { int t = musCur - musListRows() / 2; musListTop = t < 0 ? 0 : t; musLsFrac = 0; musLsSet(musLsGet()); } vibTap();   // MUS_UX_V1: buka di lagu yang sedang main
    needRedraw = true; return; }
  { int cx, cw; bool vr = mVibeY >= 0 && musHit(x, y, mTitX, mVibeY - 3, mTitW, 14);          // chip RYNE / ketuk baris vibe
    if (vr || (ryvChipRect(&cx, &cw) && musHit(x, y, cx, mHdrY - 3, cw, mChipH + 6))) { musPage = 3; ryvTab = 0; ryvCell = -1; ryvInfo[0] = 0; vibTap(); needRedraw = true; return; } }
  { int jx, jw; if (musJamChipRect(&jx, &jw) && musHit(x, y, jx, mHdrY - 3, jw, mChipH + 6)) { musOpenJam(); vibTap(); needRedraw = true; return; } }   // JAM_UI_V1
  { int ax, aw; if (musAmpChipRect(&ax, &aw) && musHit(x, y, ax, mHdrY - 3, aw, mChipH + 6)) { musSkin = musSkinLast; musPrefsDirty = true; musPrefsMs = millis(); showToast(musSkin == 2 ? RPTR("Skin: Amp Modern") : RPTR("Skin: Amp Klasik")); vibTap(); needRedraw = true; return; } }   // WINAMP_SKIN_V1
  { int ex, ew; if (musEqChipRect(&ex, &ew) && musHit(x, y, ex, mHdrY - 3, ew, mChipH + 6)) { musEqOpen(); vibTap(); return; } }   // MUS_EQ_V1
  if (musHit(x, y, mTwsX, mHdrY - 3, mTwsW, mChipH + 6)) { musPage = 2; musPost('a', 0, nullptr); vibTap(); needRedraw = true; return; }

  if (musHitC(x, y, mPlayX, mCtlCY, mPlayR + 6)) { musPost('u', 0, nullptr); musPressCtl = 1; vibTap(); needRedraw = true; return; }
  if (musHitC(x, y, mPrevX, mCtlCY, 22)) { musPost('b', 0, nullptr); musPressCtl = 2; vibTap(); needRedraw = true; return; }
  if (musHitC(x, y, mNextX, mCtlCY, 22)) { musPost('n', 0, nullptr); musPressCtl = 3; vibTap(); needRedraw = true; return; }
  if (musHitC(x, y, mShufX, mCtlCY, 20)) {
    musPressCtl = 4;
    musShufMode = (musShufMode + 1) % 3; musPrefsDirty = true; musPrefsMs = millis(); vibTap();
    showToast(musShufMode == 0 ? RPTR("Acak: mati") : (musShufMode == 1 ? RPTR("Acak: biasa") : RPTR("Acak: AI (RYNE)")));
    needRedraw = true; return;
  }
  if (!musNetMode && musHitC(x, y, mTitX + mTitW - 8, mSubY + 4, 14)) {          // hati = suka
    musPost('k', 0, nullptr); musLiked = !musLiked; vibTap(); needRedraw = true; return;
  }
  if (musNetMode && musHit(x, y, mTitX + mTitW - 76 - 8, mSubY - 10, 76 + 16, 19)) {   // MUS_PLST_V2: + Playlist
    musNetPlstToggle(); vibTap(); needRedraw = true; return;
  }
  if (musHitC(x, y, mRepX, mCtlCY, 20)) { musPressCtl = 5; musRepeat = (musRepeat + 1) % 3; musPrefsDirty = true; musPrefsMs = millis(); vibTap(); needRedraw = true; return; }

  if (musHitC(x, y, mVolIcX, mVolY + 7, 12)) {      // ikon speaker = bisu / kembalikan
    if (musVol > 0) { musMuteVol = musVol; musSetVol(0); }
    else            { musSetVol(musMuteVol > 0 ? musMuteVol : 80); }
    vibTap(); needRedraw = true; return;
  }
  if (y >= mCovY - 2 && y <= mSubY + 8) {            // MUS_UX_V1: area cover+judul: ketuk = play/jeda (saat dilepas), geser kiri/kanan = lagu lain
    musPtrMode = 5; musPtrX0 = x; musPtrY0 = y; musPtrDx = 0; musPtrT0 = millis(); needRedraw = true; return;
  }
}


// =====================================================================
//  API Voice Memo (dipakai features_renphone.ino)
// =====================================================================
void memoPrepareBt() { musBegin(); }
void memoPlayFile(const char* path) { musBegin(); musPost('w', 0, path); }
void memoStopPlay() { if (musWavMode && musQ) musPost('s', 0, nullptr); }
bool memoPlayActive() { return musWavMode && musLoaded; }
uint32_t memoPlayPosMs() { return musPlayedMs; }
bool memoBtReady() { return musOutSpk || (musCamAlive && musBtConn); }
// VOICEAI_V1 (dipakai voiceai_renphone.ino): suara AI lewat TWS bila Output=Bluetooth DAN TWS tersambung; selain itu speaker.
bool aiBtSelected() { return !musOutSpk && musCamAlive && musBtConn; }
// true = buffer WAV diambil alih musik (jangan di-free pemanggil); false = pemanggil tetap pemilik buffer.
bool aiPlayRamWav(uint8_t* wav, uint32_t len) {
  if (!wav || len <= 44 || !aiBtSelected()) return false;
  musBegin();
  if (!musQ || musRamPend) return false;
  musRamPend = wav; musRamPendLen = len;
  musPost('7', 0, nullptr);
  return true;
}

// AI_STREAM_V1: mulai sesi putar TERBUKA. wav = [44 byte header][PCM], kapasitas cap byte (heap_caps_malloc PSRAM), terisi len byte.
// Buffer diambil alih modul musik; isi sisanya lewat aiStreamAppend(), tutup dgn aiStreamEnd(). CAM mengabaikan panjang data di header.
bool aiPlayRamWavOpen(uint8_t* wav, uint32_t cap, uint32_t len) {
  if (!wav || len <= 44 || cap < len || !aiBtSelected()) return false;
  musBegin();
  if (!musQ || musRamPend) return false;
  if (!musRamMtx) musRamMtx = xSemaphoreCreateMutex();
  musRamPendCap = cap; musRamPendOpen = true;
  musRamPend = wav; musRamPendLen = len;
  musPost('7', 0, nullptr);
  return true;
}
// tambah PCM ke sesi terbuka. Return byte yang masuk (0 = sesi sudah berhenti / belum dimulai / buffer penuh).
uint32_t aiStreamAppend(const uint8_t* pcm, uint32_t n) {
  if (!pcm || !n || !musRamMtx) return 0;
  for (int tries = 0; tries < 200; tries++) {          // sesi baru diminta tapi musTask belum mengambil buffer (maks ~1 dtk)
    uint32_t put = 0; bool pending = false;
    xSemaphoreTake(musRamMtx, portMAX_DELAY);
    if (musRamBuf) {
      if (musRamOpen && musRamLen < musRamCap) {
        uint32_t room = musRamCap - musRamLen;
        put = n < room ? n : room;
        memcpy(musRamBuf + musRamLen, pcm, put);
        __sync_synchronize();
        musRamLen += put;                              // dipublikasikan SETELAH data tertulis
      }
    } else if (musRamPend) pending = true;
    xSemaphoreGive(musRamMtx);
    if (!pending) return put;
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  return 0;
}
// tidak ada data lagi: setelah sisa terkirim, musTask mengirim RP_FINISH; memoPlayActive() jadi false saat CAM selesai memutar.
void aiStreamEnd() { musRamOpen = false; }

// ---- jembatan ke call_renphone.ino (telepon lewat speaker; deklarasi maju ada di file itu) ----
// SPK_FFAT_V1: telepon memakai speaker kalau Output=SPK ATAU TWS tidak tersambung (tidak lagi bergantung pada TWS).
// TWS tersambung + Output=BT -> tetap lewat TWS. Tanpa modul MAX98357A terpasang, set -DCALL_SPK_FALLBACK=0.
#ifndef CALL_SPK_FALLBACK
#define CALL_SPK_FALLBACK 1
#endif
bool callSpkSelected()                     { return musOutSpk || (CALL_SPK_FALLBACK && !(musCamAlive && musBtConn)); }
#if RP_CODEC_ES8311
bool callSpkBegin()                        { spkLiveCall = true; if (spkLiveBegin(8000)) return true; spkLiveCall = false; return false; }
#else
bool callSpkBegin()                        { return spkLiveBegin(8000); }
#endif
void callSpkWrite(const int16_t* pcm, int n) { spkLiveWrite(pcm, n); }
void callSpkEnd()                          { spkLiveEnd(); }

#if RP_CODEC_ES8311
// ---- ES3C35P_AUDIO_V1: jembatan untuk phone.ino (micEnsureI2S/micReleaseI2S), wakeword_renphone.ino, tes nada ----
// Mic & speaker berbagi BCLK/WS lewat ES8311 -> hanya satu objek I2S boleh memegang pin. Aturannya:
//  * mic dibuka -> musik/TTS-nya dihentikan dulu; TTS live (Suara AI) tidak diganggu (mic ditolak);
//  * telepon: speaker live berpindah ke micI2S (duplex) selama mic terbuka, kembali ke spkI2S saat mic ditutup;
//  * speaker non-live ditolak (spkOpenI2S) selama mic terbuka.
bool rpSpkBusy() { return spkI2SOpen || spkDuplex || spkLive || !spkIdleF; }
bool rpSpkEvictForMic() {
  spkLiveParked = false;
  if (spkLive) {
    if (!spkLiveCall) return false;                           // TTS: mic tidak boleh menyela
    if (spkI2SOpen) { spkSilence(); spkCloseI2S(); spkLiveParked = true; }   // telepon: tutup sementara, pindah ke micI2S
    spkMicClaim = true;
    return true;
  }
  if (spkTaskH && (spkI2SOpen || !spkIdleF)) {                // musik: hentikan & tunggu spkTask melepas I2S
    spkStopPlay();
    uint32_t t0 = millis();
    while (!(spkSeenSeq == spkCmdSeq && spkIdleF) && millis() - t0 < 600) vTaskDelay(pdMS_TO_TICKS(5));
    spkPreemptF = true;
    if (!(spkSeenSeq == spkCmdSeq && spkIdleF)) return false;
  }
  spkMicClaim = true;
  return true;
}
void rpSpkAfterMicOpen(bool ok) {
  spkMicClaim = false;
  if (!spkLiveParked) return;
  spkLiveParked = false;
  if (ok) { spkDuplex = true; rpCodecPa(true); }
  else if (spkLive && spkOpenI2S(spkRate)) spkI2S.setTimeout(10);   // mic gagal: telepon tetap lewat spkI2S
}
bool rpSpkMicReleasing() {
  bool w = spkDuplex;
  if (w) { spkDuplex = false; rpCodecPa(false); }
  return w;
}
void rpSpkMicReleased(bool wasDuplex) {
  if (wasDuplex && spkLive && spkOpenI2S(spkRate)) spkI2S.setTimeout(10);
}
#endif

// LVAPPS_V1: jembatan data untuk layar LVGL
#if defined(RP_BOARD_ACCRETION_V3)
static bool musLvOld = false;
bool musLvWant() { return musPage == 4 || (musPage == 0 && !musLvOld); }
int musLvPage() { return musPage; }
bool musLvBack() { if (musPage != 4) return false; musPage = 0; needRedraw = true; return true; }
static LvaTrack musLvRow(int i) {
  return { jamTitle(i), jamArtist(i), jamDurSec(i), musNetMode && i == musNetCur, musPlstFind(jamUrl(i)) >= 0 };
}
void musLvOnline(LvaOnline& o) {
  memset(&o, 0, sizeof(o));
  o.count = jamCount(); o.tag = musJamTag; o.busy = jamBusy(); o.get = musLvRow;
  o.plst = musPlstEnsure() ? musPlstCount() : 0;
  o.source = jamSrcName(); o.query = musJamQuery.c_str();
  o.playing = musLoaded && !musPaused;
  o.progress = (int)(homeMusProgress() * 1000);
  if (musNetMode) { strlcpy(o.now, musNetTitle, sizeof(o.now)); strlcpy(o.by, musNetArtist, sizeof(o.by)); }
  else if (musLoaded && musCur >= 0) { musGetTitle(o.now, sizeof(o.now), musCur); strlcpy(o.by, RPTR("Daftar lagu"), sizeof(o.by)); }
  const char* st = RPTR("Tidak ada hasil.");
  if (o.busy) st = RPTR("Memuat...");
  else if (o.tag == -2) st = RPTR("Playlist masih kosong.");
  else if (jamSrc == JAM_SRC_JAMENDO && strcmp(JAM_CLIENT_ID, "ISI_CLIENT_ID_KAMU") == 0) st = RPTR("JAM_CLIENT_ID belum diisi.");
  else if (WiFi.status() != WL_CONNECTED) st = RPTR("WiFi belum terhubung.");
  else if (jamLastResult() < 0) st = jamLastResult() == -3 ? RPTR("RAM tidak cukup.") : RPTR("Ketuk Cari untuk mencoba lagi.");
  strlcpy(o.status, st, sizeof(o.status));
  uint32_t h = 2166136261u;
  auto mix = [&h](uint32_t v) { h = (h ^ v) * 16777619u; };
  mix(o.count); mix(o.tag); mix(o.busy); mix(o.plst); mix(jamSrc); mix(musNetMode ? musNetCur : -1);
  for (const char* p = o.status; *p; p++) mix((uint8_t)*p);
  for (int i = 0; i < o.count; i++) for (const char* p = jamUrl(i); *p; p++) mix((uint8_t)*p);
  o.sig = h;
}
void musLvLeave() { musLvOld = false; }
void musLvGet(LvaMusic& m) {
  m.loaded = homeMusLoaded(); m.playing = homeMusPlaying();
  homeMusTitle(m.title, sizeof(m.title));
  if (!homeMusTimeStr(m.time, sizeof(m.time), 0)) m.time[0] = 0;
  m.progress = (int)(homeMusProgress() * 1000);
  m.volume = ccVolGet();
}
void musLvAct(int a, int v) {
  if (a == LVA_PREV && musStarted) musPost('b', 0, nullptr);
  else if (a == LVA_PLAY) homeMusToggle();
  else if (a == LVA_NEXT) homeMusNext();
  else if (a == LVA_VOL) ccVolSet(v);
  else if (a == LVA_VOL_END) ccVolCommit();
  else if (a == LVA_LIST) musPage = 1;
  else if (a == LVA_MORE) musLvOld = true;
  else if (a == LVA_ONLINE) musOpenJam();
  else if (a == LVA_PLAYER) musPage = 0;
  else if (a == LVA_SRC) musJamSwitchSrc();
  else if (a == LVA_SEARCH) { musJamQuery = lvaQuery(); musJamSubmit(); }
  else if (a == LVA_GENRE && v >= 0 && v < 5) { musJamTag = v; musJamQuery = ""; musJamFetch("", MJ_CHIP_TAG[v]); }
  else if (a == LVA_ROW && v >= 0 && v < jamCount()) musPost('J', v, nullptr);
  else if (a == LVA_ADD && v >= 0 && v < jamCount()) musPlstToggle(v);
  else if (a == LVA_PLST) {
    if (musJamTag != -2) musPlstShow();
    else if (WiFi.status() != WL_CONNECTED) showToast(RPTR("WiFi belum terhubung"));
    else { musJamTag = 0; musJamFetch("", ""); }
  }
}
#endif
