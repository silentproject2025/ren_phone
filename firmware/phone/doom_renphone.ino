// =================================================================
// APP: DOOM -- port doomgeneric via library ESP-DOOM (Rear Labs).
// File tab TERPISAH, persis pola nes_*_renphone.ino: implementasi
// display/input DOOM ada di sini, phone.ino cuma tahu 5 fungsi publik
// (doomEnter/doomExit/drawDoom/doomTouch/doomIsPlaying) lewat forward
// declaration di dekat AppDef apps[].
//
// RINGKASAN CARA KERJA (baca ini dulu kalau mau ubah sesuatu):
// 1. DOOM (lib ESP-DOOM/doomgeneric) minta kontrak IDoomDisplay &
//    IDoomInput. Di sini keduanya diimplementasikan sbg wrapper tipis
//    di atas infrastruktur yg SUDAH ADA di ren_phone -- BUKAN reinvent:
//      - RenPhoneDoomDisplay bungkus objek global `display` (LGFX) yg
//        udah di-init di setup() phone.ino. Tidak bikin bus SPI baru.
//      - RenPhoneDoomInput itu 8 tombol digital yg diisi dari SATU
//        titik sentuh XPT2046 lewat doomTouch() -- kontrolnya kombinasi
//        d-pad (kiri, maju/mundur) + drag-turn (kanan, noleh),
//        + 4 tombol bulat tetap (Pause/OK/Use/Fire), gaya PERSIS sama
//        dgn skema 2-zona game "Inferno" yg sudah ada duluan.
// 2. Sama seperti NES (Nofrendo): render DOOM (35 tic/detik, banyak
//    baris SPI per frame) TERLALU BERAT utk lewat pipeline canvas biasa
//    (draw ke sprite PSRAM lalu pushSprite tiap loop() UI) -- jadi
//    dijalankan di TASK FreeRTOS TERPISAH (core 1) yg pegang SPI
//    display LANGSUNG, selagi core 0 (loop() utama di phone.ino) SAMA
//    SEKALI tidak boleh nyentuh `display`/`canvas.pushSprite()` (lihat
//    guard doomIsPlaying() yg ditambahkan di loop() phone.ino, pola
//    sama persis dgn nesIsPlaying()).
// 3. DOOM dipaksa ORIENTASI LANDSCAPE selagi app ini aktif (doomgeneric
//    cuma bisa di-Create() SEKALI per sesi & ukuran panelnya fixed
//    compile-time lewat hw_conf.h -- lihat catatan panjang di file itu),
//    lalu dikembalikan ke orientasi semula pas keluar.
// 4. AUDIO (DOOM_AUDIO_V1): engine lokal punya efek suara: RenPhoneDoomPCM (IDoomPCMOutput) -> doomPcmPush() -> speaker/TWS.
//    Matikan dgn -DRP_DOOM_AUDIO=0. Di Luckfox: PCM s16 mono 11025 Hz datang lewat SPI link (LFX_SND_V1) ->
//    doomPcmPush() di musicbt_renphone.ino -> speaker, atau TWS lewat CAM kalau Output = Bluetooth (DOOM_TWS_V1).
// =================================================================

#include "hw_conf.h"
#if !RP_DOOM_LOCAL && !RP_LFX_LINK
#error "RP_DOOM_LOCAL=0 butuh RP_LFX_LINK=1 (DOOM hanya bisa jalan lewat Luckfox)"
#endif
#if RP_DOOM_LOCAL
#include <DoomGlue.h>
#if RP_DOOM_AUDIO   // DOOM_AUDIO_V1
#include <DoomSound.h>
#include <esp_timer.h>
#endif
extern "C" {
#include <doomgeneric_fs.h>
}
#else   // DOOM_LFX_ONLY_V1: engine lokal tidak ikut di-build, cukup kontrak tombol
#include <IDoomInput.h>
#endif

// ---- Kontrak minimal dgn library (lihat IDoomDisplay.h/IDoomInput.h) ----
// DoomButton:: Up/Down/Left/Right/A/B/Start/Select (dipetakan oleh
// DoomGlue.cpp ke KEY_UPARROW/DOWNARROW/LEFT/RIGHTARROW/FIRE/USE/ENTER/ESCAPE)
int vidAudOpen(); uint32_t vidAudClock(int out); void vidAudPause(int out, bool p); void vidAudClose(int out);   // VID_AUDIO_V1
bool doomPcmOpen(uint32_t sr); void doomPcmPush(const int16_t* p, int n); void doomPcmClose();   // LFX_SND_V1 (musicbt_renphone.ino)
static bool doomPcmOn = false;   // LFX_SND_V1: speaker terbuka untuk PCM dari doom di Luckfox
#define EMU_PCM_RATE 22050      // EMU_SND_V1: suara GBA/NES; HARUS sama dgn EMU_SND_RATE di firmware/spi_link/emu/emu.c (paket 'A' format 2)
uint32_t musExtWrite(const uint8_t* d, uint32_t n);
static int vidAudOut = 0; static uint8_t vidAudGen = 0; static bool vidAudFresh = false, vidAudPaused = false;
static uint8_t emuSys = 0;          // EMU_LFX_V1: 0 = DOOM, 1 = GBA, 2 = NES, 3 = video mp4, 4 = Minecraft (MC_APP_V1) (layar main dipakai bersama)
static bool sgDirtyOff = false;   // AGPU_AB_V1
static bool sgNoHd = false;       // AGPU_HD_V1
static bool mcGpu = false;        // MC_GPU_V1: Minecraft mode AGPU (480x320), NVS ui/mcgpu
static bool mcTurbo = false;      // MC_TURBO_V1: AGPU render 320x214 (FPS lebih tinggi), NVS ui/mcturbo
static bool sgFloor = false;      // AGPU_FLOOR_V1: lantai petak (bawaan mati demi fps), NVS ui/sgfloor
static bool agpuRun = false;
static char agpuPick[96] = "";   // AGPU_PICK_V1: model dipilih, relatif ke folder SD ("" = bawaan)       // AGPU_APP_V1: true = emuSys 4 menjalankan agpu
#include "agpu_s3.h"   // AGPU_HOST_V1
static bool mcDetail = false;       // MC_APP_V1: true = render tajam (scale 1), false = ringan (scale 2)
#define EMU_PAD (emuSys && emuSys != 4)   // MC_APP_V1: tata letak gamepad emulator (GBA/NES/video); Minecraft memakai tata letak DOOM
// VID_HUD_V1
static volatile uint32_t vidHudUntil = 0, vidBtnUntil = 0;
static volatile uint16_t vidBtn = 0;
static volatile bool vidPaused = false, vidDone = false;   // VID_END_V1
#define VID_HUD_H 120   // VID_LFX_MEWAH
#define VID_TOP_H 44
#define VID_SL_W 44
static volatile uint16_t vidVal = 0;       // nilai perintah: posisi (permil) / kecepatan (%)
static int vidSpd = 2, vidDrag = -1, vidSlide = 0;
// VID_FPS_PICK_V1
static const uint8_t VID_FPS_OPT[7] = { 0, 10, 12, 14, 18, 24, 30 };   // 0 = Auto
static volatile uint16_t vidFpsSel = 0, vidFpsReal = 0, vidFpsEff = 0;
static volatile bool vidFpsOk = false;       // true kalau program vid di Luckfox sudah mendukung
static volatile uint32_t vidFpsHold = 0;     // abaikan status lama sebentar setelah ganti
static volatile uint32_t vidPendAt = 0;   // VID_YT_V1: panel muncul setelah jeda (menunggu ketukan ke-2)
static volatile bool vidHidden = false;
static const uint8_t VID_SPD[5] = { 50, 75, 100, 125, 150 };
static volatile uint32_t vidPosMs = 0, vidDurMs = 0;
static volatile bool vidLocked = false, vidDirty = false;
// VID_SWITCH_V1: ganti 256 <-> 565 = pemutar ditutup lalu dibuka lagi di detik yang sama
static volatile bool vidHiNow = false;          // mode paket video yang sedang diterima
static bool vidModeOk = false;                  // updater Luckfox paham baris mode di /.update/MP4
static uint8_t vidModeNext = 0;                 // 0 = auto, 1 = 256, 2 = 565 (sekali pakai)
static uint32_t vidStartNext = 0;               // detik mulai (sekali pakai)
static bool vidSwitchPend = false; static uint32_t vidSwitchAt = 0; static String vidSwitchPath;
static volatile bool vidBigPref = true, vidResize = false;   // VID_FIT_V1: true = diperbesar 1,5x, false = 1:1
static char emuRom[96] = "";       // path ROM relatif ke folder data Luckfox
enum { DBTN_UP=0, DBTN_DOWN, DBTN_LEFT, DBTN_RIGHT, DBTN_FIRE, DBTN_USE, DBTN_START, DBTN_SELECT, DBTN_COUNT };

// -----------------------------------------------------------------
// DISPLAY -- bungkus `display` (LGFX) yg SUDAH di-init di phone.ino.
// beginFrame()/endFrame() membuka SATU transaksi SPI utk SELURUH frame
// (bukan per baris) -- writeRow() di antaranya cuma setAddrWindow+
// writePixels (LovyanGFX otomatis lanjutin dari window yg masih
// terbuka), jauh lebih hemat overhead drpd buka/tutup transaksi 200x
// per frame (200 baris konten, lihat DOOM_VIEWPORT_* di hw_conf.h).
// -----------------------------------------------------------------
#if RP_DOOM_LOCAL   // DOOM_LFX_ONLY_V1
class RenPhoneDoomDisplay : public IDoomDisplay {
public:
  bool begin() override { return true; } // display sudah di-init phone.ino setup()
  // v-boost: transaksi SPI dibuka SEKALI & dibiarkan terbuka selama sesi DOOM (ditutup di close()),
  // supaya DMA pita terakhir tetap jalan SELAGI core ini merender frame berikutnya.
  void beginFrame() override { if(!txOpen){ display.startWrite(); txOpen=true; } }
  void writeRow(int x, int y, const uint16_t* rgb565, int count) override {
    display.setAddrWindow(x, y, count, 1);
    display.writePixels((const lgfx::rgb565_t*)rgb565, count);
  }
  bool supportsBand() const override { return true; }
  void writeBand(int x, int y, int w, int h, const uint16_t* wire565) override {
    display.waitDMA();                                            // pita sebelumnya harus selesai dulu
    display.pushImageDMA(x, y, w, h, (const lgfx::swap565_t*)wire565); // data sudah urutan kabel -> tanpa konversi
  }
  void flushDMA() override { display.waitDMA(); }
  void endFrame() override { /* sengaja kosong: transaksi tetap terbuka (lihat beginFrame) */ }
  void close() { if(txOpen){ display.waitDMA(); display.endWrite(); txOpen=false; } }
  // AETHER_SD_FIX_V1: SD lewat SPI berbagi bus dgn layar -> transaksi layar HARUS dilepas selama baca SD
  void busRelease() { if(txOpen){ display.waitDMA(); display.endWrite(); } }
  void busAcquire() { if(txOpen){ display.startWrite(); } }
  int width()  const override { return DOOM_PANEL_W; }
  int height() const override { return DOOM_PANEL_H; }
private:
  bool txOpen = false;
};
#endif   // RP_DOOM_LOCAL

#if RP_DOOM_LOCAL && RP_DOOM_AUDIO   // DOOM_AUDIO_V1
// Keluaran PCM untuk mixer DoomSound.cpp (mono s16 11025 Hz). Jalur keluar = doomPcmOpen/Push/Close (musicbt_renphone.ino):
// speaker, atau TWS kalau Output = Bluetooth. doomPcmPush() tidak memblokir, sedangkan MixerTask menulis tanpa henti, jadi
// write() menahan laju ke jam nyata (produsen maju maksimal ~40 ms dari yang sudah terdengar).
class RenPhoneDoomPCM : public IDoomPCMOutput {
public:
  bool begin(uint32_t sr) override {
    if(on) return true;
    rate = sr ? sr : 11025;
    if(!doomPcmOpen(rate)) return false;   // gagal: DoomSound menandai suara mati, Doom tetap jalan
    written = 0; t0 = esp_timer_get_time(); on = true;
    return true;
  }
  void write(const int16_t* s, size_t n) override {
    if(!on || !n) return;
    doomPcmPush(s, (int)n);
    written += n;
    const int64_t due = t0 + (int64_t)(written * 1000000ULL / rate), now = esp_timer_get_time();
    if(now > due + 150000){ t0 = now - (due - t0); return; }   // tertinggal jauh (SD/WiFi menahan): mulai ulang jam, jangan ngebut mengejar
    const int64_t lead = due - now - 40000;
    if(lead > 1000) vTaskDelay(pdMS_TO_TICKS((lead + 500) / 1000));
  }
  void end() override { if(on){ on = false; doomPcmClose(); } }
private:
  bool on = false; uint32_t rate = 11025; uint64_t written = 0; int64_t t0 = 0;
};
static RenPhoneDoomPCM doomPcmOut;
#endif   // RP_DOOM_AUDIO


// -----------------------------------------------------------------
// INPUT -- 8 tombol digital. `raw[]` diisi dari doomTouch() (dipanggil
// dari core 0 / loop UI), dibaca+diambil snapshot di update() (dipanggil
// dari task DOOM sendiri di core 1). Sama kayak bool biasa yg dipakai
// bendera lintas-task di tempat lain di file ini (mis. gameModeActive) --
// cukup aman utk 8 bool independen spt ini, tidak butuh mutex.
// -----------------------------------------------------------------
extern volatile uint8_t rcPadMask; // gamepad_renphone.ino: bit i = DBTN_i (UP,DOWN,LEFT,RIGHT,FIRE,USE,START,SELECT)
// Hook gamepad web lengkap (gamepad_renphone.ino) -> didaftarkan ke DoomGlue di doomTaskFunc().
uint32_t padExtKeys();      // 31 tombol EXTRA (strafe, run, senjata, F-keys, ...)
int32_t  padTakeMouseDX();  // geser-lihat (delta sejak panggilan lalu)
int      padTakeTyped();    // 1 karakter ketikan (0 = kosong)
#if RP_DOOM_LOCAL   // DOOM_LFX_ONLY_V1
void DoomGlue_SetHooks(uint32_t (*ext)(void), int32_t (*mouse)(void), int (*typed)(void)); // esp_doom_core/DoomGlue.cpp
void DoomGlue_SetBandHook(void (*fn)(uint16_t*, int, int, int, int)); // esp_doom_core/DoomGlue.cpp
bool DoomGlue_BandPathActive();
#endif
void doomOvlBuild(); void doomOvlFree(); void doomDrawOverlay();
uint32_t doomExtKeys();   // DOOM_LAYOUT_V2
#if RP_DOOM_LOCAL   // DOOM_LFX_ONLY_V1
extern volatile uint32_t DG_FrameCount, DG_DrawUsAccum; bool DG_VideoBufInternal(); bool DG_ColormapInternal();
#endif
void doomBandHook(uint16_t* buf, int px, int py, int w, int h);
class RenPhoneDoomInput : public IDoomInput {
public:
  volatile bool raw[DBTN_COUNT] = {false};
  volatile uint32_t latchUntil[DBTN_COUNT] = {0};   // DOOM_FIRE_LATCH_V1: tombol aksi tetap "ditekan" sampai waktu ini (millis)
  void begin() override { for(int i=0;i<DBTN_COUNT;i++){ raw[i]=false; cur[i]=false; prev[i]=false; latchUntil[i]=0; } }
  void update() override { uint8_t pad=rcPadMask; uint32_t now=millis(); for(int i=0;i<DBTN_COUNT;i++){ prev[i]=cur[i]; cur[i]=raw[i] || ((pad>>i)&1) || ((int32_t)(latchUntil[i]-now)>0); } }
  bool down(DoomButton b)     override { return cur[idx(b)]; }
  bool pressed(DoomButton b)  override { int i=idx(b); return cur[i] && !prev[i]; }
  bool released(DoomButton b) override { int i=idx(b); return !cur[i] && prev[i]; }
private:
  bool cur[DBTN_COUNT]={false}, prev[DBTN_COUNT]={false};
  static int idx(DoomButton b){
    switch(b){
      case DoomButton::Up: return DBTN_UP; case DoomButton::Down: return DBTN_DOWN;
      case DoomButton::Left: return DBTN_LEFT; case DoomButton::Right: return DBTN_RIGHT;
      case DoomButton::A: return DBTN_FIRE; case DoomButton::B: return DBTN_USE;
      case DoomButton::Start: return DBTN_START; default: return DBTN_SELECT;
    }
  }
};

#if RP_DOOM_LOCAL   // DOOM_LFX_ONLY_V1
static RenPhoneDoomDisplay doomDisplay;
#endif
#if RP_SD_SPI && RP_DOOM_LOCAL
// Function pointer (bukan fungsi) supaya tidak kena prototipe C++ otomatis Arduino. Didefinisikan di w_file_esp32.cpp.
extern "C" void (*DG_SdBusRelease)(void);
extern "C" void (*DG_SdBusAcquire)(void);
static void doomSdBusRel(void){ doomDisplay.busRelease(); }   // dipanggil w_file_esp32.cpp sebelum baca SD
static void doomSdBusAcq(void){ doomDisplay.busAcquire(); }   // ...dan sesudahnya
#endif
static RenPhoneDoomInput   doomInput;

// -----------------------------------------------------------------
// LIFECYCLE / TASK
// -----------------------------------------------------------------
static TaskHandle_t doomTaskHandle = nullptr;
// v104: stack task DOOM (12KB) dipindah ke PSRAM, pola sama persis kayak
// NES (lihat nes_app_renphone.ino) & geminiTask (phone.ino) yg sudah
// kebukti jalan di device asli -- gak nulis helper cross-file di sini
// krn urutan concat .ino Arduino antar tab gak dijamin (self-contained).
static StackType_t* doomTaskStack = nullptr;
static StaticTask_t* doomTaskTCB = nullptr;
static volatile bool doomPlaying = false;      // true selagi task DOOM pegang SPI langsung
static volatile bool doomStopRequested = false;
static Orientation doomPrevOrient;
static String doomErrorMsg = "";               // non-kosong -> drawDoom() tampilkan pesan ini, task TIDAK pernah start

// DOOM_RACE_FIX_V1: doomBusy = TRUE sejak SEBELUM task dibuat sampai task BENAR-BENAR selesai.
// doomPlaying baru true SETELAH DoomGlue_Begin() selesai, padahal di dalam Begin() core 1 sudah
// menggambar frame Doom -> tidak cukup utk melindungi `display` dari core 0.
static volatile bool doomBusy = false;
bool doomIsPlaying(){ return doomPlaying; }
bool doomIsBusy(){ return doomBusy; }

// DOOM_BACK_GUARD_V1 (decl): konfirmasi keluar ketuk-2x. 0 = tidak armed; selain itu = batas waktu (millis)
// sampai ketukan Back kedua dianggap konfirmasi. Dibaca juga oleh doomBandHook() (core 1) utk toast.
#define DOOM_BACK_CONFIRM_MS 2000
static volatile uint32_t doomBackArmUntil = 0;
static inline bool doomBackArmed(){
  uint32_t u = doomBackArmUntil;
  return u != 0 && (int32_t)(u - millis()) > 0;
}

// DOOM_MULTIWAD_V1: cari WAD otomatis di root SD (urutan = prioritas). Nama harus dikenal engine (d_iwad.c)
// atau isinya punya lump MAP01/E1M1.
static const char* const DOOM_WAD_CANDIDATES[] = {
  "/doom2.wad", "/doom1.wad", "/doom.wad", "/freedoom2.wad", "/freedoom1.wad", "/plutonia.wad", "/tnt.wad"
};
static const char* doomWadSel = nullptr;
static fs::FS* doomWadFs = nullptr;   // FFAT_UPLOAD_V1: filesystem tempat WAD ditemukan
// DOOM_WADPICK_V1: pilihan WAD dari layar daftar (hanya muncul kalau WAD > 1). doomForceFs: 0 = SD, 1 = FFat, 2 = Luckfox.
static const char* doomForceWad = nullptr;
static int  doomForceFs = -1;
static bool doomPickActive = false, doomPickGo = false;
// DOOM_WADCASE_V1: nama WAD tidak peka huruf besar/kecil (Doom1.WAD = doom1.wad).
// Root dibaca sekali, hasilnya nama ASLI di kartu (0 = SD, 1 = FFat, 2 = Luckfox), urut sesuai prioritas kandidat.
static char doomWadReal[3][7][24];
static void doomScanWads(fs::FS& fs, int where){
  memset(doomWadReal[where], 0, sizeof(doomWadReal[where]));
  File root = fs.open("/");
  if(!root) return;
  for(File f = root.openNextFile(); f; f = root.openNextFile()){
    if(f.isDirectory()) continue;
    const char* nm = f.name();
    const char* slash = strrchr(nm, '/');
    if(slash) nm = slash + 1;
    for(size_t i = 0; i < 7; i++)
      if(!strcasecmp(nm, DOOM_WAD_CANDIDATES[i] + 1)) snprintf(doomWadReal[where][i], sizeof(doomWadReal[where][i]), "/%s", nm);
  }
  root.close();
}
static const char* doomFindWad(){
  const size_t n = sizeof(DOOM_WAD_CANDIDATES)/sizeof(DOOM_WAD_CANDIDATES[0]);
  if(doomForceWad && doomForceFs == 0 && sdReady && SD_MMC.exists(doomForceWad)){ doomWadFs = &SD_MMC; return doomForceWad; }   // DOOM_WADPICK_V1
  if(doomForceWad && doomForceFs == 1 && ffatReady && FFat.exists(doomForceWad)){ doomWadFs = &FFat; return doomForceWad; }
  if(sdReady){   doomScanWads(SD_MMC, 0); for(size_t i=0;i<n;i++) if(doomWadReal[0][i][0]){ doomWadFs=&SD_MMC; return doomWadReal[0][i]; } }
  if(ffatReady){ doomScanWads(FFat, 1);   for(size_t i=0;i<n;i++) if(doomWadReal[1][i][0]){ doomWadFs=&FFat;   return doomWadReal[1][i]; } }
  return nullptr;
}

// ---- DOOM_WADPICK_V1 ----
// Layar pilih WAD. Hidup di SCR_DOOM selagi doomPickActive (task Doom belum start, jadi core 0 boleh menggambar).
#define DOOM_PICK_MAX 8
static const char* doomPickName[DOOM_PICK_MAX];
static uint8_t doomPickWhere[DOOM_PICK_MAX];   // 0 SD, 1 FFat, 2 Luckfox
static int doomPickN = 0, doomPickSel = 0;
static uint32_t doomPickSize[DOOM_PICK_MAX];   // DOOM_WADPICK_V2: ukuran file (byte), 0 = tak diketahui
static int  doomPickScroll = 0;              // DOOM_WADPICK_V2: offset scroll daftar (px)
static bool doomPickDown = false, doomPickMoved = false;
static int  doomPickDownX = 0, doomPickLastX = 0, doomPickDownIdx = 0;
#define DOOM_THUMB_W 64   // DOOM_WADPICK_V3: gambar kartu = TITLEPIC dari WAD itu sendiri, diperkecil 5x (320x200 -> 64x40)
#define DOOM_THUMB_H 40
static uint16_t* doomPickThumb[DOOM_PICK_MAX];       // RGB565 native, di PSRAM; nullptr = pakai lencana
static uint8_t   doomPickThumbState[DOOM_PICK_MAX];  // 0 belum dicoba, 1 berhasil, 2 gagal / tak ada
static void doomPickAdd(const char* nm, uint8_t where){ if(doomPickN < DOOM_PICK_MAX){ doomPickName[doomPickN] = nm; doomPickWhere[doomPickN] = where; doomPickN++; } }
// Daftar WAD di tempat yang AKAN dipakai doomEnter(): folder Luckfox bila Doom jalan di Luckfox (sama syaratnya dgn doomLfxEnter()),
// selain itu SD lalu FFat (nama yang sama di SD dan FFat = satu entri, SD menang, sama dgn doomFindWad()).
static int doomPickBuild(){
  doomPickN = 0;
  const size_t n = sizeof(DOOM_WAD_CANDIDATES)/sizeof(DOOM_WAD_CANDIDATES[0]);
  bool lfx = false;
#if RP_LFX_LINK
  lfx = sdReady && lfxAlive() && lfxSD.exists("/.update/play.ok");
  if(lfx){
    doomScanWads(lfxSD, 2);
    for(size_t i = 0; i < n; i++) if(doomWadReal[2][i][0]) doomPickAdd(doomWadReal[2][i], 2);
    if(doomPickN == 0) lfx = false;   // WAD tak ada di Luckfox -> jalur lokal, persis doomLfxEnter()
  }
#endif
#if RP_DOOM_LOCAL
  if(!lfx){
    if(sdReady)   doomScanWads(SD_MMC, 0);
    if(ffatReady) doomScanWads(FFat, 1);
    for(size_t i = 0; i < n; i++){
      if(sdReady && doomWadReal[0][i][0]) doomPickAdd(doomWadReal[0][i], 0);
      else if(ffatReady && doomWadReal[1][i][0]) doomPickAdd(doomWadReal[1][i], 1);
    }
  }
#endif
  return doomPickN;
}
// ---- DOOM_WADPICK_V2: tampilan kartu, scroll, info file, tombol Mulai ----
// DOOM_WADPICK_V4: di layar tinggi (>=300 px) kartu dan gambar diperbesar.
#define DOOM_PICK_SCALE  (SCR_H >= 300 ? 3 : 2)
#define DOOM_PICK_CARD_W (SCR_H >= 300 ? 208 : 170)   // DOOM_CAROUSEL_V1: kartu geser mendatar
#define DOOM_PICK_CARD_H (SCR_H >= 300 ? 196 : 140)
#define DOOM_PICK_PITCH  (DOOM_PICK_CARD_W + 12)
// Nama tampil, keterangan, dan huruf lencana per nama file WAD (nama file tetap yang dikenal engine).
static const char* doomPickInfo(const char* nm, const char** sub, const char** badge){
  if(!strcasecmp(nm, "/doom2.wad"))     { *sub = "Hell on Earth";   *badge = "II"; return "DOOM II"; }
  if(!strcasecmp(nm, "/doom1.wad"))     { *sub = "Shareware Ep.1";  *badge = "I";  return "DOOM"; }
  if(!strcasecmp(nm, "/doom.wad"))      { *sub = "Registered";      *badge = "I";  return "DOOM"; }
  if(!strcasecmp(nm, "/freedoom2.wad")) { *sub = "Fase 2 (open)";   *badge = "F2"; return "Freedoom 2"; }
  if(!strcasecmp(nm, "/freedoom1.wad")) { *sub = "Fase 1 (open)";   *badge = "F1"; return "Freedoom 1"; }
  if(!strcasecmp(nm, "/plutonia.wad"))  { *sub = "Final DOOM";      *badge = "P";  return "Plutonia"; }
  if(!strcasecmp(nm, "/tnt.wad"))       { *sub = "Final DOOM";      *badge = "T";  return "TNT Evilution"; }
  *sub = ""; *badge = "?"; return nm + 1;
}
static uint32_t doomPickSizeOf(const char* nm, uint8_t where){
  uint32_t sz = 0;
#if RP_LFX_LINK
  if(where == 2){ File f = lfxSD.open(nm, FILE_READ); if(f){ sz = (uint32_t)f.size(); f.close(); } return sz; }
#endif
#if RP_DOOM_LOCAL
  if(where == 0){ File f = SD_MMC.open(nm, FILE_READ); if(f){ sz = (uint32_t)f.size(); f.close(); } }
  else if(where == 1){ File f = FFat.open(nm, FILE_READ); if(f){ sz = (uint32_t)f.size(); f.close(); } }
#endif
  (void)nm; (void)where;
  return sz;
}
static void doomPickFmtSize(uint32_t sz, char* out, size_t cap){
  if(sz == 0){ out[0] = 0; return; }
  if(sz >= 1048576UL) snprintf(out, cap, "%lu.%lu MB", (unsigned long)(sz >> 20), (unsigned long)(((sz & 1048575UL) * 10) >> 20));
  else snprintf(out, cap, "%lu KB", (unsigned long)(sz >> 10));
}
// Tombol Mulai: sebaris dengan pil Kembali, di sisi kanan.
static void doomPickBtn(int& x, int& y, int& w, int& h){
  h = 34; y = SCR_H - h - 10; w = 126; x = SCR_W - 14 - w;
  if(!backHidden()){ int minX = backX() + BACK_W + 18; if(x < minX){ x = minX; w = SCR_W - 14 - x; } }
}
static void doomPickView(int& top, int& bot){
  top = 44;
  int bx, by, bw, bh; doomPickBtn(bx, by, bw, bh);
  bot = by - 8;
}
static int doomPickCardY(){
  int t, b; doomPickView(t, b);
  const int y = t + (b - t - DOOM_PICK_CARD_H) / 2;
  return y > t ? y : t;
}
static int doomPickCardX(int i){ return (SCR_W - DOOM_PICK_CARD_W) / 2 + i * DOOM_PICK_PITCH - doomPickScroll; }
// luncur halus ke kartu terpilih (dipanggil tiap frame selagi jari terangkat)
static void doomPickSnapTick(){
  static uint32_t last = 0;
  const int d = doomPickSel * DOOM_PICK_PITCH - doomPickScroll;
  if(d == 0 || millis() - last < 16) return;
  last = millis();
  int step = d / 4; if(step == 0) step = d > 0 ? 1 : -1;
  doomPickScroll += step; needRedrawNow();
}
// ---- DOOM_WADPICK_V3: gambar kartu dari WAD ----
// Setiap WAD punya lump TITLEPIC (layar judul 320x200, format patch Doom) + PLAYPAL (palet). Dibaca langsung dari WAD,
// diperkecil jadi 64x40, disimpan di PSRAM, dan di-cache di FFat (/doompic/<nama>.t) supaya buka berikutnya instan.
// Tak ada PSRAM / lump hilang / format tak cocok = kartu tetap pakai lencana huruf.
static inline uint32_t doomRd32(const uint8_t* p){ return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static inline uint32_t doomRd16(const uint8_t* p){ return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static fs::FS* doomPickFs(uint8_t where){
#if RP_LFX_LINK
  if(where == 2) return &lfxSD;
#endif
#if RP_DOOM_LOCAL
  if(where == 0) return &SD_MMC;
  if(where == 1) return &FFat;
#endif
  (void)where;
  return nullptr;
}
static void doomPickThumbFree(){
  for(int i = 0; i < DOOM_PICK_MAX; i++){
    if(doomPickThumb[i]){ free(doomPickThumb[i]); doomPickThumb[i] = nullptr; }
    doomPickThumbState[i] = 0;
  }
}
static bool doomPickThumbDecode(fs::FS* fsx, const char* nm, uint16_t* out){
  if(!fsx) return false;
  File f = fsx->open(nm, FILE_READ);
  if(!f) return false;
  uint8_t hd[12];
  if(f.read(hd, 12) != 12 || (memcmp(hd, "IWAD", 4) && memcmp(hd, "PWAD", 4))){ f.close(); return false; }
  const uint32_t nl = doomRd32(hd + 4), dofs = doomRd32(hd + 8);
  if(nl == 0 || nl > 20000){ f.close(); return false; }
  uint32_t tpOfs = 0, tpLen = 0, palOfs = 0;
  uint8_t dir[16 * 32];
  f.seek(dofs);
  for(uint32_t i = 0; i < nl && !(tpOfs && palOfs); i += 32){
    const uint32_t n = (nl - i) < 32 ? (nl - i) : 32;
    if(f.read(dir, n * 16) != n * 16) break;
    for(uint32_t k = 0; k < n; k++){
      const uint8_t* e = dir + k * 16;
      if(!tpOfs && !memcmp(e + 8, "TITLEPIC", 8)){ tpOfs = doomRd32(e); tpLen = doomRd32(e + 4); }
      else if(!palOfs && !memcmp(e + 8, "PLAYPAL\0", 8)){ palOfs = doomRd32(e); }
    }
  }
  if(!tpOfs || !palOfs || tpLen < 1288 || tpLen > 131072UL){ f.close(); return false; }
  uint8_t* m = (uint8_t*)heap_caps_malloc(tpLen + 768, MALLOC_CAP_SPIRAM);
  if(!m){ f.close(); return false; }
  bool ok = false;
  do {
    uint8_t* pal = m + tpLen;
    f.seek(palOfs);
    if(f.read(pal, 768) != 768) break;
    f.seek(tpOfs);
    size_t got = 0;
    while(got < tpLen){ size_t want = tpLen - got; if(want > 4096) want = 4096; size_t r = f.read(m + got, want); if(!r) break; got += r; }
    if(got != tpLen) break;
    if(doomRd16(m) != 320 || doomRd16(m + 2) != 200) break;   // hanya TITLEPIC format patch 320x200
    const uint8_t* end = m + tpLen;
    for(int tx = 0; tx < DOOM_THUMB_W; tx++){
      uint32_t acc[DOOM_THUMB_H * 3]; memset(acc, 0, sizeof acc);
      for(int sx = tx * 5; sx < tx * 5 + 5; sx++){
        const uint32_t co = doomRd32(m + 8 + sx * 4);
        if(co >= tpLen) goto bad;
        uint8_t col[200]; memset(col, 0, sizeof col);
        const uint8_t* q = m + co;
        while(q + 3 <= end){
          const uint8_t td = *q++;
          if(td == 255) break;
          const uint8_t len = *q++; q++;                 // byte pengisi
          if(q + len + 1 > end) break;
          for(int j = 0; j < len; j++){ const int row = td + j; if(row < 200) col[row] = q[j]; }
          q += len + 1;                                  // data + byte pengisi
        }
        for(int ty = 0; ty < DOOM_THUMB_H; ty++) for(int k = 0; k < 5; k++){
          const uint8_t* c = pal + col[ty * 5 + k] * 3;
          acc[ty * 3] += c[0]; acc[ty * 3 + 1] += c[1]; acc[ty * 3 + 2] += c[2];
        }
      }
      for(int ty = 0; ty < DOOM_THUMB_H; ty++){
        const uint32_t r = acc[ty * 3] / 25, g = acc[ty * 3 + 1] / 25, b = acc[ty * 3 + 2] / 25;
        out[ty * DOOM_THUMB_W + tx] = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
      }
    }
    ok = true;
    bad: ;
  } while(0);
  free(m); f.close();
  return ok;
}
// Satu WAD per panggilan (dipanggil tiap frame dari doomPickTouch): cache FFat dulu, baru baca WAD.
static void doomPickThumbTick(){
  for(int i = 0; i < doomPickN; i++){
    if(doomPickThumbState[i] != 0) continue;
    doomPickThumbState[i] = 2;
    const size_t bytes = (size_t)DOOM_THUMB_W * DOOM_THUMB_H * 2;
    uint16_t* t = (uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
    if(!t){ needRedrawNow(); return; }
    bool ok = false;
    const uint8_t where = doomPickWhere[i];
    const uint32_t wsz = doomPickSize[i];
    char cp[48]; snprintf(cp, sizeof cp, "/doompic/%s.t", doomPickName[i] + 1);
    const bool useCache = ffatReady && wsz && where != 1;
    if(useCache){
      File c = FFat.open(cp, FILE_READ);
      if(c && c.size() == 8 + bytes){
        uint8_t h[8];
        if(c.read(h, 8) == 8 && h[0] == 'D' && h[1] == 'T' && h[2] == 1 && doomRd32(h + 4) == wsz)
          ok = (c.read((uint8_t*)t, bytes) == bytes);
      }
      if(c) c.close();
    }
    if(!ok){
      ok = doomPickThumbDecode(doomPickFs(where), doomPickName[i], t);
      if(ok && useCache){
        FFat.mkdir("/doompic");
        File w = FFat.open(cp, FILE_WRITE);
        if(w){
          uint8_t h[8] = { 'D', 'T', 1, 0, (uint8_t)wsz, (uint8_t)(wsz >> 8), (uint8_t)(wsz >> 16), (uint8_t)(wsz >> 24) };
          w.write(h, 8); w.write((const uint8_t*)t, bytes); w.close();
        }
      }
    }
    if(ok){ doomPickThumb[i] = t; doomPickThumbState[i] = 1; } else free(t);
    needRedrawNow();
    return;
  }
}
static void doomPickLoadLast(){
  doomPickSel = 0; doomPickScroll = 0; doomPickDown = false; doomPickMoved = false;
  doomPickThumbFree();
  Preferences pr;
  if(pr.begin("doompick", true)){
    String last = pr.getString("last", "");
    pr.end();
    if(last.length()) for(int i = 0; i < doomPickN; i++) if(last == doomPickName[i]){ doomPickSel = i; break; }
  }
  for(int i = 0; i < doomPickN; i++) doomPickSize[i] = doomPickSizeOf(doomPickName[i], doomPickWhere[i]);   // hanya saat daftar tampil (jalur 0/1 WAD tak tersentuh)
  doomPickScroll = doomPickSel * DOOM_PICK_PITCH;
}
static void doomPickText(LGFX_Sprite& s, const char* str, int x, int y, const lgfx::IFont* f, uint16_t col, lgfx::textdatum_t datum){
  s.setFont(emjF(f)); s.setTextSize(1); s.setTextColor(col); s.setTextDatum(datum);
  s.drawString(str, x, y);
  s.setTextDatum(lgfx::textdatum_t::top_left); s.setFont(emjF(&lgfx::fonts::Font0));
}
static void doomPickDraw(LGFX_Sprite& s){
  s.fillSprite(T().bg);   // latar polos: gradasi RGB565 tampak belang
  int vt, vb; doomPickView(vt, vb);
  const auto mid = lgfx::textdatum_t::middle_center;
  // --- kartu geser ---
  const int cw = DOOM_PICK_CARD_W, h = DOOM_PICK_CARD_H, y = doomPickCardY(), k = DOOM_PICK_SCALE;
  const bool big = k == 3;
  for(int i = 0; i < doomPickN; i++){
    const int x = doomPickCardX(i), cx = x + cw / 2;
    if(x + cw < 0 || x > SCR_W) continue;
    const bool sel = (i == doomPickSel);
    if(sel){ nyxAaRR(s, x, y, cw, h, 16, T().accent); nyxAaRR(s, x + 2, y + 2, cw - 4, h - 4, 14, T().surface2); }
    else nyxAaRR(s, x, y, cw, h, 16, T().surface);
    const char *sub, *badge; const char* title = doomPickInfo(doomPickName[i], &sub, &badge);
    const int iw = DOOM_THUMB_W * k, ih = DOOM_THUMB_H * k, ix = x + (cw - iw) / 2, iy = y + 8;
    if(doomPickThumb[i]){
      for(int ty = 0; ty < DOOM_THUMB_H; ty++)
        for(int tx = 0; tx < DOOM_THUMB_W; tx++)
          s.fillRect(ix + tx * k, iy + ty * k, k, k, (uint16_t)doomPickThumb[i][ty * DOOM_THUMB_W + tx]);
    } else {
      nyxAaRR(s, ix, iy, iw, ih, 8, T().bg);
      doomPickText(s, badge, cx, iy + ih / 2, &lgfx::fonts::FreeSansBold18pt7b, T().accent, mid);
    }
    doomPickText(s, title, cx, y + (big ? 146 : 100), &lgfx::fonts::FreeSansBold9pt7b, T().text, mid);
    const char* tag = doomPickWhere[i] == 0 ? "SD" : doomPickWhere[i] == 1 ? "FFat" : "Luckfox";
    char sz[16]; doomPickFmtSize(doomPickSize[i], sz, sizeof sz);
    char info[28]; if(sz[0]) snprintf(info, sizeof info, "%s, %s", sz, tag); else snprintf(info, sizeof info, "%s", tag);
    if(big) doomPickText(s, sub, cx, y + 167, &lgfx::fonts::FreeSans9pt7b, T().subtext, mid);
    else    doomPickText(s, sub, cx, y + 116, &lgfx::fonts::Font0, T().subtext, mid);
    doomPickText(s, info, cx, y + (big ? 185 : 130), &lgfx::fonts::Font0, T().subtext, mid);
  }
  // --- header ---
  doomPickText(s, RPTR("Pilih WAD"), 14, 22, &lgfx::fonts::FreeSansBold12pt7b, T().text, lgfx::textdatum_t::middle_left);
  char cnt[16]; snprintf(cnt, sizeof cnt, "%d / %d", doomPickSel + 1, doomPickN);
  nyxAaRR(s, SCR_W - 70, 10, 58, 24, 12, T().surface);
  doomPickText(s, cnt, SCR_W - 41, 22, &lgfx::fonts::Font0, T().subtext, mid);
  // --- titik halaman (yang aktif memanjang) ---
  for(int i = 0, dx = SCR_W / 2 - (doomPickN * 12 + 10) / 2; i < doomPickN && doomPickN > 1; i++){
    const int w = i == doomPickSel ? 16 : 6;
    nyxAaRR(s, dx, vb, w, 6, 3, i == doomPickSel ? T().accent : T().surface2);
    dx += w + 6;
  }
  // --- tombol Mulai ---
  int bx, by, bw2, bh; doomPickBtn(bx, by, bw2, bh);
  nyxAaRR(s, bx, by, bw2, bh, bh / 2, T().accent);
  s.fillTriangle(bx + bw2 / 2 - 32, by + bh / 2 - 6, bx + bw2 / 2 - 32, by + bh / 2 + 6, bx + bw2 / 2 - 22, by + bh / 2, T().bg);
  doomPickText(s, RPTR("Mulai"), bx + bw2 / 2 + 8, by + bh / 2, &lgfx::fonts::FreeSansBold9pt7b, T().bg, mid);
  drawBack(s);
}
static void doomPickChoose(int i){
  if(i < 0 || i >= doomPickN) return;
  { Preferences pr; if(pr.begin("doompick", false)){ pr.putString("last", doomPickName[i]); pr.end(); } }
  doomForceWad = doomPickName[i]; doomForceFs = doomPickWhere[i];
  doomPickThumbFree();   // lepas PSRAM sebelum Doom minta memori
  doomPickActive = false; doomPickGo = true;   // doomEnter() jangan hapus pilihan ini & jangan tampilkan daftar lagi
  doomEnter();
  needRedrawNow();
}
// Dipanggil TERUS tiap frame (juga saat jari terangkat), sama seperti jalur SCR_DOOM lain.
// Geser = pindah kartu; ketuk kartu samping = pilih; tombol Mulai = main.
static void doomPickTouch(int x, int y, bool held, bool isNew){
  if(!held && !isNew && !doomPickDown){ doomPickThumbTick(); doomPickSnapTick(); }
  if(isNew){
    int bx, by, bw, bh; doomPickBtn(bx, by, bw, bh);
    if(x >= bx && x <= bx + bw && y >= by && y <= by + bh){ doomPickChoose(doomPickSel); return; }
    if(isBack(x, y)){ navBack(); return; }       // doomExit() mereset layar pilih
    const int cy = doomPickCardY();
    if(y >= cy && y < cy + DOOM_PICK_CARD_H){ doomPickDown = true; doomPickMoved = false; doomPickDownX = x; doomPickLastX = x; doomPickDownIdx = doomPickSel; }
    return;
  }
  if(!doomPickDown) return;
  const int maxS = (doomPickN - 1) * DOOM_PICK_PITCH;
  if(held){
    if(!doomPickMoved && abs(x - doomPickDownX) > 8) doomPickMoved = true;
    if(doomPickMoved){
      doomPickScroll = constrain(doomPickScroll - (x - doomPickLastX), 0, maxS > 0 ? maxS : 0); doomPickLastX = x;
      doomPickSel = (doomPickScroll + DOOM_PICK_PITCH / 2) / DOOM_PICK_PITCH;
      needRedrawNow();
    }
    return;
  }
  doomPickDown = false;                           // jari diangkat
  if(doomPickMoved){
    const int dx = doomPickLastX - doomPickDownX;
    if(doomPickSel == doomPickDownIdx && abs(dx) > 30) doomPickSel += dx < 0 ? 1 : -1;   // geser pendek tetap pindah 1 kartu
  } else {
    for(int i = 0; i < doomPickN; i++){
      const int l = doomPickCardX(i);
      if(doomPickDownX >= l && doomPickDownX < l + DOOM_PICK_CARD_W){ doomPickSel = i; break; }
    }
  }
  doomPickSel = constrain(doomPickSel, 0, doomPickN > 0 ? doomPickN - 1 : 0);
  needRedrawNow();
}
// ---- /DOOM_WADPICK_V1 ----

extern volatile uint32_t padFrames; // gamepad_renphone.ino
#if RP_DOOM_LOCAL   // DOOM_LFX_ONLY_V1: task engine lokal (DoomGlue) -- tidak dibangun di Accretion v3
// DOOM_FFAT_PRELOAD_V1: lihat esp_doom_core/w_file_esp32.cpp
extern "C" int  DG_WadPreload(fs::FS* fs, const char* path);
extern "C" void DG_WadPreloadFree(void);
static void doomTaskFunc(void* arg){
  DG_FS = doomWadFs ? doomWadFs : &SD_MMC;   // FFAT_UPLOAD_V1
  DG_Display = &doomDisplay;
  DG_Input   = &doomInput;
#if RP_DOOM_AUDIO
  DG_PCM     = &doomPcmOut;   // DOOM_AUDIO_V1: harus terisi sebelum DoomGlue_Begin() (I_InitSound)
#endif
  DoomGlue_SetHooks(doomExtKeys, padTakeMouseDX, padTakeTyped);   // DOOM_LAYOUT_V2: padExtKeys (web) + tombol sentuh
  DoomGlue_SetBandHook(doomBandHook);
  doomOvlBuild();
  doomInput.begin();

  DoomGlue_Begin(doomWadSel ? doomWadSel : DOOM_WAD_PATH);   // DOOM_MULTIWAD_V1
  Serial.printf("[doom] Begin selesai | PSRAM bebas=%u internal=%u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL)); // DOOM_NOMAP_DEBUG_V1
  doomPlaying = true;
  uint32_t stT0 = millis(), stFrames0 = 0, stDraw0 = 0, stTickUs = 0, stTicks = 0;
  int ovlStatic = 3;   // tombol di strip hitam atas/bawah digambar sekali (frame tidak menyentuh strip itu)

  while(!doomStopRequested){
    uint32_t tk0 = micros();
    static uint8_t dbgTk = 0;   // DOOM_NOMAP_DEBUG_V1: 3 tick pertama dicatat (kelihatan macet di mana)
    if(dbgTk < 3) Serial.printf("[doom] tick %u mulai\n", (unsigned)dbgTk);
    DoomGlue_Tick();
    if(dbgTk < 3){ Serial.printf("[doom] tick %u selesai (%lu us)\n", (unsigned)dbgTk, (unsigned long)(micros() - tk0)); dbgTk++; }
    stTickUs += micros() - tk0; stTicks++;
#if DOOM_STATS
    if(millis() - stT0 >= 1000){
      uint32_t dt = millis() - stT0;
      uint32_t fr = DG_FrameCount - stFrames0;
      uint32_t dus = DG_DrawUsAccum - stDraw0;
      uint32_t fps10 = dt ? (fr * 10000UL) / dt : 0;
      uint32_t drawMs = fr ? (dus / fr) / 1000 : 0;
      uint32_t tickMs = stTicks ? (stTickUs / stTicks) / 1000 : 0;
      char l1[48], l2[48];
      snprintf(l1, sizeof(l1), RPTR("fps %u.%u  tick %ums  kirim %ums"), (unsigned)(fps10/10), (unsigned)(fps10%10), (unsigned)tickMs, (unsigned)drawMs);
      snprintf(l2, sizeof(l2), "VB:%c CM:%c BAND:%c int %uK maks %uK",
               DG_VideoBufInternal()?'I':'P', DG_ColormapInternal()?'I':'P', DoomGlue_BandPathActive()?'Y':'N',
               (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)/1024), (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)/1024));
      Serial.printf("[doom] %s | %s\n", l1, l2);
      display.waitDMA();
      display.startWrite();
      char h0[16];   // DOOM_FPS_ONLY_V1
      snprintf(h0, sizeof(h0), "fps %u.%u", (unsigned)(fps10/10), (unsigned)(fps10%10));
      display.fillRect(0, 0, 60, 10, TFT_BLACK);
      display.setTextSize(1); display.setTextColor(TFT_YELLOW);
      display.setCursor(2, 1); display.print(h0);
      display.endWrite();
      stT0 = millis(); stFrames0 = DG_FrameCount; stDraw0 = DG_DrawUsAccum; stTickUs = 0; stTicks = 0;
    }
#endif
    // jalur cepat: tombol sudah ditempel ke tiap pita oleh doomBandHook(); jalur lama: gambar langsung
    if(ovlStatic > 0){ ovlStatic--; doomDrawOverlay(); }
    else if(!DoomGlue_BandPathActive()) doomDrawOverlay();
    padFrames++;       // HUD HW monitor di halaman /pad (gamepad_renphone.ino)
    vTaskDelay(1); // kasih jatah idle task FreeRTOS (WiFi/BT/WDT), sama alasannya dgn delay(1) di loop() utama
  }

  DoomGlue_Shutdown();
  DG_WadPreloadFree();   // DOOM_FFAT_PRELOAD_V1
  doomDisplay.close();
  doomOvlFree();
  doomPlaying = false;
  doomTaskHandle = nullptr;
  doomBusy = false;   // DOOM_RACE_FIX_V1: display boleh dipakai core 0 lagi
  vTaskDelete(nullptr);
}

#endif   // RP_DOOM_LOCAL (doomTaskFunc)

// DOOM_MELT_V1: efek melt ala Doom asli. Dipanggil dari doomEnter() SEBELUM task dibuat
// (core 0 masih boleh menyentuh display). Gagal alokasi -> lewati animasi, tampil "Memuat..." biasa.
static void doomMeltIntro(){
  const int W = SCR_W, H = SCR_H, CW = 4;
  const int N = (W + CW - 1) / CW;
  LGFX_Sprite src(&display);
  src.setPsram(true);
  src.setColorDepth(16);
  int16_t* ys = (int16_t*)heap_caps_malloc(N * sizeof(int16_t), MALLOC_CAP_8BIT);
  if(!ys || !src.createSprite(W, H)){
    if(ys) heap_caps_free(ys);
    drawDoom(canvas); push();
    return;
  }
  // splash yang akan meleleh: gradasi merah -> gelap + tulisan DOOM
  for(int y = 0; y < H; y++){
    int r = 40 + (170 * (H - y)) / H;
    src.drawFastHLine(0, y, W, (uint16_t)((r >> 3) << 11));
  }
  src.setFont(&lgfx::fonts::Font0);
  src.setTextWrap(false);
  const int ts = (W >= 400) ? 10 : 7;
  src.setTextSize(ts);
  const int tx = (W - 4 * 6 * ts) / 2, ty = (H - 8 * ts) / 2 - 10;
  src.setTextColor(0x2000); src.setCursor(tx + ts / 2 + 2, ty + ts / 2 + 2); src.print("DOOM");
  src.setTextColor(0xFD20); src.setCursor(tx, ty);                          src.print("DOOM");

  // offset awal tiap kolom acak seperti wipe Doom (naik-turun max 1 per kolom)
  ys[0] = -(int)(esp_random() % 8);
  for(int i = 1; i < N; i++){
    int v = ys[i - 1] + (int)(esp_random() % 3) - 1;
    if(v > 0) v = 0;
    if(v < -8) v = -8;
    ys[i] = (int16_t)v;
  }
  const int step = max(8, H / 14);

  drawDoom(canvas);                       // latar yang terungkap = layar "Memuat..."
  src.pushSprite(&canvas, 0, 0); push();
  delay(220);                             // tahan splash sebentar sebelum meleleh

  for(int f = 0; f < 80; f++){
    bool alive = false;
    for(int i = 0; i < N; i++){
      if(ys[i] < 0){ ys[i]++; alive = true; }
      else if(ys[i] < H){ ys[i] += step; if(ys[i] > H) ys[i] = H; alive = true; }
    }
    drawDoom(canvas);
    for(int i = 0; i < N; i++){
      int y = ys[i];
      if(y >= H) continue;
      if(y < 0) y = 0;
      canvas.setClipRect(i * CW, 0, CW, H);
      src.pushSprite(&canvas, 0, y);
    }
    canvas.clearClipRect();
    push();
    if(!alive) break;
  }
  heap_caps_free(ys);
  src.deleteSprite();
  drawDoom(canvas); push();
}

// DOOM_PSRAM_CLEAN_V1: lepas cache PSRAM yg aman dibuang supaya blok kontigu terbesar membesar lagi.
//   level 1 = cache Home + preview App Switcher (kecil2 tapi tersebar -> memecah blok besar)
//   level 2 = level 1 + buffer gambar NASA di RAM (app NASA memuat ulang kalau dibuka lagi)
static void doomPsramClean(int level){
  homeCacheFree();
  hpFreeImages();   // HOME-FIX: 3 gambar halaman pager (~900 KB) tadinya tidak ikut dilepas -> blok kontigu < 6 MB
#ifdef SW_THUMB_SLOTS
  for(int i=0;i<SW_THUMB_SLOTS;i++) swThumbFree(i);
#endif
  if(level >= 2) nasaFreeRamImgBuf();
}

#if RP_LFX_LINK
static bool doomLfxEnter();   // LFX_DOOM_V1, didefinisikan di bawah (dekat drawDoom)
#endif
void doomEnter(){
  doomErrorMsg = "";
  if(!doomPickGo){ doomForceWad = nullptr; doomForceFs = -1; }   // DOOM_WADPICK_V1: dibuka baru = pilih ulang
  doomPickGo = false; doomPickActive = false;
#if RP_SD_SPI && RP_DOOM_LOCAL
  DG_SdBusRelease = doomSdBusRel; DG_SdBusAcquire = doomSdBusAcq;   // AETHER_SD_FIX_V1
#endif
  homeCacheFree();   // DOOM_FREECACHE_V1: lepas cache scroll Home (PSRAM) sebelum cek blok kontigu
  hpFreeImages();    // HOME-FIX: gambar halaman pager juga

  if(doomBusy || doomTaskHandle != nullptr){ // DOOM_RACE_FIX_V1: jangan bikin task ke-2
    doomErrorMsg = RPTR("DOOM sebelumnya masih menutup.\nTunggu sebentar lalu buka lagi.");
    return;
  }
  if(!emuSys && !doomForceWad && doomPickBuild() >= 2){   // DOOM_WADPICK_V1: lebih dari satu WAD -> pilih dulu
    doomPrevOrient = currentOrient;   // doomExit() dari layar pilih tidak boleh memutar ke orientasi basi
    doomPickLoadLast();
    doomPickActive = true; needRedrawNow(); return;
  }
#if RP_LFX_LINK
  if(emuSys){ if(!doomLfxEnter()) doomErrorMsg = RPTR("Luckfox tidak menjawab."); return; }   // EMU_LFX_V1
  if(doomLfxEnter()) return;   // LFX_DOOM_V1: Luckfox siap -> DOOM jalan di Luckfox, HP cuma layar
#endif
#if RP_DOOM_LOCAL   // DOOM_LFX_ONLY_V1: dari sini sampai #else = jalur engine lokal (ESP32)
  if(!sdReady && !ffatReady){   // FFAT_UPLOAD_V1
    doomErrorMsg = RPTR("Kartu SD tidak terpasang\ndan FFat tidak tersedia.\nDOOM butuh WAD.");
    return;
  }
  doomWadSel = doomFindWad();   // DOOM_MULTIWAD_V1
  if(!doomWadSel){
    doomErrorMsg = String(RPTR("WAD tidak ditemukan di SD/FFat.\nTaruh di root: doom2.wad, doom1.wad,\nfreedoom2.wad, plutonia.wad atau tnt.wad\n(nama persis; FFat via web upload)."));
    return;
  }
  // Lib ESP-DOOM butuh blok PSRAM kontigu besar (zona internal DOOM,
  // dokumentasi library: ~6MB). Dicek DULU drpd biarin alokasi di
  // dalam doomgeneric gagal diam-diam / crash ambigu di tengah task.
  size_t freeBlock = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  // DOOM_PSRAM_CLEAN_V1: bersihkan bertahap, cek ulang tiap langkah (langkah 2 hanya kalau langkah 1 belum cukup)
  const size_t doomNeedBlk = (size_t)4*1024*1024 + 512*1024;  // DOOM_GATE_FIX_V1: MIN_RAM engine 4MiB + reserve; zone turun otomatis 6->5->4 (i_system.c)
  const size_t doomBlk0 = freeBlock;
  const size_t doomNasaKB = nasaRamImgLen/1024;
  int doomCleanLv = 0;
  if(freeBlock < doomNeedBlk){ doomPsramClean(1); doomCleanLv = 1; freeBlock = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM); }
  if(freeBlock < doomNeedBlk){ doomPsramClean(2); doomCleanLv = 2; freeBlock = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM); }
  Serial.printf("[doom] PSRAM kontigu: %uKB -> %uKB (bersih lv%d) | total bebas %uKB | butuh %uKB | gambar NASA %uKB\n",
                (unsigned)(doomBlk0/1024), (unsigned)(freeBlock/1024), doomCleanLv,
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)/1024), (unsigned)(doomNeedBlk/1024), (unsigned)doomNasaKB);
  // DOOM_ZONE_DIAG_V1: zone penuh = 6 MiB + cadangan 256 KB. Kalau blok lebih kecil, engine memilih zone 5/4 MiB
  // (level besar bisa Z_Malloc failed -> reboot). Cetak peta blok PSRAM sekali supaya kelihatan siapa yg memecah PSRAM.
  if(freeBlock < (size_t)6*1024*1024 + 256*1024){
    Serial.printf("[doom] PERINGATAN: blok kontigu %uKB < %uKB (6MiB+cadangan) -> zone akan dikecilkan\n",
                  (unsigned)(freeBlock/1024), (unsigned)((6*1024*1024 + 256*1024)/1024));
    // DOOM_ZONE_DIAG_V2: heap_caps_dump() DIHAPUS -- mencetak ribuan blok sambil memegang lock heap -> Interrupt WDT (reboot).
    // Ganti ringkasan satu baris yg aman.
    multi_heap_info_t hi; heap_caps_get_info(&hi, MALLOC_CAP_SPIRAM);
    Serial.printf("[doom] PSRAM: bebas=%uKB blokTerbesar=%uKB blokTerpakai=%u blokBebas=%u\n",
                  (unsigned)(hi.total_free_bytes/1024), (unsigned)(hi.largest_free_block/1024),
                  (unsigned)hi.allocated_blocks, (unsigned)hi.free_blocks);
  }
  if(freeBlock < doomNeedBlk){
    doomErrorMsg = RPTR("PSRAM kontigu tidak cukup utk DOOM\n(butuh ~4.5MB, tersedia ") + String(freeBlock/1024) +
                   "KB;\nsebelum dibersihkan " + String(doomBlk0/1024) + "KB, total bebas " +
                   String(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)/1024) + "KB).\nTutup app lain / restart device.";
    return;
  }

  // DOOM_FFAT_PRELOAD_V1: task DOOM ber-stack PSRAM -> akses FFat (flash internal) dari situ
  // memicu assert esp_task_stack_is_sane_cache_disabled() & reboot. WAD dari FFat dimuat UTUH ke
  // PSRAM di sini (task pemanggil ber-stack internal = aman), lalu engine baca dari memori.
  // WAD dari SD tidak perlu (SDMMC tidak mematikan cache).
  if(doomWadFs != (fs::FS*)&SD_MMC){
    if(!DG_WadPreload(doomWadFs, doomWadSel)){
      doomErrorMsg = RPTR("WAD di FFat gagal dimuat ke PSRAM\n(PSRAM kurang / WAD terlalu besar).\nPakai kartu SD utk WAD besar.");
      return;
    }
  }

  // DOOM dipaksa LANDSCAPE (lihat catatan di hw_conf.h) -- orientasi lama
  // disimpan & dikembalikan pas doomExit().
  doomPrevOrient = currentOrient;
  if(currentOrient != ORIENT_LANDSCAPE) applyOrientation(ORIENT_LANDSCAPE, false);

  // v104: DOOM gambar LANGSUNG ke `display` (bukan lewat `canvas` spt app
  // lain -- lihat doomDrawOverlay() & DoomGlue), jadi paling kerasa kalau
  // SPI Overclock (Settings) lagi disetel tinggi -- gejalanya persis yg
  // dilaporkan: kadang crash / warna keinvert sendiri di tengah main.
  // Fix: paksa turun ke index 0 (60MHz, paling aman/terbukti) SELAMA
  // Doom jalan, lalu balikin ke pilihan user di doomExit(). AMAN dipanggil
  // di sini (runtime, bukan cuma pas boot) krn momennya pas TIDAK ADA
  // transaksi SPI yg lagi jalan -- task Doom belum dibuat sama sekali di
  // titik ini. spiOcIdx (pilihan user) TIDAK diubah/ditimpa, cuma dipakai
  // sbg patokan buat balikin nanti -- jadi pilihan di Settings tetap apa
  // adanya, cuma "dipinjam turun sementara" khusus selagi di app Doom.
  if(spiOcIdx != 0) display.setSpiFreqMHz(SPI_OC_OPTIONS[0]);

  // DOOM_MELT_V1: boost CPU sama spt enterGameMode(), tapi TANPA ring booster -> diganti efek melt.
  if(!gameModeActive){ gameModeActive = true; setCpuFrequencyMhz(CPU_MHZ_GAME); }
  doomMeltIntro();

  doomStopRequested = false;
  doomBackArmUntil = 0;   // DOOM_BACK_GUARD_V1
  // DOOM_RACE_FIX_V1: gambar "Memuat..." SEKALI dari core 0 (task belum ada -> aman), lalu
  // serahkan display ke core 1. Mulai titik ini core 0 DILARANG menyentuh display
  // (loop() + push() di phone.ino cek doomIsBusy()).
  drawDoom(canvas); push();
  doomBusy = true;
  const uint32_t DOOM_STACK_SZ = 32768;
  BaseType_t res;
  if(!doomTaskStack){
    doomTaskStack = (StackType_t*)heap_caps_aligned_alloc(16, DOOM_STACK_SZ, MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  }
  if(doomTaskStack){
    doomTaskHandle = rpCreateStaticPinned(doomTaskFunc, "doomTask", DOOM_STACK_SZ, NULL, 1, doomTaskStack, &doomTaskTCB, 1);
    res = doomTaskHandle ? pdPASS : pdFAIL;
  } else {
    // PSRAM gagal dialokasi -- fallback ke stack internal drpd gagal total.
    res = xTaskCreatePinnedToCore(doomTaskFunc, "doomTask", DOOM_STACK_SZ, NULL, 1, &doomTaskHandle, 1);
  }
  if(res != pdPASS){
    doomBusy = false;   // DOOM_RACE_FIX_V1
    DG_WadPreloadFree();   // DOOM_FFAT_PRELOAD_V1
    doomErrorMsg = RPTR("Gagal membuat task DOOM (RAM internal habis).");
    if(spiOcIdx != 0) display.setSpiFreqMHz(SPI_OC_OPTIONS[spiOcIdx]); // v104: gagal start -> balikin SPI, jangan nyangkut di 60MHz
    exitGameMode();
    if(currentOrient != doomPrevOrient) applyOrientation(doomPrevOrient, false);
  }
#else   // DOOM_LFX_ONLY_V1: Luckfox tidak siap (mati / updater lama / program doom belum ada / WAD tidak ada)
  doomErrorMsg = RPTR("DOOM berjalan di Luckfox.\nPastikan Luckfox menyala, updater &\nprogram doom terpasang, dan WAD\n(doom1.wad dst) ada di folder SD Luckfox.");
#endif
}

void doomExit(){
  doomPickActive = false; doomPickGo = false; doomForceWad = nullptr; doomForceFs = -1;   // DOOM_WADPICK_V1
  doomPickThumbFree();   // DOOM_WADPICK_V3
  if(doomTaskHandle != nullptr){
    doomStopRequested = true;
    // Tunggu task beneran selesai (DoomGlue_Shutdown terpanggil) sblm
    // lanjut -- max ~2 detik, cukup longgar drpd nge-block selamanya
    // kalau ada yg aneh di dalam doomgeneric.
    uint32_t waitStart = millis();
    // DOOM_RACE_FIX_V1: tunggu doomBusy (termasuk fase Begin/"Memuat..."), bukan doomPlaying.
    while(doomBusy && millis()-waitStart < 12000) delay(10);
    if(doomBusy) Serial.println("[doom] PERINGATAN: task belum selesai setelah 12 dtk");
    else delay(30);   // kasih idle task waktu bersihin TCB statis sebelum doomEnter berikutnya
  }
  // v104: balikin SPI ke pilihan user di Settings -- aman di sini krn
  // loop di atas udah mastiin task Doom (yg gambar langsung ke `display`)
  // beneran berhenti dulu, jd gak ada transaksi SPI yg lagi jalan.
  if(spiOcIdx != 0) display.setSpiFreqMHz(SPI_OC_OPTIONS[spiOcIdx]);
  exitGameMode();
  if(currentOrient != doomPrevOrient) applyOrientation(doomPrevOrient, true);
#if RP_LFX_LINK
  emuSys = 0;   // EMU_LFX_V1
#endif
  needRedrawNow();
}

// -----------------------------------------------------------------
// OVERLAY tombol virtual -- digambar LANGSUNG ke `display` (bukan ke
// canvas -- canvas sama sekali tidak disentuh selagi doomPlaying, lihat
// guard di loop() phone.ino), dipanggil tiap kali sesudah DoomGlue_Tick()
// menggambar 1 frame, pola sama persis dgn nesOverlay_afterFrame().
// -----------------------------------------------------------------
static int doomFireCx(){ return SCR_W-30; }
static int doomFireCy(){ return SCR_H-34; }
static int doomUseCx(){  return SCR_W-30; }
static int doomUseCy(){  return SCR_H-84; }
static int doomOkCx(){   return SCR_W-30; }
static int doomOkCy(){   return SCR_H-124; }
static int doomPauseX(){ return SCR_W-30; }
static int doomPauseY(){ return 24; }

// DOOM_LAYOUT_V2: pad lebar. Hanya aktif kalau panel >= 440x300 (ST7796 480x320: margin kiri/kanan 80 px hitam).
static inline bool doomWide(){ return SCR_W >= 440 && SCR_H >= 300; }
#define DOOM_STICK_R 34
static int doomStickCx(){ return 40; }
static int doomStickCy(){ return 186; }
static int doomWpPrevCx(){ return SCR_W-58; }
static int doomWpNextCx(){ return SCR_W-22; }
static int doomWpCy(){ return 72; }
static int doomRunCx(){ return SCR_W-30; }
static int doomRunCy(){ return 128; }
static int doomMapCx(){ return 40; }
static int doomMapCy(){ return 92; }
// DOOM_LFX_RB_TOGGLE_V1: tombol kecil "R/B" di margin kiri (hanya mode Luckfox) untuk menukar merah<->biru tanpa rebuild.
// Pilihan disimpan di NVS "ui"/"doomrb" saat DOOM ditutup. Nilai awal (belum pernah diubah) = DOOM_LFX_SWAP_RB.
static volatile bool doomLfxMode = false;
static volatile bool doomLfxSwapRB = true;
static volatile bool doomRbDirty = false;
// GAME_SIZE_V1: ukuran gambar game. true = 320 px lebar (mengisi ruang di antara tombol), false = 1:1 seperti dulu.
static volatile bool gameBig = true, gameResize = false;
static int doomRbCx(){ return 40; }
static int doomRbCy(){ return 132; }
// DOOM_QSAVE_V1: tombol simpan cepat (QS) dan muat cepat (QL), margin kiri atas, hanya mode Luckfox + panel lebar.
static int doomQsCx(){ return 24; }
static int doomQlCx(){ return 58; }
static int doomQCy(){ return 44; }
static volatile uint32_t doomQsUntil = 0, doomQlUntil = 0;   // tahan ~120 ms supaya tidak hilang antar transaksi SPI
// REC_LFX_V1: rekam layar (REC) + screenshot (FOTO) di Luckfox, margin kanan antara RUN dan OK. Denyut ~120 ms lewat byte [18] paket INPUT
// (bit2 rekam/berhenti, bit3 foto, bit4 = R/B ditukar, supaya warna video sama dgn layar). Luckfox membalas lewat flags paket VIDEO (bit1 merekam, bit2 foto tersimpan).
static int doomRecCx(){ return SCR_W-58; }
static int doomShotCx(){ return SCR_W-22; }
static int doomRecCy(){ return 163; }
static volatile uint32_t doomRecUntil = 0, doomShotUntil = 0, doomShotOkUntil = 0;
static volatile bool doomLfxRecOn = false;
// Bit tombol EXTRA: urutan HARUS sama dgn EXTMAP[] di esp_doom_core/DoomGlue.cpp
#define DEXT_STRAFE_L (1u<<0)
#define DEXT_STRAFE_R (1u<<1)
#define DEXT_RUN      (1u<<2)
#define DEXT_MAP      (1u<<11)
#define DEXT_WPN_PREV (1u<<29)
#define DEXT_WPN_NEXT (1u<<30)

// ---- overlay yg ditempel ke tiap pita (jalur cepat) ----
// Tiap tombol di-render SEKALI ke sprite kecil, lalu dikonversi ke format kabel (R/B ditukar spt palet
// DOOM). Per frame cuma menyalin piksel non-transparan -> jauh lebih murah drpd gambar lingkaran+teks.
struct DoomOvl { int x, y, w, h; uint16_t* pix; uint16_t key; bool toast; };   // DOOM_BACK_GUARD_V1: +toast
static DoomOvl doomOvl[5] EXT_RAM_BSS_ATTR;   // PSRAM_MOVE_V2
static int doomOvlN = 0;

static uint16_t doomWireFixRB(uint16_t wire){
#if DOOM_SWAP_RB
  uint16_t v = (wire >> 8) | (wire << 8);
  v = ((v & 0x1F) << 11) | (v & 0x07E0) | (v >> 11);
  return (v >> 8) | (v << 8);
#else
  return wire;
#endif
}

static void doomOvlPaint(LGFX_Sprite& sp, int kind, int r, const char* label, uint16_t col){
  if(kind == 0){                       // tombol bulat
    sp.fillCircle(r,r,r,col); sp.drawCircle(r,r,r,TFT_BLACK);
    sp.setTextColor(TFT_WHITE); sp.setTextSize(1);
    int tw = sp.textWidth(label); sp.setCursor(r-tw/2, r-3); sp.print(label);
  } else if(kind == 2){                // DOOM_BACK_GUARD_V1: toast konfirmasi keluar
    int w = sp.width(), h = sp.height();
    sp.fillRoundRect(0,0,w,h,6,0x2104); sp.drawRoundRect(0,0,w,h,6,TFT_WHITE);
    sp.setTextColor(TFT_WHITE); sp.setTextSize(1);
    int tw = sp.textWidth(label); sp.setCursor((w-tw)/2, (h-8)/2); sp.print(label);
  } else {                             // tombol pause
    sp.fillRoundRect(0,0,32,28,4,0x4208); sp.drawRoundRect(0,0,32,28,4,TFT_BLACK);
    sp.fillRect(10,6,4,16,TFT_WHITE); sp.fillRect(18,6,4,16,TFT_WHITE);
  }
}

static void doomOvlAdd(int x, int y, int w, int h, int kind, int r, const char* label, uint16_t col){
  if(doomOvlN >= 5) return;
  LGFX_Sprite spr(&display);
  spr.setColorDepth(16);
  spr.setPsram(false);
  if(!spr.createSprite(w, h)) return;
  spr.fillSprite(0x0001);
  uint16_t* sb = (uint16_t*)spr.getBuffer();
  uint16_t key = sb[0];
  doomOvlPaint(spr, kind, r, label, col);
  uint16_t* pix = (uint16_t*)heap_caps_malloc((size_t)w*h*2, MALLOC_CAP_8BIT);
  if(!pix){ spr.deleteSprite(); return; }
  for(int i=0;i<w*h;i++) pix[i] = (sb[i]==key) ? key : doomWireFixRB(sb[i]);
  DoomOvl& o = doomOvl[doomOvlN++];
  o.x=x; o.y=y; o.w=w; o.h=h; o.pix=pix; o.key=key; o.toast=false;
  spr.deleteSprite();
}

void doomOvlBuild(){
  doomOvlN = 0;
  doomOvlAdd(doomFireCx()-22, doomFireCy()-22, 45, 45, 0, 22, emuSys == 4 ? "HAN" : emuSys == 5 ? "OK" : emuSys ? "A" : "F",  0xF800);   // MC_APP_V1
  doomOvlAdd(doomUseCx()-16,  doomUseCy()-16,  33, 33, 0, 16, emuSys == 4 ? "TAR" : emuSys == 5 ? "CLR" : emuSys ? "B" : "U",  0x07E0);
  doomOvlAdd(doomOkCx()-14,   doomOkCy()-14,   29, 29, 0, 14, emuSys == 4 ? (agpuRun ? "AA" : "LOM") : emuSys == 5 ? "GA" : emuSys ? "ST" : "OK", 0x001F);
  doomOvlAdd(doomPauseX()-16, doomPauseY()-14, 33, 29, 1, 0,  "",   0);
  // DOOM_BACK_GUARD_V1: toast -- tinggi 22, lebar ~ teks 28 huruf @6px + padding; hanya DITEMPEL saat armed.
  { int tw = 196, th = 22;
    doomOvlAdd((SCR_W-tw)/2, 8, tw, th, 2, 0, RPTR("Ketuk Back lagi untuk keluar"), 0);
    if(doomOvlN > 0) doomOvl[doomOvlN-1].toast = true; }
}

void doomOvlFree(){
  for(int i=0;i<doomOvlN;i++){ if(doomOvl[i].pix) heap_caps_free(doomOvl[i].pix); doomOvl[i].pix=nullptr; }
  doomOvlN = 0;
}

// Dipanggil DoomGlue untuk tiap pita (koordinat panel). Tempel tombol yg beririsan dgn pita ini.
void doomBandHook(uint16_t* buf, int px, int py, int w, int h){
  for(int k=0;k<doomOvlN;k++){
    const DoomOvl& o = doomOvl[k];
    if(o.toast && !doomBackArmed()) continue;   // DOOM_BACK_GUARD_V1
    int y0 = max(o.y, py), y1 = min(o.y+o.h, py+h);
    int x0 = max(o.x, px), x1 = min(o.x+o.w, px+w);
    if(y0>=y1 || x0>=x1) continue;
    for(int y=y0;y<y1;y++){
      uint16_t* d = buf + (size_t)(y-py)*w + (x0-px);
      const uint16_t* sp = o.pix + (size_t)(y-o.y)*o.w + (x0-o.x);
      for(int x=x0;x<x1;x++,d++,sp++) if(*sp != o.key) *d = *sp;
    }
  }
}

// J2ME_LFX_V1: keypad HP 2 x 6 di margin bawah (di luar frame 320x200). Kode: 1..9, 10 = *, 11 = 0, 12 = #.
static volatile uint8_t j2meKey[2] = {0, 0};   // per jari
static const uint8_t J2ME_PAD[12] = { 1,2,3,4,5,6, 7,8,9,10,11,12 };
static int j2meX0(){ return (SCR_W - 320) / 2 + 24; }   // geser: hitbox Back sampai x=102
static int j2meY0(){ return (SCR_H - 200) / 2 + 202; }
static uint8_t j2meHit(int x, int y){
  const int dx = x - j2meX0(), dy = y - j2meY0();
  if(dx < 0 || dx >= 6*49 || dy < 0 || dy >= 2*29) return 0;
  return J2ME_PAD[(dy/29)*6 + dx/49];
}
static void j2meDrawPad(){
  static const char* const L[12] = {"1","2","3","4","5","6","7","8","9","*","0","#"};
  display.setTextSize(1); display.setTextColor(TFT_WHITE);
  for(int i=0;i<12;i++){
    const int x = j2meX0() + (i%6)*49, y = j2meY0() + (i/6)*29;
    display.fillRoundRect(x+1, y+1, 47, 27, 5, 0x4208);
    display.setCursor(x + 24 - display.textWidth(L[i])/2, y + 11); display.print(L[i]);
  }
}

// ---- J2ME_PORT_V1: J2ME portrait (game 240x320 / 128x160), digambar 1,5x; tombol + keypad di bawah ----
#ifndef RP_J2ME_PORTRAIT
#define RP_J2ME_PORTRAIT 1
#endif
#define JP_VW 320   // = VF_W (vframe.h di-include lebih bawah)
static inline bool j2mePortSel(){   // true = emulator J2ME ini dibuka dalam portrait
#if RP_J2ME_PORTRAIT && (RP_DISP_NATIVE_W >= 320) && (RP_DISP_NATIVE_H >= 480)
  return emuSys == 5 && !strstr(emuRom, "320x240") && !strstr(emuRom, "176x208");
#else
  return false;
#endif
}
static inline bool j2mePort(){ return j2mePortSel() && currentOrient == ORIENT_PORTRAIT && SCR_W == 320 && SCR_H >= 480; }
static inline int jpDw(){ return strstr(emuRom, "128x160") ? 160 : 150; }   // lebar game di dalam frame 320x200 (emu.c menjaga rasio)
static inline int jpCx0(){ return ((JP_VW - jpDw()) / 2) & ~1; }              // kolom pertama yang dipotong (genap: 2 px sumber -> 3 px)
static inline int jpCw(){ return JP_VW - 2 * jpCx0(); }                       // 152 atau 160
static inline int jpOw(){ return jpCw() * 3 / 2; }                            // 228 atau 240
static inline int jpOx(){ return (SCR_W - jpOw()) / 2; }
static inline int jpOy(){ return 14; }                                        // game: y 14..314
#define JP_KX 94
#define JP_KY 326
#define JP_KW 44
#define JP_KH 30
static inline int jpStickCx(){ return 46; }
static inline int jpStickCy(){ return 392; }
static inline int jpSk1X(){ return 46; }
static inline int jpSk1Y(){ return 336; }
static inline int jpSk2X(){ return SCR_W - 46; }
static inline int jpSk2Y(){ return 336; }
static inline int jpOkX(){  return SCR_W - 46; }
static inline int jpOkY(){  return 392; }
static inline int jpClrX(){ return SCR_W - 24; }
static inline int jpClrY(){ return 436; }
static inline int jpGaX(){  return SCR_W - 68; }
static inline int jpGaY(){  return 436; }
static inline int jpPauseX(){ return SCR_W - 18; }
static inline int jpPauseY(){ return 24; }
static uint8_t jpKeyHit(int x, int y){
  const int dx = x - JP_KX, dy = y - JP_KY;
  if(dx < 0 || dx >= 3 * JP_KW || dy < 0 || dy >= 4 * JP_KH) return 0;
  return (uint8_t)((dy / JP_KH) * 3 + dx / JP_KW + 1);   // 1..9, 10 = *, 11 = 0, 12 = #
}
static void j2mePortDraw(){
  static const char* const L[12] = {"1","2","3","4","5","6","7","8","9","*","0","#"};
  const uint16_t BG = 0x2104, EDGE = 0x7BEF, BTN = 0x4208;
  auto lbl = [&](int cx, int cy, const char* t, uint16_t col){
    display.setTextSize(1); display.setTextColor(col);
    display.setCursor(cx - display.textWidth(t) / 2, cy - 3); display.print(t);
  };
  auto dot = [&](int cx, int cy, int r, uint16_t col, const char* t){
    display.fillCircle(cx, cy, r, col); display.drawCircle(cx, cy, r, TFT_BLACK); lbl(cx, cy, t, TFT_WHITE);
  };
  for(int i = 0; i < 12; i++){
    const int x = JP_KX + (i % 3) * JP_KW, y = JP_KY + (i / 3) * JP_KH;
    display.fillRoundRect(x + 1, y + 1, JP_KW - 2, JP_KH - 2, 5, BTN);
    lbl(x + JP_KW / 2, y + JP_KH / 2, L[i], TFT_WHITE);
  }
  const int cx = jpStickCx(), cy = jpStickCy();
  display.fillCircle(cx, cy, 36, BG); display.drawCircle(cx, cy, 36, EDGE); display.drawCircle(cx, cy, 12, BTN);
  display.fillTriangle(cx, cy - 30, cx - 6, cy - 20, cx + 6, cy - 20, TFT_WHITE);
  display.fillTriangle(cx, cy + 30, cx - 6, cy + 20, cx + 6, cy + 20, TFT_WHITE);
  display.fillTriangle(cx - 30, cy, cx - 20, cy - 6, cx - 20, cy + 6, TFT_WHITE);
  display.fillTriangle(cx + 30, cy, cx + 20, cy - 6, cx + 20, cy + 6, TFT_WHITE);
  dot(jpSk1X(), jpSk1Y(), 14, BTN, "SK1");
  dot(jpSk2X(), jpSk2Y(), 14, BTN, "SK2");
  dot(jpOkX(),  jpOkY(),  24, 0xF800, "OK");
  dot(jpClrX(), jpClrY(), 14, 0x07E0, "CLR");
  dot(jpGaX(),  jpGaY(),  12, 0x001F, "GA");
  display.fillRoundRect(jpPauseX() - 16, jpPauseY() - 14, 32, 28, 4, BTN);
  display.drawRoundRect(jpPauseX() - 16, jpPauseY() - 14, 32, 28, 4, TFT_BLACK);
  display.fillRect(jpPauseX() - 6, jpPauseY() - 8, 4, 16, TFT_WHITE);
  display.fillRect(jpPauseX() + 2, jpPauseY() - 8, 4, 16, TFT_WHITE);
  lbl(jpPauseX(), jpPauseY() + 22, "GB", EDGE);
}
// ---- /J2ME_PORT_V1 ----

// DOOM_LAYOUT_V2: gambar joystick + tombol baru di margin hitam (digambar langsung ke display, 3 frame pertama).
static void doomDrawPadV2(){
  const uint16_t BG=0x2104, EDGE=0x7BEF, BTN=0x4208;
  auto lbl=[&](int cx,int cy,const char* t,uint16_t col){
    display.setTextSize(1); display.setTextColor(col);
    int tw = display.textWidth(t);
    display.setCursor(cx-tw/2, cy-3);
    display.print(t);
  };
  // joystick: cincin + 4 panah (atas/bawah = maju/mundur, kiri/kanan = geser)
  int cx=doomStickCx(), cy=doomStickCy();
  display.fillCircle(cx,cy,DOOM_STICK_R,BG);
  display.drawCircle(cx,cy,DOOM_STICK_R,EDGE);
  display.drawCircle(cx,cy,12,BTN);
  display.fillTriangle(cx,cy-29, cx-6,cy-19, cx+6,cy-19, TFT_WHITE);
  display.fillTriangle(cx,cy+29, cx-6,cy+19, cx+6,cy+19, TFT_WHITE);
  display.fillTriangle(cx-29,cy, cx-19,cy-6, cx-19,cy+6, TFT_WHITE);
  display.fillTriangle(cx+29,cy, cx+19,cy-6, cx+19,cy+6, TFT_WHITE);
  lbl(cx, cy+DOOM_STICK_R+9, RPTR("GERAK"), EDGE);
  if(EMU_PAD){                      // EMU: L/R; tombol pause = SELECT
    for(int i=0;i<2;i++){
      const int bx = i ? doomWpNextCx() : doomWpPrevCx();
      display.fillCircle(bx,doomWpCy(),14,BTN); display.drawCircle(bx,doomWpCy(),14,TFT_BLACK);
      lbl(bx,doomWpCy(), emuSys == 5 ? (i ? "SK2" : "SK1") : (i ? "R" : "L"), TFT_WHITE);
    }
    lbl(doomPauseX(), doomPauseY()+22, emuSys == 5 ? "GB" : "SELECT", EDGE);
    if(emuSys == 6){                // PS1_LFX_V1: segitiga & kotak
      display.fillCircle(doomRunCx(),doomRunCy(),16,BTN); lbl(doomRunCx(),doomRunCy(),"TRI",TFT_WHITE);
      display.fillCircle(doomMapCx(),doomMapCy(),14,BTN); lbl(doomMapCx(),doomMapCy(),"KTK",TFT_WHITE);
    }
    return;
  }
  // senjata sebelumnya / berikutnya
  for(int i=0;i<2;i++){
    int bx = i ? doomWpNextCx() : doomWpPrevCx();
    display.fillCircle(bx,doomWpCy(),14,BTN);
    display.drawCircle(bx,doomWpCy(),14,TFT_BLACK);
    lbl(bx,doomWpCy(), i ? ">" : "<", TFT_WHITE);
  }
  lbl(SCR_W-40, doomWpCy()+24, emuSys == 4 ? "BLOK" : "SENJATA", EDGE);   // MC_APP_V1
  // run (ditahan) dan map
  display.fillCircle(doomRunCx(),doomRunCy(),16,0xFFE0);
  display.drawCircle(doomRunCx(),doomRunCy(),16,TFT_BLACK);
  lbl(doomRunCx(),doomRunCy(),emuSys == 4 ? "LARI" : "RUN",TFT_BLACK);
  display.fillCircle(doomMapCx(),doomMapCy(),14,BTN);
  display.drawCircle(doomMapCx(),doomMapCy(),14,TFT_BLACK);
  lbl(doomMapCx(),doomMapCy(),emuSys == 4 ? "LIHAT" : "MAP",TFT_WHITE);
}

#if RP_LFX_LINK   // MC_TOUCH_V1: definisinya di mc_touch.h (di-include di blok RP_LFX_LINK); varian tanpa Luckfox memakai stub
static inline bool mcFull();
static void mcSlotTouch(int s,int x,int y,bool held,bool isNew);
#else
static inline bool mcFull(){ return false; }
static inline void mcSlotTouch(int,int,int,bool,bool){}
#endif
void doomDrawOverlay(){
  if(emuSys == 3 || mcFull()) return;   // VID_HUD_V1
  display.waitDMA();   // DMA frame terakhir harus selesai sebelum gambar langsung
  display.startWrite();
  if(j2mePort()){ j2mePortDraw(); display.endWrite(); return; }   // J2ME_PORT_V1
  auto btn=[&](int cx,int cy,int r,const char* label,uint16_t col){
    display.fillCircle(cx,cy,r,col);
    display.drawCircle(cx,cy,r,TFT_BLACK);
    display.setTextColor(TFT_WHITE);
    display.setTextSize(1);
    int tw = display.textWidth(label);
    display.setCursor(cx-tw/2, cy-3);
    display.print(label);
  };
  btn(doomFireCx(),  doomFireCy(),  22, emuSys == 4 ? "HAN" : emuSys == 5 ? "OK" : emuSys ? "A" : "F",  0xF800 /*red*/);   // MC_APP_V1
  btn(doomUseCx(),   doomUseCy(),   16, emuSys == 4 ? "TAR" : emuSys == 5 ? "CLR" : emuSys ? "B" : "U",  0x07E0 /*green*/);
  btn(doomOkCx(),    doomOkCy(),    14, emuSys == 4 ? (agpuRun ? "AA" : "LOM") : emuSys == 5 ? "GA" : emuSys ? "ST" : "OK", 0x001F /*blue*/);
  display.fillRoundRect(doomPauseX()-16, doomPauseY()-14, 32, 28, 4, 0x4208 /*abu gelap*/);
  display.drawRoundRect(doomPauseX()-16, doomPauseY()-14, 32, 28, 4, TFT_BLACK);
  display.fillRect(doomPauseX()-6, doomPauseY()-8, 4, 16, TFT_WHITE);
  display.fillRect(doomPauseX()+2, doomPauseY()-8, 4, 16, TFT_WHITE);
  if(doomWide()) doomDrawPadV2();   // DOOM_LAYOUT_V2
  if(doomWide() && emuSys == 5) j2meDrawPad();   // J2ME_LFX_V1
  if(doomLfxMode && doomWide() && emuSys != 5){    // GAME_SIZE_V1: tombol ukuran (menggantikan R/B)
    const int cx = doomRbCx(), cy = doomRbCy();
    display.fillCircle(cx, cy, 14, 0x4208);
    display.drawCircle(cx, cy, 14, TFT_BLACK);
    display.setTextSize(1); display.setTextColor(TFT_WHITE);
    display.setCursor(cx - display.textWidth("ZOOM") / 2, cy - 3);
    display.print("ZOOM");
  }
  if(doomLfxMode && doomWide()){    // DOOM_QSAVE_V1
    for(int i=0;i<2;i++){
      const int bx = i ? doomQlCx() : doomQsCx();
      display.fillCircle(bx, doomQCy(), 14, i ? 0x0410 : 0x03E0);
      display.drawCircle(bx, doomQCy(), 14, TFT_BLACK);
      display.setTextSize(1); display.setTextColor(TFT_WHITE);
      const char* t = i ? "QL" : "QS";
      display.setCursor(bx - display.textWidth(t) / 2, doomQCy() - 3);
      display.print(t);
    }
  }
  if(doomLfxMode && doomWide()){    // REC_LFX_V1: tombol REC (merah, jadi STOP saat merekam) dan FOTO (hijau sebentar setelah tersimpan)
    for(int i=0;i<2;i++){
      const int bx = i ? doomShotCx() : doomRecCx();
      const uint16_t col = i ? (((int32_t)(doomShotOkUntil - millis()) > 0) ? 0x07E0 : 0x4208) : (doomLfxRecOn ? 0xF800 : 0x8000);
      display.fillCircle(bx, doomRecCy(), 13, col);
      display.drawCircle(bx, doomRecCy(), 13, TFT_BLACK);
      display.setTextSize(1); display.setTextColor(TFT_WHITE);
      const char* t = i ? RPTR("FOTO") : (doomLfxRecOn ? "STOP" : "REC");
      display.setCursor(bx - display.textWidth(t) / 2, doomRecCy() - 3);
      display.print(t);
    }
  }
  display.endWrite();
}

// -----------------------------------------------------------------
// TOUCH -- 2 zona (kiri: maju/mundur, kanan: noleh) + 4 tombol bulat
// tetap (Fire/Use/OK/Pause) + tombol keluar (isBack(), pola standar
// yg sama dipakai semua app lain). Skema & gaya persis reuse dari
// infTouch() (game "Inferno") yg sudah ada duluan di phone.ino.
// -----------------------------------------------------------------
// 2 jari (layar kapasitif): tiap jari punya zona/jangkar/bitmask tombol SENDIRI;
// doomInput.raw[] = gabungan (OR) kedua jari -> bisa jalan + tembak bersamaan.
static bool    doomSlotLeft[2]={false,false};
static int     doomSlotAX[2]={0,0}, doomSlotAY[2]={0,0};
static uint8_t doomSlotMask[2]={0,0};

// DOOM_LAYOUT_V2: tombol EXTRA dari sentuhan. Ganti senjata/Map = sekali-tekan -> di-latch supaya tidak
// hilang di antara dua tic DOOM (alasan sama dgn DOOM_FIRE_LATCH_V1).
static volatile uint32_t doomSlotExt[2] = {0,0};          // tombol EXTRA yg ditahan tiap jari
static bool     doomSlotStick[2] = {false,false};         // jari ini memegang joystick kiri
static bool     doomSlotBtn[2]   = {false,false};         // jari ini mulai di tombol baru (abaikan geseran)
static volatile uint32_t doomExtLatchMask = 0, doomExtLatchUntil = 0;
// DOOM_LFX_SPARSE_MOUSE_V1 -- handshake kemampuan dgn `doom` di Luckfox (nilai HARUS sama dgn VTX_* di luckfox/vtx.h).
//  INPUT (HP -> Luckfox), len 12: [8..9] dx geser-lihat (int16, piksel sejak INPUT sebelumnya), [10..11] kemampuan HP.
//  VIDEO (Luckfox -> HP), byte flags bit0 = Luckfox memakai dx. HP lama / doom lama saling mengabaikan field baru.
#define DOOM_LFX_CAPS        7   // bit0: HP sanggup menerima frame jarang (blok tak berubah dilewati), bit1: HP mengirim dx, bit2: video RGB565 (VID_RGB565_V1)
#define DOOM_LFX_FLAG_MOUSE  1
static int32_t doomMouseAcc = 0;                  // piksel geser belum terkirim (atomic: sentuh di core 0, kirim di core 1)
static volatile bool doomLfxMouseOK = false;      // Luckfox menyatakan memakai dx -> geseran jadi putaran halus, bukan panah kiri/kanan
static int doomSlotLX[2] = {0,0};                 // x terakhir jari penoleh
#define DOOM_EXT_LATCH_MS 120
static inline bool doomInCirc(int x,int y,int cx,int cy,int r){ int dx=x-cx, dy=y-cy; return dx*dx+dy*dy <= r*r; }
static void doomExtLatch(uint32_t bit){
  uint32_t now = millis();
  if((int32_t)(doomExtLatchUntil - now) <= 0) doomExtLatchMask = 0;   // latch lama sudah habis -> mulai bersih
  doomExtLatchMask = doomExtLatchMask | bit;
  uint32_t u = now + DOOM_EXT_LATCH_MS; if(u==0) u=1;
  doomExtLatchUntil = u;
}
// Dipanggil engine DOOM (core 1) lewat DoomGlue_SetHooks().
uint32_t doomExtKeys(){
  uint32_t e = padExtKeys() | doomSlotExt[0] | doomSlotExt[1];
  if((int32_t)(doomExtLatchUntil - millis()) > 0) e |= doomExtLatchMask;
  return e;
}
#define DOOM_JOY_RADIUS 46
#define DOOM_DIR_MASK ((1u<<DBTN_UP)|(1u<<DBTN_DOWN)|(1u<<DBTN_LEFT)|(1u<<DBTN_RIGHT))

#define DOOM_LATCH_MS 90   // DOOM_FIRE_LATCH_V1
static void doomApplyMasks(){
  uint8_t m = doomSlotMask[0] | doomSlotMask[1];
  for(int i=0;i<DBTN_COUNT;i++){
    bool nv = (m>>i)&1;
    // tombol AKSI (bukan arah) baru ditekan -> tahan minimal DOOM_LATCH_MS agar tak hilang antar tick
    if(nv && !doomInput.raw[i] && ((1u<<i) & ~DOOM_DIR_MASK)){
      uint32_t u = millis() + DOOM_LATCH_MS; if(u==0) u=1;
      doomInput.latchUntil[i] = u;
    }
    doomInput.raw[i] = nv;
  }
}
static void doomReleaseAll(){
  doomSlotMask[0]=doomSlotMask[1]=0;
  j2meKey[0]=j2meKey[1]=0;   // J2ME_LFX_V1
  doomSlotExt[0]=doomSlotExt[1]=0; doomSlotStick[0]=doomSlotStick[1]=false; doomSlotBtn[0]=doomSlotBtn[1]=false;   // DOOM_LAYOUT_V2
  doomApplyMasks();
}

// DOOM_BACK_GUARD_V1: gerbang keluar. true = BOLEH keluar sekarang.
//  - task Doom belum jalan ("Memuat..." / layar error) -> true langsung (tdk ada progres yg bisa hilang)
//  - sedang main & belum armed -> arm, munculkan toast, return false
//  - sedang main & sudah armed (ketukan ke-2 dlm DOOM_BACK_CONFIRM_MS) -> true
// Dipanggil dari doomTouchSlot() (tombol Back) & dari gestur swipe-atas di phone.ino.
bool doomExitGuard(){
  if(!doomPlaying){ doomBackArmUntil = 0; return true; }
  if(doomBackArmed()){ doomBackArmUntil = 0; return true; }
  doomBackArmUntil = millis() + DOOM_BACK_CONFIRM_MS;
  if(doomBackArmUntil == 0) doomBackArmUntil = 1;   // jaga2 millis() pas == 0 (wrap)
  doomReleaseAll();                                 // lepas semua tombol: tangan yg nyasar jgn bikin karakter lari terus
  vibWarn();
  return false;
}

// J2ME_PORT_V1: sentuhan layout portrait J2ME. Menggantikan doomTouchSlot() sepenuhnya selagi j2mePort().
static void j2mePortTouch(int s, int x, int y, bool held, bool isNew){
  if(!held && !isNew){   // jari diangkat
    j2meKey[s] = 0; doomSlotMask[s] = 0; doomSlotExt[s] = 0; doomSlotStick[s] = false; doomSlotBtn[s] = false;
    doomApplyMasks(); return;
  }
  uint8_t &m = doomSlotMask[s];
  if(isNew){
    doomSlotStick[s] = false; doomSlotBtn[s] = false; j2meKey[s] = 0;
    if(x < 70 && y >= SCR_H - 36){ if(doomExitGuard()) navBack(); return; }   // Back: pojok kiri bawah
    const uint8_t k = jpKeyHit(x, y);
    if(k){ j2meKey[s] = k; return; }
    if(doomInCirc(x, y, jpStickCx(), jpStickCy(), 46)) doomSlotStick[s] = true;
    else if(doomInCirc(x, y, jpSk1X(), jpSk1Y(), 20)){ doomSlotExt[s] = DEXT_STRAFE_L; doomSlotBtn[s] = true; }   // soft key kiri (ditahan)
    else if(doomInCirc(x, y, jpSk2X(), jpSk2Y(), 20)){ doomSlotExt[s] = DEXT_STRAFE_R; doomSlotBtn[s] = true; }   // soft key kanan (ditahan)
    else if(doomInCirc(x, y, jpOkX(),  jpOkY(),  30)){ m |= (1u << DBTN_FIRE);  doomSlotBtn[s] = true; }
    else if(doomInCirc(x, y, jpClrX(), jpClrY(), 20)){ m |= (1u << DBTN_USE);   doomSlotBtn[s] = true; }
    else if(doomInCirc(x, y, jpGaX(),  jpGaY(),  18)){ m |= (1u << DBTN_START); doomSlotBtn[s] = true; }
    else if(x >= jpPauseX() - 16 && x <= jpPauseX() + 16 && y >= jpPauseY() - 14 && y <= jpPauseY() + 14){ m |= (1u << DBTN_SELECT); doomSlotBtn[s] = true; }
    doomApplyMasks(); return;
  }
  if(j2meKey[s]) return;   // jari ini memegang tombol keypad
  if(doomSlotStick[s]){
    const int ox = x - jpStickCx(), oy = y - jpStickCy(), SD = 12;
    m &= ~DOOM_DIR_MASK;
    if(oy < -SD) m |= (1u << DBTN_UP);
    if(oy >  SD) m |= (1u << DBTN_DOWN);
    if(ox < -SD) m |= (1u << DBTN_LEFT);
    if(ox >  SD) m |= (1u << DBTN_RIGHT);
    doomApplyMasks();
  }
}

static uint32_t doomRbHold[2] = {0,0};   // DOOM_RB_HOLD_V1: waktu mulai tahan (0 = tidak)
static void doomTouchSlot(int s,int x,int y,bool held,bool isNew){
  if(mcFull()){ mcSlotTouch(s,x,y,held,isNew); return; }
  if(!held || isNew) doomRbHold[s] = 0;
  if(j2mePort()){ j2mePortTouch(s, x, y, held, isNew); return; }   // J2ME_PORT_V1
  if(emuSys == 5 && doomWide()){   // J2ME_LFX_V1
    // keypad menutupi area home indicator, jadi pojok kiri bawah selalu jadi Back (juga saat tombolnya disembunyikan)
    if(isNew && x < 80 && y >= SCR_H-40){ j2meKey[s] = 0; if(doomExitGuard()) navBack(); return; }
    if(isNew){ j2meKey[s] = j2meHit(x, y); if(j2meKey[s]) return; }
    if(j2meKey[s]){ if(!held && !isNew) j2meKey[s] = 0; return; }
  }
  if(!held && !isNew){ doomSlotMask[s]=0; doomSlotExt[s]=0; doomSlotStick[s]=false; doomSlotBtn[s]=false; doomApplyMasks(); return; }   // DOOM_LAYOUT_V2

  if(isNew && isBack(x,y)){ if(doomExitGuard()) navBack(); return; } // DOOM_BACK_GUARD_V1: ketuk 2x utk keluar -> doomExit() lewat appOnExit()

  uint8_t &m = doomSlotMask[s];

  // DOOM_LAYOUT_V2: joystick kiri tetap + tombol Senjata/Run/Map (hanya panel lebar)
  if(doomWide()){
    if(isNew){
      doomSlotStick[s]=false; doomSlotBtn[s]=false;
      if(doomLfxMode && doomInCirc(x,y,doomRbCx(),doomRbCy(),16)){ gameBig = !gameBig; gameResize = true; doomRbDirty = true; doomSlotBtn[s]=true; }   // GAME_SIZE_V1
      else if(doomLfxMode && doomInCirc(x,y,doomQsCx(),doomQCy(),16)){ doomQsUntil = millis()+DOOM_EXT_LATCH_MS; doomSlotBtn[s]=true; }   // DOOM_QSAVE_V1
      else if(doomLfxMode && doomInCirc(x,y,doomQlCx(),doomQCy(),16)){ doomQlUntil = millis()+DOOM_EXT_LATCH_MS; doomSlotBtn[s]=true; }   // DOOM_QSAVE_V1
      else if(doomLfxMode && doomInCirc(x,y,doomRecCx(),doomRecCy(),15)){ doomRecUntil = millis()+DOOM_EXT_LATCH_MS; doomSlotBtn[s]=true; }    // REC_LFX_V1
      else if(doomLfxMode && doomInCirc(x,y,doomShotCx(),doomRecCy(),15)){ doomShotUntil = millis()+DOOM_EXT_LATCH_MS; doomSlotBtn[s]=true; }  // REC_LFX_V1
      else if(doomInCirc(x,y,doomStickCx(),doomStickCy(),46))   doomSlotStick[s]=true;
      else if(EMU_PAD && doomInCirc(x,y,doomWpPrevCx(),doomWpCy(),17)){ doomSlotExt[s] = DEXT_STRAFE_L; doomSlotBtn[s]=true; }   // EMU: L (ditahan)
      else if(EMU_PAD && doomInCirc(x,y,doomWpNextCx(),doomWpCy(),17)){ doomSlotExt[s] = DEXT_STRAFE_R; doomSlotBtn[s]=true; }   // EMU: R (ditahan)
      else if(emuSys == 6 && doomInCirc(x,y,doomMapCx(),doomMapCy(),20)){ doomSlotExt[s] = DEXT_MAP; doomSlotBtn[s]=true; }   // PS1: kotak (ditahan)
      else if(emuSys == 6 && doomInCirc(x,y,doomRunCx(),doomRunCy(),22)){ doomSlotExt[s] = DEXT_RUN; doomSlotBtn[s]=true; }   // PS1: segitiga (ditahan)
      else if(!EMU_PAD && doomInCirc(x,y,doomWpPrevCx(),doomWpCy(),17)){    doomExtLatch(DEXT_WPN_PREV); doomSlotBtn[s]=true; }
      else if(!EMU_PAD && doomInCirc(x,y,doomWpNextCx(),doomWpCy(),17)){    doomExtLatch(DEXT_WPN_NEXT); doomSlotBtn[s]=true; }
      else if(!EMU_PAD && doomInCirc(x,y,doomMapCx(),doomMapCy(),20)){      // MC_APP_V1: Minecraft menahan LIHAT (dongak/tunduk), DOOM cukup sekali ketuk
        if(emuSys == 4) doomSlotExt[s] = doomSlotExt[s] | DEXT_MAP; else doomExtLatch(DEXT_MAP);
        doomSlotBtn[s]=true; }
      else if(!EMU_PAD && doomInCirc(x,y,doomRunCx(),doomRunCy(),22)){      doomSlotExt[s] = doomSlotExt[s] | DEXT_RUN; doomSlotBtn[s]=true; }
    }
    if(doomSlotStick[s]){
      // Joystick tetap: atas/bawah = maju/mundur, kiri/kanan = geser (strafe). Zona mati 12 px.
      int ox=x-doomStickCx(), oy=y-doomStickCy();
      const int SD=12;
      m &= ~DOOM_DIR_MASK;
      uint32_t e = 0;
      // JOY8_V1: 8 arah berdasarkan sudut; serong baru aktif kalau miring > 22,5 derajat dari sumbu
      const bool vy = abs(oy) * 12 > abs(ox) * 5, hx = abs(ox) * 12 > abs(oy) * 5;
      if(vy && oy < -SD) m |= (1u<<DBTN_UP);
      if(vy && oy >  SD) m |= (1u<<DBTN_DOWN);
      if(hx && ox < -SD){ if(EMU_PAD) m |= (1u<<DBTN_LEFT);  else e |= DEXT_STRAFE_L; }
      if(hx && ox >  SD){ if(EMU_PAD) m |= (1u<<DBTN_RIGHT); else e |= DEXT_STRAFE_R; }
      doomSlotExt[s] = (doomSlotExt[s] & ~(DEXT_STRAFE_L|DEXT_STRAFE_R)) | e;
      doomApplyMasks(); return;
    }
    if(doomSlotBtn[s]) return;   // jari mulai di tombol baru: abaikan geseran sampai diangkat (Run tetap ditahan)
  }
  // Tombol bulat tetap diperiksa DULU supaya ketukan di areanya TIDAK ikut jadi basis d-pad/turn.
  int dx,dy;
  dx=x-doomFireCx(); dy=y-doomFireCy();
  if(dx*dx+dy*dy <= 30*30){ m |= (1u<<DBTN_FIRE); doomApplyMasks(); return; }   // DOOM_FIRE_LATCH_V1: hit area diperbesar (gambar tetap 22)
  dx=x-doomUseCx(); dy=y-doomUseCy();
  if(dx*dx+dy*dy <= 20*20){ if(isNew) m |= (1u<<DBTN_USE); doomApplyMasks(); return; }   // hit area diperbesar (gambar tetap 16)
  dx=x-doomOkCx(); dy=y-doomOkCy();
  if(dx*dx+dy*dy <= 14*14){ if(isNew) m |= (1u<<DBTN_START); doomApplyMasks(); return; }
  if(x>=doomPauseX()-16 && x<=doomPauseX()+16 && y>=doomPauseY()-14 && y<=doomPauseY()+14){
    if(isNew) m |= (1u<<DBTN_SELECT);
    doomApplyMasks(); return;
  }

  if(EMU_PAD){ doomApplyMasks(); return; }   // EMU: tidak ada geser-toleh

  if(isNew){
    doomSlotLeft[s] = (x < SCR_W/2);
    doomSlotAX[s]=x; doomSlotAY[s]=y; doomSlotLX[s]=x;
    return;
  }

  int ox=x-doomSlotAX[s], oy=y-doomSlotAY[s];
  const int DEAD=10;
  m &= ~DOOM_DIR_MASK;
  if(doomSlotLeft[s]){
    // Kiri: maju/mundur dari offset VERTIKAL jangkar (ditahan miring -> jalan terus).
    if(oy < -DEAD) m |= (1u<<DBTN_UP);
    if(oy >  DEAD) m |= (1u<<DBTN_DOWN);
  } else {
    // Kanan: noleh dari offset HORIZONTAL jangkar.
    if(doomLfxMouseOK){                                   // DOOM_LFX_SPARSE_MOUSE_V1: putar halus, sebanding jarak geser
      const int d = x - doomSlotLX[s]; doomSlotLX[s] = x;
      if(d) __atomic_fetch_add(&doomMouseAcc, (int32_t)d, __ATOMIC_RELAXED);
    } else {
      if(ox < -DEAD) m |= (1u<<DBTN_LEFT);
      if(ox >  DEAD) m |= (1u<<DBTN_RIGHT);
    }
  }
  doomApplyMasks();
}

static void vidSend(uint16_t b){
#if RP_LFX_LINK
  vidBtn = b; vidBtnUntil = millis() + 250;
#endif
}
static int vidPermil(int x){ const int v = (x - 16) * 1000 / (display.width() - 32); return v < 0 ? 0 : v > 999 ? 999 : v; }
static void vidTouch(int x, int y, bool held, bool isNew){   // VID_LFX_MEWAH
  static uint32_t tapAt = 0; static int tapSide = 0;
  const uint32_t now = millis();
  const int W = display.width(), H = display.height(), by = H - VID_HUD_H;
  if(!isNew){
    if(vidDrag >= 0){
      if(held) vidDrag = vidPermil(x);
      else { vidVal = vidDrag; vidSend(8192); vidPaused = false; vidDrag = -1; }
      vidDirty = true; vidHudUntil = now + 3500;
    }
    if(vidSlide){
      if(held){ const int top = VID_TOP_H + 34, bot = by - 16; int p = (bot - y) * 255 / (bot - top); aviSetBri(p); vidDirty = true; vidHudUntil = now + 3500; }
      else vidSlide = 0;
    }
    return;
  }
  if(vidDone){ void navBack(); navBack(); return; }
  const bool shown = !vidHidden && (vidPaused || (int32_t)(vidHudUntil - now) > 0);
  const int side = x < W/3 ? -1 : x > W*2/3 ? 1 : 0;
  const bool onCtl = shown && (y >= by || (!vidLocked && (y < VID_TOP_H || x < VID_SL_W)));
  if(!onCtl && !vidLocked){
    if(side && side == tapSide && now - tapAt < 350){   // ketuk 2x (boleh beruntun): loncat, panel tidak muncul
      vidSend(side < 0 ? 4 : 8); vidPaused = false; tapAt = now; vidPendAt = 0;
      vidHidden = true; vidHudUntil = now; return;
    }
    tapSide = side; tapAt = now;
    if(shown){
      if(side){ vidHidden = true; vidHudUntil = now; }
      else { vidSend(128); vidPaused = !vidPaused; vidHudUntil = now + 3500; vidDirty = true; }
    } else if(side) vidPendAt = now + 360;
    else { vidHidden = false; vidHudUntil = now + 3500; vidDirty = true; }
    return;
  }
  vidHidden = false; vidHudUntil = now + 3500; vidDirty = true;
  if(vidLocked){ if(shown && y >= by && abs(x - W/2) < 50) vidLocked = false; return; }
  if(shown && y < VID_TOP_H){
    if(x > W - 44){ void navBack(); navBack(); }
    else if(x > W - 88){ vidBigPref = !vidBigPref; vidResize = true; }
    else if(x > W - 132){ vidSend(1); vidPaused = false; }
    else if(x > W - 224 && x <= W - 176 && vidModeOk){   // VID_SWITCH_V1
      vidModeNext = vidHiNow ? 1 : 2; vidStartNext = vidPosMs / 1000;
      vidSwitchPath = emuRom; vidSwitchPend = true; vidSwitchAt = 0; vibTap();
      void navBack(); navBack();
    }
    else if(x > W - 176 && vidFpsOk){
      int i = 0; while(i < 6 && VID_FPS_OPT[i] != vidFpsSel) i++;
      vidFpsSel = VID_FPS_OPT[(i + 1) % 7]; vidFpsHold = now + 1200; vidFpsReal = 0;
      vidVal = 1000 + vidFpsSel; vidSend(16384); vidPaused = false;
    }
    return;
  }
  if(shown && x < VID_SL_W && y < by){ vidSlide = 1; return; }
  if(shown && y >= by){
    if(y < by + 56){ vidDrag = vidPermil(x); return; }
    const int sp = 58, dx = x - W/2 + sp*5/2;
    switch(dx < 0 ? -1 : dx / sp){
      case 0: vidLocked = true; break;
      case 1: vidSend(4); vidPaused = false; break;
      case 2: vidSend(128); vidPaused = !vidPaused; break;
      case 3: vidSend(8); vidPaused = false; break;
      case 4: vidSpd = (vidSpd + 1) % 5; vidVal = VID_SPD[vidSpd]; vidSend(16384); break;
    }
    return;
  }
}
static void vidTime(char* o, size_t n, uint32_t ms){
  const uint32_t s = ms / 1000;
  if(s >= 3600) snprintf(o, n, "%u:%02u:%02u", (unsigned)(s/3600), (unsigned)(s/60%60), (unsigned)(s%60));
  else snprintf(o, n, "%u:%02u", (unsigned)(s/60), (unsigned)(s%60));
}
static void vidBtnDraw(LGFX_Sprite& g, int x, int y, int r){ nyxAaCircle(g, x, y, r, AVI_GLASS); nyxAaCircleRing(g, x, y, r, AVI_RING); }
static void vidPanelDraw(LGFX_Sprite& g){   // lembar bawah, sama gayanya dengan pemutar ESP32
  const int W = g.width(), cy = 52 + (VID_HUD_H - 52) / 2, sp = 58, m = W/2;
  g.fillScreen(0x0000);
  nyxAaRR(g, 0, 0, W, VID_HUD_H + 24, 22, AVI_SHEET);
  g.setFont(&fonts::Font0); g.setTextSize(1);
  if(vidLocked){ vidBtnDraw(g, m, cy, 22); aviIcLock(g, m, cy + 1, true, TFT_WHITE, AVI_GLASS); aviGText(g, RPTR("Terkunci, ketuk gembok"), m, 26, 1, AVI_TXT2); return; }
  nyxAaRR(g, m - 14, 7, 28, 4, 2, AVI_RING);
  const int bw = W - 32, ty = 38;
  const int pm = vidDrag >= 0 ? vidDrag : vidDurMs ? (int)min((uint64_t)1000, (uint64_t)vidPosMs * 1000 / vidDurMs) : 0;
  char a[12], b[12];
  vidTime(a, sizeof a, vidDrag >= 0 ? (uint32_t)((uint64_t)vidDurMs * pm / 1000) : vidPosMs); vidTime(b, sizeof b, vidDurMs);
  g.setTextColor(TFT_WHITE); g.setCursor(16, 17); g.print(a);
  g.setTextColor(AVI_TXT2); g.setCursor(16 + bw - g.textWidth(b), 17); g.print(b);
  if(vidFpsOk && vidFpsReal){
    char r[24]; snprintf(r, sizeof r, "%u.%u / %u fps", vidFpsReal / 10, vidFpsReal % 10, (vidFpsEff + 5) / 10);
    aviGText(g, r, m, 17, 1, AVI_ACC);
  }
  const int fw = bw * pm / 1000;
  nyxAaRR(g, 16, ty - 3, bw, 6, 3, AVI_GLASS_H);
  if(fw > 5) nyxAaRR(g, 16, ty - 3, fw, 6, 3, AVI_ACC);
  nyxAaCircle(g, 16 + fw, ty, vidDrag >= 0 ? 10 : 7, TFT_WHITE);
  vidBtnDraw(g, m - 2*sp, cy, 16); aviIcLock(g, m - 2*sp, cy + 1, false, TFT_WHITE, AVI_GLASS);
  for(int d = -1; d <= 1; d += 2){
    const int x = m + d*sp; vidBtnDraw(g, x, cy, 17);
    aviIcChev(g, x + d*8, cy, d, 4, 1.7f, TFT_WHITE);
    g.setTextColor(TFT_WHITE); g.setCursor(d < 0 ? x - 2 : x - 10, cy - 3); g.print("10");
  }
  nyxAaCircle(g, m, cy, 21, AVI_ACC);
  if(vidPaused) aviAaTri(g, m - 6, cy - 9, m - 6, cy + 9, m + 10, cy, AVI_PILL);
  else { nyxAaRR(g, m - 7, cy - 9, 5, 18, 2, AVI_PILL); nyxAaRR(g, m + 2, cy - 9, 5, 18, 2, AVI_PILL); }
  char s[8]; const int v = VID_SPD[vidSpd]; snprintf(s, sizeof s, "%d.%02dx", v / 100, v % 100);
  nyxAaRR(g, m + 2*sp - 22, cy - 13, 44, 26, 13, AVI_GLASS);
  aviGText(g, s, m + 2*sp, cy - 3, 1, v == 100 ? (uint16_t)TFT_WHITE : (uint16_t)AVI_ACC);
}
static void vidExtraDraw(){   // pil judul + tombol atas + slider cerah
  const int W = display.width(), by = display.height() - VID_HUD_H;
  LGFX_Sprite g(&display); g.setPsram(true); g.setColorDepth(16);
  if(g.createSprite(W, VID_TOP_H)){
    g.fillScreen(0x0000);
    if(!vidLocked){
      nyxAaRR(g, 8, 6, W - 240, 32, 16, AVI_PILL); nyxAaCircle(g, 22, 22, 3, AVI_ACC);
      const char* n = strrchr(emuRom, '/'); n = n ? n + 1 : emuRom;
      char tt[40]; snprintf(tt, sizeof tt, "%.*s", min(38, (W - 272) / 6), n);
      g.setTextColor(TFT_WHITE); g.setCursor(32, 18); g.print(tt);
      if(vidModeOk){   // VID_SWITCH_V1: tulisan = mode sekarang
        const char* md = vidHiNow ? "565" : "256";
        nyxAaRR(g, W - 220, 9, 40, 26, 13, AVI_GLASS);
        g.setTextColor(TFT_WHITE); g.setCursor(W - 200 - g.textWidth(md) / 2, 18); g.print(md);
      }
      if(vidFpsOk){
        char f[8]; if(vidFpsSel) snprintf(f, sizeof f, "%u", (unsigned)vidFpsSel); else snprintf(f, sizeof f, "Auto");
        nyxAaRR(g, W - 172, 9, 40, 26, 13, AVI_GLASS);
        g.setTextColor(TFT_WHITE); g.setCursor(W - 152 - g.textWidth(f) / 2, 18); g.print(f);
      }
      vidBtnDraw(g, W - 22, 22, 15); aviIcX(g, W - 22, 22, TFT_WHITE);
      vidBtnDraw(g, W - 66, 22, 15); g.drawRoundRect(W - 74, 16, 16, 12, 3, TFT_WHITE);
      vidBtnDraw(g, W - 110, 22, 15); g.drawArc(W - 110, 22, 8, 6, 320, 240, TFT_WHITE); g.fillTriangle(W - 119, 13, W - 111, 14, W - 117, 20, TFT_WHITE);
    }
    g.pushSprite(0, 0); g.deleteSprite();
  }
  const int h = by - VID_TOP_H;
  if(g.createSprite(VID_SL_W, h)){
    g.fillScreen(0x0000);
    if(!vidLocked){
      const int t0 = 34, t1 = h - 16, fh = (t1 - t0) * brightness / 255;
      nyxAaRR(g, 7, 2, 30, h - 6, 15, AVI_PILL); aviIcSun(g, 22, 18, TFT_WHITE);
      nyxAaRR(g, 18, t0, 8, t1 - t0, 4, AVI_GLASS_H);
      if(fh > 7) nyxAaRR(g, 18, t1 - fh, 8, fh, 4, AVI_ACC);
      nyxAaCircle(g, 22, t1 - fh, 6, TFT_WHITE);
    }
    g.pushSprite(0, VID_TOP_H); g.deleteSprite();
  }
}
void doomTouch(int x,int y,bool held,bool isNew){ if(emuSys == 3){ vidTouch(x,y,held,isNew); return; } if(doomPickActive){ doomPickTouch(x,y,held,isNew); return; } doomTouchSlot(0,x,y,held,isNew); }   // DOOM_WADPICK_V1
void doomTouch2(int x,int y,bool held,bool isNew){ if(emuSys != 3 && !doomPickActive) doomTouchSlot(1,x,y,held,isNew); }

#if RP_LFX_LINK
// =================================================================
// LFX_DOOM_V1 -- DOOM jalan di LUCKFOX, HP cuma jadi layar + tombol.
//  1. doomEnter() -> doomLfxEnter() cek: Luckfox menjawab, updater.sh baru + program `doom`
//     terpasang (/.update/play.ok) dan WAD ada di folder Luckfox. Kalau salah satu tidak ada ->
//     mode lama (DOOM jalan di ESP32).
//  2. Task di bawah menulis /.update/PLAY (nama WAD). updater.sh di Luckfox menghentikan splfsd
//     lalu menjalankan `doom`, yang mengirim frame 320x200 lewat SPI (protokol: vframe.h).
//  3. Selama jalan, task memegang lfxLock (pemakai SPI3 lain menunggu) dan menggambar tiap paket
//     12 baris langsung ke `display`. Tombol sentuh (doomInput/doomExtKeys) dikirim balik.
//  4. Keluar: kirim BTN_QUIT supaya proses doom berhenti -> updater.sh menghidupkan splfsd lagi.
//     Kalau doom berhenti sendiri (menu Quit / crash) frame berhenti -> task selesai + pesan.
// Semua flag (doomBusy/doomPlaying/doomStopRequested/doomTaskHandle) dipakai persis seperti mode
// lama, jadi guard layar di phone.ino, gestur keluar, dan doomExit() tidak perlu diubah.
// =================================================================
#include "vframe.h"

#define DOOM_LFX_START_MS  35000   // maks tunggu frame pertama (tick updater 2 dtk + muat WAD)
#define DOOM_LFX_LOST_MS    4000   // tanpa frame selama ini setelah main = doom sudah selesai
#define DOOM_LFX_QUIT_MS    5000   // maks tunggu doom berhenti kalau HP keluar sebelum doom sempat mulai

// LFX_PROF_V1: ukur ke mana ~1 ms per paket pergi (link mentok ~545 paket/dtk padahal kabel 0,82 ms/paket).
// Tahap yang diukur (mikrodetik, rata-rata per paket, HUD kiri-atas + Serial tiap 5 dtk):
//   gap  = celah tanpa transaksi terpasang (dari transaksi lama selesai sampai yang baru dipasang). HS baru naik setelah dipasang,
//          jadi gap panjang = Luckfox menunggu S3.   wait = S3 menunggu Luckfox sampai paket selesai (termasuk 0,82 ms kabel).
//   dma  = display.waitDMA() (menunggu kiriman layar sebelumnya)   drw = konversi palet + pushImageDMA   unp = sl_open (CRC) + vf_unpack.
// Matikan HUD/ukuran dengan -DDOOM_LFX_PROF=0.
#ifndef DOOM_LFX_PROF
#define DOOM_LFX_PROF 1
#endif
#if DOOM_LFX_PROF
#define DLP_T(x) x
struct DoomLfxProf { uint32_t n, gap, gapMax, xfer, open, unp, dma, draw; };
static DoomLfxProf dlp;
static uint32_t dlpReap = 0, dlpT0 = 0;   // dlpReap = saat transaksi terakhir selesai (micros)
static bool dlpGapOn = false;
#else
#define DLP_T(x)
#endif
// LFX_PIPE_V1: buffer terima kedua untuk pipeline. Bawaan aktif; mati bila file `.update/nopipe` ada di folder data Luckfox.
static uint8_t* lfxDrx2 = nullptr;

// VID_DUAL_V1: layar hanya dipakai SATU core pada satu waktu. Core 1 wajib vdWait() sebelum menyentuh layar.
struct VidDual { TaskHandle_t task; uint8_t* fb; uint16_t* dma[2]; uint16_t pal[256]; volatile bool busy; uint16_t* fb565; bool hi, big; int gx, gy; bool mc; uint32_t mask; bool hd; };
static VidDual vd;
static volatile bool vidDualNow = false;   // VID_RGB565_DUAL_V1: dikirim ke Luckfox (bit3 kemampuan) untuk log
static void vid565Blit(const uint8_t* s8, int y, int n, bool big, bool hud, uint16_t** dmab, int& c);
static void mcDrawFrame(const uint8_t* fb, const uint16_t* palx, uint32_t mask, uint16_t** dmab, int &c);   // mc_touch.h
static void sgHdDrawJob(const uint8_t* fb, const uint16_t* palx, uint16_t** dmab, int &c);   // mc_touch.h (AGPU_DUAL_V1)
static volatile uint32_t sgLcdUs = 0;
static bool sgBersih = false;   // AGPU_LAPP_V1: tes aplikasi, tanpa joystick/REC/tombol HUD
static uint32_t sgWaitAcc = 0, sgDrawAcc = 0;                       // GULIR_PROF_V1: akumulasi sejak laporan terakhir
static uint16_t sgStDec = 0, sgStWait = 0, sgStLcd = 0, sgStDual = 0;   // rata-rata per frame, satuan 0,1 ms
static void vdTask(void*){
  static const uint8_t ra[6] = { 0, 0, 1, 2, 2, 3 }, rb[6] = { 0, 1, 1, 2, 3, 3 };
  for(;;){
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if(vd.hd){   // AGPU_DUAL_V1: frame 480x320 digambar di core ini, core SPI terus menerima
      static int ch = 0;
      extern uint8_t* sgHdShow;
      const uint32_t t0 = micros();
      sgHdDrawJob(sgHdShow, vd.pal, vd.dma, ch);
      display.waitDMA();
      sgLcdUs = micros() - t0;
      __atomic_store_n(&vd.busy, false, __ATOMIC_RELEASE);
      vTaskDelay(1);
      continue;
    }
    if(vd.mc){   // MC_DUAL_V1: hanya blok yang diterima yang digambar ulang (sama dengan jalur satu core)
      static int cm = 0;
      mcDrawFrame(vd.fb, vd.pal, vd.mask, vd.dma, cm);
      display.waitDMA();
      __atomic_store_n(&vd.busy, false, __ATOMIC_RELEASE);
      vTaskDelay(1);
      continue;
    }
    if(vd.hi){   // VID_RGB565_DUAL_V1
      int c565 = 0;
      for(int y = 0; y < VF_H; y += VF565_LINES)
        vid565Blit((const uint8_t*)(vd.fb565 + (size_t)y * VF_W), y, min((int)VF565_LINES, VF_H - y), vd.big, false, vd.dma, c565);
      display.waitDMA();
      __atomic_store_n(&vd.busy, false, __ATOMIC_RELEASE);
      vTaskDelay(1);
      continue;
    }
    if(!vd.big){   // VID_DUAL_V2: 256 warna ukuran 1:1 juga digambar di core kedua
      int c1 = 0;
      for(int y = 0; y < VF_H; y += 6){
        const int h = min(6, VF_H - y);
        const uint8_t* s8 = vd.fb + (size_t)y * VF_W;
        uint16_t* o = vd.dma[c1];
        for(int i = 0; i < h * VF_W; i++) o[i] = vd.pal[s8[i]];
        display.waitDMA();
        display.pushImageDMA(vd.gx, vd.gy + y, VF_W, h, (const lgfx::swap565_t*)o);
        c1 ^= 1;
      }
      display.waitDMA();
      __atomic_store_n(&vd.busy, false, __ATOMIC_RELEASE);
      vTaskDelay(1);
      continue;
    }
    const int ox = (display.width() - 480) / 2, oy = (display.height() - 300) / 2;
    int c = 0;
    for(int y = 0; y + 4 <= VF_H; y += 4){
      const uint8_t* src = vd.fb + (size_t)y * VF_W;
      uint16_t* o = vd.dma[c];
      for(int j = 0; j < 6; j++){
        const uint8_t* la = src + ra[j] * VF_W;
        const uint8_t* lb = src + rb[j] * VF_W;
        for(int x = 0; x < VF_W; x += 2){
          uint16_t a = __builtin_bswap16(vd.pal[la[x]]), b = __builtin_bswap16(vd.pal[la[x + 1]]);
          if(la != lb){ a = vidAvg(a, __builtin_bswap16(vd.pal[lb[x]])); b = vidAvg(b, __builtin_bswap16(vd.pal[lb[x + 1]])); }
          *o++ = __builtin_bswap16(a); *o++ = __builtin_bswap16(vidAvg(a, b)); *o++ = __builtin_bswap16(b);
        }
      }
      display.waitDMA();
      display.pushImageDMA(ox, oy + y * 3 / 2, 480, 6, (const lgfx::swap565_t*)vd.dma[c]);
      c ^= 1;
    }
    display.waitDMA();
    __atomic_store_n(&vd.busy, false, __ATOMIC_RELEASE);
    vTaskDelay(1);   // beri napas IDLE0 (watchdog)
  }
}
static void vdWait(){ while(__atomic_load_n(&vd.busy, __ATOMIC_ACQUIRE)) vTaskDelay(1); }
static bool vdStart(uint16_t* d0, uint16_t* d1){
  vd.busy = false; vd.hd = false; vd.dma[0] = d0; vd.dma[1] = d1;
  vd.fb = (uint8_t*)heap_caps_malloc((size_t)VF_W * VF_H, MALLOC_CAP_SPIRAM);
  if(!vd.fb) return false;
  if(xTaskCreatePinnedToCore(vdTask, "vidDraw", 4096, NULL, 1, &vd.task, 0) != pdPASS){ heap_caps_free(vd.fb); vd.fb = nullptr; return false; }
  return true;
}
static void vdSubmit(const uint8_t* fb, const uint16_t* pal, bool big, int gx, int gy){
  vdWait();   // frame sebelumnya belum selesai: tunggu, jangan buang
  display.clearClipRect();
  memcpy(vd.fb, fb, (size_t)VF_W * VF_H); memcpy(vd.pal, pal, sizeof vd.pal);
  vd.hd = false; vd.mc = false; vd.hi = false; vd.big = big; vd.gx = gx; vd.gy = gy;
  __atomic_store_n(&vd.busy, true, __ATOMIC_RELEASE);
  xTaskNotifyGive(vd.task);
}
static void vdSubmitMc(const uint8_t* fb, const uint16_t* pal, uint32_t mask){   // MC_DUAL_V1
  vdWait();
  display.clearClipRect();
  memcpy(vd.fb, fb, (size_t)VF_W * VF_H); memcpy(vd.pal, pal, sizeof vd.pal);
  vd.hd = false; vd.hi = false; vd.mc = true; vd.mask = mask;
  __atomic_store_n(&vd.busy, true, __ATOMIC_RELEASE);
  xTaskNotifyGive(vd.task);
}
// VID_RGB565_DUAL_V1: tukar buffer terima dengan buffer gambar (tanpa menyalin 128 KB)
static void vdSubmit565(uint16_t*& frame, bool big){
  vdWait();
  display.clearClipRect();
  uint16_t* t = vd.fb565; vd.fb565 = frame; frame = t;
  vd.hd = false; vd.mc = false; vd.hi = true; vd.big = big;
  __atomic_store_n(&vd.busy, true, __ATOMIC_RELEASE);
  xTaskNotifyGive(vd.task);
}
static void vdStop(){
  if(!vd.task) return;
  vdWait(); vTaskDelete(vd.task); vd.task = nullptr;
  heap_caps_free(vd.fb); vd.fb = nullptr;
  if(vd.fb565){ heap_caps_free(vd.fb565); vd.fb565 = nullptr; }
}

#include "mc_touch.h"   // MC_TOUCH_V1
static uint16_t doomLfxButtons(){
  if(mcFull()) return mcTouchButtons();
  if(emuSys == 3) return (int32_t)(vidBtnUntil - millis()) > 0 ? vidBtn : 0;   // VID_HUD_V1
  doomInput.update();
  uint16_t b = 0;
  if(doomInput.down(DoomButton::Up))     b |= BTN_UP;
  if(doomInput.down(DoomButton::Down))   b |= BTN_DOWN;
  if(doomInput.down(DoomButton::Left))   b |= BTN_LEFT;
  if(doomInput.down(DoomButton::Right))  b |= BTN_RIGHT;
  if(doomInput.down(DoomButton::A))      b |= BTN_FIRE;
  if(doomInput.down(DoomButton::B))      b |= BTN_USE;
  if(doomInput.down(DoomButton::Start))  b |= BTN_OK;      // tombol bulat OK = ENTER
  if(doomInput.down(DoomButton::Select)) b |= BTN_MENU;    // tombol pause = ESC (menu DOOM)
  const uint32_t e = doomExtKeys();
  if(e & DEXT_STRAFE_L) b |= BTN_SLEFT;
  if(e & DEXT_STRAFE_R) b |= BTN_SRIGHT;
  if(e & DEXT_RUN)      b |= BTN_RUN;
  if(e & DEXT_MAP)      b |= BTN_MAP;
  { const uint32_t now = millis();   // DOOM_QSAVE_V1
    if((int32_t)(doomQsUntil - now) > 0) b |= BTN_QSAVE;
    if((int32_t)(doomQlUntil - now) > 0) b |= BTN_QLOAD; }
  return b;
}

// Satu transaksi SPI slave: kirim frame INPUT (tombol), terima frame dari Luckfox.
// true = transaksi selesai dan lfxDrx terisi. false = belum ada master (timeout); transaksi tetap terpasang.
// WEB_S3_V1 -- sisi S3 untuk program `webview` di Luckfox (protokol: splweb.h, identik di dua sisi).
// Luckfox mengirim frame 'U' (GET <url> / ACK); S3 mengunduh halaman lewat WiFi ke PSRAM di task sendiri, lalu menempelkan
// satu potongan (<= 3800 byte) di ekor tiap frame INPUT. Semua keadaan protokol (lfxWebTx, lfxWebJob, ...) hanya disentuh dari
// task Doom/LFX (loop frame); task unduh hanya mengisi job miliknya. Hanya aktif selama layar main menjalankan webview (lfxWebOn).
#include "splweb.h"
#define LFX_WEB_CAP   (700u * 1024u)           // lebih kecil dari batas bawaan webview (-maxkb 768): halaman lebih besar dipotong
enum { LJ_RUN = 0, LJ_DONE = 1, LJ_ORPHAN = 2 };
struct LfxWebJob {
  uint8_t* buf; uint32_t len; uint16_t id; uint8_t status; bool taken;
  volatile uint8_t st;                          // LJ_*: yang membebaskan job = pihak yang terakhir menyentuhnya (lihat lfxWebJobDrop)
  char url[WEB_URLMAX + 1];
};
static bool          lfxWebOn = false;
static web_tx_t      lfxWebTx;
static LfxWebJob*    lfxWebJob = nullptr;      // permintaan sekarang (milik loop sampai dilepas)
static volatile bool lfxWebTaskRun = false;
static volatile uint32_t lfxWebTaskEnd = 0;    // millis() saat task unduh terakhir selesai (TCB statis perlu waktu dibersihkan)
static bool          lfxWebHaveLast = false;
static uint16_t      lfxWebLastId = 0;         // id GET terakhir yang sudah ditangani: GET yang diulang Luckfox diabaikan
static bool          lfxWebPend = false;
static uint16_t      lfxWebPendId = 0;
static char          lfxWebPendUrl[WEB_URLMAX + 1] EXT_RAM_BSS_ATTR;
static TaskHandle_t  lfxWebTaskH = NULL;
static StackType_t*  lfxWebStack = nullptr;
static StaticTask_t* lfxWebTCB = nullptr;

static void lfxWebJobFree(void* vj){   // void*: prototipe otomatis Arduino muncul sebelum struct LfxWebJob
  LfxWebJob* j = (LfxWebJob*)vj;
  if(!j) return;
  if(j->buf) heap_caps_free(j->buf);
  heap_caps_free(j);
}
// Dilepas dari sisi loop. Task unduh yang masih jalan membebaskan job-nya sendiri begitu selesai (tidak ada yang menunggu).
static void lfxWebJobDrop(void* vj){
  LfxWebJob* j = (LfxWebJob*)vj;
  if(!j) return;
  if(__atomic_exchange_n(&j->st, (uint8_t)LJ_ORPHAN, __ATOMIC_ACQ_REL) == LJ_DONE) lfxWebJobFree(j);
}

// Penampung unduhan: menulis langsung ke buffer job. Kembalian < panjang membuat HTTPClient berhenti (halaman dipotong).
class LfxWebSink : public Stream {
 public:
  LfxWebJob* j = nullptr;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* p, size_t n) override {
    if(__atomic_load_n(&j->st, __ATOMIC_ACQUIRE) == LJ_ORPHAN) return 0;     // dibatalkan (pindah halaman / keluar)
    const uint32_t room = LFX_WEB_CAP - j->len;
    const size_t k = n < room ? n : room;
    if(k){ memcpy(j->buf + j->len, p, k); j->len += (uint32_t)k; }
    return k;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
};

static void lfxWebTaskFunc(void* arg){
  LfxWebJob* j = (LfxWebJob*)arg;
  uint8_t st = WS_NET;
  if(WiFi.status() == WL_CONNECTED){
    nasaWaitForHeap();                                          // beri RAM internal waktu lega sebelum TLS (pola app Browser/Cuaca)
    WiFiClientSecure sc; WiFiClient pc;                         // dibuat SEBELUM http supaya hidup lebih lama dari HTTPClient
    HTTPClient http; http.setTimeout(10000); http.setConnectTimeout(10000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("Mozilla/5.0 (RenPhone; ESP32-S3) TextBrowser/1.0");
    http.addHeader(RPTR("Accept"), "text/html,text/plain;q=0.9,*/*;q=0.5");
    http.addHeader("Accept-Language", "id,en;q=0.8");
    bool began = false;
    if(!strncasecmp(j->url, "https://", 8)){ sc.setInsecure(); sc.setTimeout(10000); began = http.begin(sc, j->url); }
    else if(!strncasecmp(j->url, "http://", 7)){ pc.setTimeout(10000); began = http.begin(pc, j->url); }
    if(began){
      const int code = http.GET();
      if(code == HTTP_CODE_OK){
        LfxWebSink sink; sink.j = j;
        http.writeToStream(&sink);                              // chunked dan tanpa Content-Length ditangani HTTPClient
        st = j->len ? WS_OK : WS_NET;                           // sampai batas LFX_WEB_CAP: halaman terpotong tetap ditampilkan
      } else if(code > 0) st = WS_HTTP;
      http.end();
    }
  }
  j->status = st;
  if(__atomic_exchange_n(&j->st, (uint8_t)LJ_DONE, __ATOMIC_ACQ_REL) == LJ_ORPHAN) lfxWebJobFree(j);   // tidak boleh menyentuh j lagi
  lfxWebTaskEnd = millis();
  lfxWebTaskRun = false;
  lfxWebTaskH = NULL;
  vTaskDelete(NULL);
}

static void lfxWebStartJob(uint16_t id, const char* url){
  LfxWebJob* j = (LfxWebJob*)heap_caps_calloc(1, sizeof(LfxWebJob), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(j) j->buf = (uint8_t*)heap_caps_malloc(LFX_WEB_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!j || !j->buf || !nasaHeapReadyForTask()){ lfxWebJobFree(j); web_tx_fail(&lfxWebTx, id, WS_BUSY); return; }
  j->id = id; strlcpy(j->url, url, sizeof j->url);
  lfxWebJob = j; lfxWebTaskRun = true;
  if(createTaskPsramStack(lfxWebTaskFunc, "lfxWeb", 16384, j, &lfxWebStack, &lfxWebTCB, &lfxWebTaskH, 0) != pdPASS){
    lfxWebTaskRun = false; lfxWebJob = nullptr; lfxWebJobFree(j);
    web_tx_fail(&lfxWebTx, id, WS_BUSY);
  }
}
static void lfxWebTryStart(){                                   // satu unduhan pada satu waktu (TLS berat di RAM internal)
  if(!lfxWebPend || lfxWebTaskRun || millis() - lfxWebTaskEnd < 80) return;
  lfxWebPend = false;
  lfxWebStartJob(lfxWebPendId, lfxWebPendUrl);
}
// Dipanggil tiap kali satu transaksi INPUT dipasang: ambil hasil unduhan yang baru selesai, lepas memori setelah terkirim semua.
static void lfxWebPoll(){
  LfxWebJob* j = lfxWebJob;
  if(j && !j->taken && __atomic_load_n(&j->st, __ATOMIC_ACQUIRE) == LJ_DONE){
    j->taken = true;
    if(j->status == WS_OK && j->len) web_tx_begin(&lfxWebTx, j->buf, j->len, j->id);
    else web_tx_fail(&lfxWebTx, j->id, j->status ? j->status : (uint8_t)WS_NET);
  }
  if(j && j->taken && !lfxWebTx.active){ lfxWebJobDrop(j); lfxWebJob = nullptr; }
  lfxWebTryStart();
}
// Frame 'U' dari Luckfox (payload p, panjang len).
static void lfxWebRequest(const uint8_t* p, uint16_t len){
  web_req_t r;
  if(!web_parse_req(p, len, &r)) return;
  if(r.op == WOP_ACK){ web_tx_ack(&lfxWebTx, r.id, r.ack); return; }
  if(r.op == WOP_CANCEL){ if(lfxWebHaveLast && r.id == lfxWebLastId){ lfxWebTx.active = 0; lfxWebPend = false; } return; }
  if(r.op != WOP_GET) return;
  if(lfxWebHaveLast && r.id == lfxWebLastId) return;            // Luckfox mengulang GET sampai potongan pertama tiba
  lfxWebHaveLast = true; lfxWebLastId = r.id;
  lfxWebTx.active = 0;                                          // permintaan lama (bila ada) dibatalkan
  lfxWebJobDrop(lfxWebJob); lfxWebJob = nullptr;
  lfxWebPend = false;
  char url[WEB_URLMAX + 1]; memcpy(url, r.url, r.urllen); url[r.urllen] = 0;
  if(strncasecmp(url, "http://", 7) && strncasecmp(url, "https://", 8)){ web_tx_fail(&lfxWebTx, r.id, WS_NET); return; }
  if(!wifiConnected){ web_tx_fail(&lfxWebTx, r.id, WS_NET); return; }
  lfxWebPend = true; lfxWebPendId = r.id; strlcpy(lfxWebPendUrl, url, sizeof lfxWebPendUrl);
  lfxWebTryStart();
}
static void lfxWebStop(){
  lfxWebOn = false; lfxWebTx.active = 0; lfxWebPend = false; lfxWebHaveLast = false;
  lfxWebJobDrop(lfxWebJob); lfxWebJob = nullptr;
}

// LFX_PIPE_V1: memasang satu transaksi (rx = buffer terima). Dipisah dari doomLfxXfer supaya transaksi berikutnya bisa dipasang
// SEBELUM paket sekarang diproses (pipeline).
static bool doomLfxArm(uint16_t buttons, uint16_t fps, uint8_t* rx){
  static spi_slave_transaction_t t;
  static uint16_t seq = 0;
  {
    sl_put16(lfxDtx + SL_HDR, buttons); sl_put16(lfxDtx + SL_HDR + 2, fps); sl_put32(lfxDtx + SL_HDR + 4, 0);
    {   // DOOM_LFX_SPARSE_MOUSE_V1: dx + kemampuan (len 12); Luckfox lama hanya membaca 8 byte pertama
      int32_t d = __atomic_exchange_n(&doomMouseAcc, 0, __ATOMIC_RELAXED);
      if(d > 32767) d = 32767; else if(d < -32768) d = -32768;
      sl_put16(lfxDtx + SL_HDR + 8, (uint16_t)(int16_t)d); sl_put16(lfxDtx + SL_HDR + 10, DOOM_LFX_CAPS | (vidDualNow ? 8 : 0) | (sgHdCap ? VTX_CAP_HD | VTX_CAP_HDRECT | VTX_CAP_HDRLE | VTX_CAP_HDAQC | VTX_CAP_HDTQ : 0) | (agpuRun && !sgFloor ? VTX_CAP_NOFLOOR : 0));
    }
    // VID_AUDIO_V1: [12..15] jam audio ms, [16] segmen, [17] output
    sl_put32(lfxDtx + SL_HDR + 12, vidAudOut ? vidAudClock(vidAudOut) : 0);
    lfxDtx[SL_HDR + 16] = vidAudGen; lfxDtx[SL_HDR + 17] = (uint8_t)(vidAudOut ? vidAudOut : (doomPcmOn ? 3 : 0));   // 3 = PCM Doom (LFX_SND_V1)
    { const uint32_t xe = doomExtKeys();   // WPN_BTN_V1: tombol senjata dulu tidak pernah sampai ke Luckfox
      lfxDtx[SL_HDR + 18] = (uint8_t)(((xe & DEXT_WPN_PREV) ? 1 : 0) | ((xe & DEXT_WPN_NEXT) ? 2 : 0)
        | (((int32_t)(doomRecUntil - millis()) > 0) ? 4 : 0) | (((int32_t)(doomShotUntil - millis()) > 0) ? 8 : 0) | (doomLfxSwapRB ? 16 : 0)); }   // REC_LFX_V1
    lfxDtx[SL_HDR + 19] = emuSys == 5 ? (uint8_t)(j2meKey[0] ? j2meKey[0] : j2meKey[1]) : ((int32_t)(mcSlotUntil - millis()) > 0) ? mcSlotPick : 0;   /* J2ME_LFX_V1 */   // MC3_V1: pulsa, bukan nilai tetap
    { int32_t dy = __atomic_exchange_n(&mcLookY, 0, __ATOMIC_RELAXED); sl_put16(lfxDtx + SL_HDR + 20, (uint16_t)(int16_t)constrain(dy, -32768, 32767)); }
    {   // MC_TOUCHMENU_V1: ketukan layar terakhir di byte 22..25 (x, y | seq << 10). Harus sebelum potongan web di bawah, yang memakai byte 22.. dan len-nya sendiri.
      const uint8_t ts = __atomic_load_n(&mcTapSeq, __ATOMIC_ACQUIRE);
      sl_put16(lfxDtx + SL_HDR + 22, mcTapX); sl_put16(lfxDtx + SL_HDR + 24, (uint16_t)((mcTapY & 0x3FF) | ((uint16_t)ts << 10)));
    }
    uint16_t wl = 0;   // WEB_S3_V1: satu potongan halaman web di ekor frame INPUT (Luckfox lama hanya membaca 22 byte pertama)
    if(lfxWebOn){ lfxWebPoll(); wl = web_tx_next(&lfxWebTx, lfxDtx + SL_HDR); }
    const uint16_t gl = (agpuRun && gpuFrameFn) ? gpuFrameFn(lfxDtx + SL_HDR, buttons) : 0;   // AGPU_GAME_V1
    sl_seal(lfxDtx, SL_T_INPUT, 0, ++seq, 0, gl ? gl : wl ? wl : 26);   // MC_TOUCHMENU_V1: 26 (dulu 22); Luckfox lama hanya membaca 22 byte pertama
    memset(&t, 0, sizeof t);
    t.length = SL_FRAME * 8; t.tx_buffer = lfxDtx; t.rx_buffer = rx;
    if(spi_slave_queue_trans(SPI3_HOST, &t, 0) != ESP_OK) return false;
    lfxArmed = true;
#if DOOM_LFX_PROF
    if(dlpGapOn){ const uint32_t g = micros() - dlpReap; dlp.gap += g; if(g > dlp.gapMax) dlp.gapMax = g; dlpGapOn = false; }
#endif
  }
  return true;
}
static bool doomLfxXfer(uint16_t buttons, uint16_t fps, uint32_t ms){
  if(!lfxArmed && !doomLfxArm(buttons, fps, lfxDrx)) return false;
  DLP_T(const uint32_t w0 = micros();)
  const bool ok = lfxReap(ms);
#if DOOM_LFX_PROF
  if(ok){ dlpReap = micros(); dlpGapOn = true; dlp.xfer += dlpReap - w0; }
#endif
  return ok;
}

// Menulis perintah main. true = terkirim. Setelah ini splfsd bisa berhenti kapan saja: JANGAN ada RPC file lagi.
static bool doomLfxSendPlay(){
  if(emuSys == 3){                                         // VID_LFX_V1: baris 1 = path video, baris 2 = detik mulai
    lfxSD.mkdir("/.update"); lfxSD.remove("/.update/MP4.tmp");
    File v = lfxSD.open("/.update/MP4.tmp", "w");
    if(!v) return false;
    File cap = lfxSD.open("/.update/vcache.ok");   // VID_SWITCH_V1
    vidModeOk = cap && cap.readStringUntil('\n').toInt() >= 4;
    if(cap) cap.close();
    v.print(emuRom); v.print("\n"); v.print((unsigned)vidStartNext); v.print(vidModeNext == 1 ? "\n256\n" : vidModeNext == 2 ? "\n565\n" : "\n");
    vidStartNext = 0; vidModeNext = 0; v.close();
    return lfxSD.rename("/.update/MP4.tmp", "/.update/MP4");
  }
  if(emuSys == 4 && agpuRun){   // AGPU_APP_V1
    lfxSD.mkdir("/.update");
    File g = lfxSD.open("/.update/AGPU", "w");
    if(!g) return false;
    g.print(agpuPick); g.print("\n"); g.close();   // AGPU_PICK_V1
    return true;
  }
  if(emuSys == 4){                                         // MC_APP_V1: baris 1 = skala render (1 tajam, 2 ringan)
    lfxSD.mkdir("/.update"); lfxSD.remove("/.update/MC.tmp");
    File m = lfxSD.open("/.update/MC.tmp", "w");
    if(!m) return false;
    m.print(mcDetail ? "1\n" : "2\n"); m.close();
    return lfxSD.rename("/.update/MC.tmp", "/.update/MC");
  }
  if(emuSys){                                              // EMU_LFX_V1: baris 1 = sistem, baris 2 = ROM
    lfxSD.mkdir("/.update"); lfxSD.remove("/.update/EMU.tmp");
    File e = lfxSD.open("/.update/EMU.tmp", "w");
    if(!e) return false;
    e.print(emuSys == 1 ? "gba\n" : emuSys == 5 ? "j2me\n" : emuSys == 6 ? "ps1\n" : "nes\n");   /* J2ME_LFX_V1 */ e.print(emuRom); e.print("\n"); e.close();
    return lfxSD.rename("/.update/EMU.tmp", "/.update/EMU");
  }
  String name = doomWadSel ? String(doomWadSel) : String("/doom1.wad");
  if(name.startsWith("/")) name = name.substring(1);
  lfxSD.mkdir("/.update");
  lfxSD.remove("/.update/PLAY.tmp");
  File f = lfxSD.open("/.update/PLAY.tmp", "w");   // tulis ke .tmp lalu rename: updater.sh tidak pernah membaca file setengah jadi
  if(!f) return false;
  f.print(name); f.print("\n");
  f.close();
  return lfxSD.rename("/.update/PLAY.tmp", "/.update/PLAY");
}

// VID_HALUS_V1: rata-rata dua warna RGB565, dan loading video = 3 komet (boot_loader_core.h) + ikon play.
static inline uint16_t vidAvg(uint16_t a, uint16_t b){ return (uint16_t)(((a & 0xF7DE) >> 1) + ((b & 0xF7DE) >> 1) + (a & b & 0x0821)); }
static void vidLoaderDraw(LGFX_Sprite& g, float t, bool play = true){   // LFX_LOADER_V1: play = false -> cincin komet saja
  BlParams p; blParams(t, p);
  const uint16_t c0 = bootRGB(250,62,4), c1 = bootRGB(255,205,185);
  const float fade = t < 0.3f ? t / 0.3f : 1.0f;
  g.fillSprite(0x0000);
  for(int y = -BL_EXT; y <= BL_EXT; y++) for(int x = -BL_EXT; x <= BL_EXT; x++){
    float m; const float a = blPixel((float)x, (float)y, p, &m) * fade;
    if(a > 0.01f) g.drawPixel(BL_EXT + x, BL_EXT + y, lerpColor565(0x0000, lerpColor565(c0, c1, m), a));
  }
  if(play) g.fillTriangle(BL_EXT - 3, BL_EXT - 5, BL_EXT - 3, BL_EXT + 5, BL_EXT + 5, BL_EXT, lerpColor565(0x0000, 0xFFFF, fade));
}

// true = sempat menampilkan frame. err terisi bila ada yang perlu dilaporkan ke layar.
#ifndef DOOM_LFX_SWAP_RB
#define DOOM_LFX_SWAP_RB 0   // DOOM_LFX_COLOR_V1
#endif
#ifndef DOOM_LFX_FPS_HUD
#define DOOM_LFX_FPS_HUD 1
#endif
// VID_RGB565_V1: gambar satu paket video 16-bit (maks 6 baris 320 px) langsung dari buffer terima.
static void vid565Blit(const uint8_t* s8, int y, int n, bool big, bool hud, uint16_t** dmab, int& c){
  const uint16_t* src = (const uint16_t*)s8;
  const bool sw = doomLfxSwapRB;
  auto px = [sw](uint16_t v) -> uint16_t { return sw ? (uint16_t)(((v & 0x1F) << 11) | (v & 0x07E0) | (v >> 11)) : v; };
  if(!big){
    const int GX = DOOM_VIEWPORT_X, GY = DOOM_VIEWPORT_Y;
    const int vh = hud ? min(n, (int)(display.height() - VID_HUD_H - (GY + y))) : n;
    if(vh <= 0) return;
    uint16_t* o = dmab[c];
    for(int i = 0; i < vh * VF_W; i++) o[i] = __builtin_bswap16(px(src[i]));
    display.waitDMA();
    display.pushImageDMA(GX, GY + y, VF_W, vh, (const lgfx::swap565_t*)o);
    c ^= 1;
    return;
  }
  const int ox = (display.width() - 480) / 2, oy = (display.height() - 300) / 2;   // 1,5x
  const int limit = hud ? display.height() - VID_HUD_H : display.height();
  const int end = (y + n) * 3 / 2;
  for(int dy = y * 3 / 2; dy < end; ){
    const int h = min(min(8, end - dy), limit - (oy + dy));   // 8 x 480 = pas satu buffer DMA
    if(h <= 0) break;
    uint16_t* o = dmab[c];
    for(int j = 0; j < h; j++){
      const int d = dy + j, r = d * 2 / 3 - y;
      const uint16_t* la = src + r * VF_W;
      const uint16_t* lb = (d % 3 == 1 && r + 1 < n) ? la + VF_W : la;
      for(int x = 0; x < VF_W; x += 2){
        uint16_t a = px(la[x]), b = px(la[x + 1]);
        if(la != lb){ a = vidAvg(a, px(lb[x])); b = vidAvg(b, px(lb[x + 1])); }
        *o++ = __builtin_bswap16(a); *o++ = __builtin_bswap16(vidAvg(a, b)); *o++ = __builtin_bswap16(b);
      }
    }
    display.waitDMA();
    display.pushImageDMA(ox, oy + dy, 480, h, (const lgfx::swap565_t*)dmab[c]);
    c ^= 1;
    dy += h;
  }
}

static bool doomLfxRun(String& err){
  const int GX = DOOM_VIEWPORT_X, GY = DOOM_VIEWPORT_Y;
  // DOOM_LFX_RAM_V1: SysMem memegang satu blok kontigu internal selagi HP idle (dihitung "tersedia" oleh HWmonitor),
  // tetapi heap_caps_malloc langsung tidak melewati SysMem -> alokasi gagal padahal HWmonitor menunjukkan blok besar.
  // Lepas cadangan dulu, lalu coba sampai 3x (heap bisa bergeser sebentar setelah WiFi/TLS selesai).
  smHoldRelease();
  uint8_t*  fb = nullptr;
  uint16_t* dmab[2] = { nullptr, nullptr };
  for(int attempt = 0; attempt < 3; attempt++){
    if(!fb) fb = (uint8_t*)heap_caps_calloc(1, (size_t)VF_W * VF_H, MALLOC_CAP_SPIRAM);
    if(!dmab[0]) dmab[0] = (uint16_t*)heap_caps_malloc((size_t)VF_W * VF_LINES * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if(!dmab[1]) dmab[1] = (uint16_t*)heap_caps_malloc((size_t)VF_W * VF_LINES * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if(fb && dmab[0] && dmab[1]) break;
    vTaskDelay(pdMS_TO_TICKS(120));
  }
  static uint16_t pal[256];
  static uint16_t palx[256];   // DOOM_LFX_COLOR_V1: palet siap tampil (R/B sudah ditukar)
  bool played = false;
  doomLfxSwapRB = (DOOM_LFX_SWAP_RB != 0);                 // DOOM_LFX_RB_TOGGLE_V1: bawaan build, lalu timpa dgn pilihan tersimpan
  doomLfxRecOn = false; doomShotOkUntil = 0; doomRecUntil = doomShotUntil = 0;   // REC_LFX_V1
  { Preferences pr; if(pr.begin("ui", true)){ int v = pr.getInt("doomrb", -1); pr.end(); if(v >= 0) doomLfxSwapRB = (v != 0); } }
  { Preferences pr; if(pr.begin("ui", true)){ gameBig = pr.getInt("gamebig", 1) != 0; pr.end(); } }   // GAME_SIZE_V1
  gameResize = false;
  doomRbDirty = false; doomLfxMode = true;
  // LFX_PIPE_V1: pipeline hanya bila file .update/pipe ada (dibaca SEBELUM perintah main ditulis, splfsd masih hidup).
  bool pipeOn = false; uint8_t* rxb[2] = { lfxDrx, nullptr }; int rcur = 0;
  const bool dualFlag = !lfxSD.exists("/.update/nodual");   // VID_DUAL_DEF_V1: bawaan aktif
  if((emuSys == 3 || agpuRun) && !lfxSD.exists("/.update/nopipe")){   // LFX_PIPE_DEF_V1: bawaan aktif | AGPU_PIPE_V1
    if(!lfxDrx2) lfxDrx2 = (uint8_t*)heap_caps_calloc(1, SL_FRAME, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if(lfxDrx2){ rxb[1] = lfxDrx2; pipeOn = true; }
  }
  DLP_T(memset(&dlp, 0, sizeof dlp); dlpT0 = micros(); dlpGapOn = false;)

  if(!fb || !dmab[0] || !dmab[1]){
    char m[128];
    snprintf(m, sizeof m, RPTR("RAM tidak cukup untuk layar DOOM.\nfb:%s dma:%s | blok int %uK, psram %uK"),
             fb ? "ok" : RPTR("GAGAL"), (dmab[0] && dmab[1]) ? "ok" : RPTR("GAGAL"),
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) / 1024),
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024));
    err = m;
  }
  else if(!doomLfxSendPlay())     err = RPTR("Gagal mengirim perintah ke Luckfox.");
  else {
    sl_crc_init();
    if(lfxArmed) lfxReap(50);                   // buang transaksi RPC sisa (bila ada)
    display.startWrite();
    display.fillScreen(TFT_BLACK);
    doomDrawOverlay();                          // tombol di margin hitam (frame tidak menyentuh area itu)
    LGFX_Sprite vidSpr(&display);   // VID_HALUS_V1
    bool vidSprOk = false;
    { vidSpr.setPsram(true); vidSpr.setColorDepth(16); vidSprOk = vidSpr.createSprite(2 * BL_EXT + 1, 2 * BL_EXT + 1) != nullptr; }   // LFX_LOADER_V1: semua program, bukan hanya video
    display.setTextColor(TFT_WHITE);
    if(vidSprOk){
      display.setTextSize(1);
      { const char* cap = emuSys == 3 ? RPTR("Memuat video") : RPTR("Menjalankan di Luckfox");   // LFX_LOADER_V1
        display.setCursor((display.width() - display.textWidth(cap)) / 2, display.height() / 2 + BL_EXT + 14); display.print(cap); }
    } else {
      display.setTextSize(2);
      display.setCursor(GX + 20, GY + 88); display.print(RPTR("Menjalankan di Luckfox..."));
    }

    vf_rx_t rx = {};
    const uint32_t t0 = millis();
    uint32_t tLast = t0, tFps = t0, tLog = t0, frames = 0;
    uint16_t shown = 0;
    bool havePal = false, toastOn = false;
    int c = 0;

    const bool vidCap = emuSys == 3 && display.width() >= 480 && display.height() >= 320;   // VID_HUD_V1
    if(vidCap){ Preferences pr; if(pr.begin("ui", true)){ vidBigPref = pr.getInt("vidbig", 1) != 0; pr.end(); } }   // VID_FIT_V1
    bool vidBig = vidCap && vidBigPref;
    bool hudOn = false, hudPause = false;
    vidPaused = false; vidDone = false; vidBtnUntil = 0; vidHudUntil = 0;
    vidLocked = false; vidHidden = false; vidPendAt = 0; vidSpd = 2; vidDrag = -1; vidSlide = 0; vidPosMs = 0; vidDurMs = 0; uint32_t hudSec = 0;
    vidFpsOk = false; vidFpsSel = vidFpsReal = vidFpsEff = 0; vidFpsHold = 0;
    LGFX_Sprite pnl(&display); pnl.setPsram(true); pnl.setColorDepth(16);
    const bool pnlOk = emuSys == 3 && pnl.createSprite(display.width(), VID_HUD_H);
    const bool mcDual = mcFull() && !lfxSD.exists("/.update/nogamedual");   // MC_DUAL_V1: bawaan aktif
    const bool dualOn = (vidCap || mcDual) && dualFlag && vdStart(dmab[0], dmab[1]);   // VID_DUAL_V1
    uint32_t mcMask = 0;
    mcViewReset();   // MC_VIEW_V1
    // AGPU_HD_V1: tampilan Penuh di AGPU minta frame 480x320 (matikan dengan file .update/nohd)
    if((agpuRun || (emuSys == 4 && mcGpu && !lfxWebOn)) && !sgNoHd && mcView == 0 && mcFull()) sgHdFb = (uint8_t*)ps_malloc((size_t)VFH_W * VFH_H);
    sgHdCap = sgHdFb != nullptr;
    sgHdShow = (sgHdCap && dualOn) ? (uint8_t*)ps_malloc((size_t)VFH_W * VFH_H) : nullptr;   // AGPU_DUAL_V1 (null = satu core)
    uint16_t* hiFb = nullptr;   // VID_RGB565_DUAL_V1: dialokasikan saat paket 16-bit pertama datang
    vidDualNow = false;
    while(!doomStopRequested){
      const uint16_t btn = doomLfxButtons();
      if(vidResize){   // VID_FIT_V1: ganti ukuran tampilan video
        vdWait(); vidResize = false; vidBig = vidCap && vidBigPref; hudOn = false;
        { Preferences pr; if(pr.begin("ui", false)){ pr.putInt("vidbig", vidBigPref ? 1 : 0); pr.end(); } }
        display.waitDMA(); display.fillScreen(TFT_BLACK); doomDrawOverlay();
      }
      if(gameResize){ gameResize = false; display.waitDMA(); display.fillScreen(TFT_BLACK); doomDrawOverlay(); }   // GAME_SIZE_V1
      if(emuSys == 3){
        if(vidPendAt && (int32_t)(millis() - vidPendAt) >= 0){ vidPendAt = 0; vidHidden = false; vidHudUntil = millis() + 3500; vidDirty = true; }
        const bool want = !vidHidden && (vidPaused || (int32_t)(vidHudUntil - millis()) > 0);
        const bool redraw = want && (!hudOn || hudPause != vidPaused || vidDirty || hudSec != vidPosMs / 1000);
        if(redraw || (!want && hudOn)){
          vdWait();   // VID_DUAL_V1
          const int hy = display.height() - VID_HUD_H;
          hudOn = want; hudPause = vidPaused; hudSec = vidPosMs / 1000; vidDirty = false;
          display.waitDMA();
          if(want && pnlOk){ vidPanelDraw(pnl); pnl.pushSprite(0, hy); vidExtraDraw(); }
          else { display.fillScreen(TFT_BLACK); doomDrawOverlay(); }
        }
      }
      const bool armed = doomBackArmed();
      if(armed != toastOn && !mcFull()){                     // toast "Ketuk Back lagi" di margin atas
        toastOn = armed;
        vdWait();   // VID_DUAL_V1
        const int tw = 196, th = 22, tx = (display.width() - tw) / 2;
        display.waitDMA();
        display.fillRect(tx, 8, tw, th, armed ? 0x4208 : TFT_BLACK);
        if(armed){ display.setTextSize(1); display.setTextColor(TFT_WHITE); display.setCursor(tx + 8, 16); display.print(RPTR("Ketuk Back lagi untuk keluar")); }
      }
      if(emuSys == 3 && played && !vidPaused && millis() - tLast > 6000){ vidDone = true; break; }   // VID_END_V1
      if(!played && vidSprOk){   // VID_HALUS_V1
        static uint32_t ldAt = 0;
        if(millis() - ldAt >= 16){
          ldAt = millis();
          vidLoaderDraw(vidSpr, (float)(ldAt - t0) / 1000.0f, emuSys == 3);   // LFX_LOADER_V1
          display.waitDMA();
          vidSpr.pushSprite(display.width() / 2 - BL_EXT, display.height() / 2 - BL_EXT);
        }
      }
      if(!played && !vidSprOk){   // VID_LOAD_V1
        static uint32_t spinAt = 0;
        if(millis() - spinAt >= 90){
          spinAt = millis();
          static const int8_t px[8] = { 0, 14, 20, 14, 0, -14, -20, -14 };
          static const int8_t py[8] = { -20, -14, 0, 14, 20, 14, 0, -14 };
          const int head = (spinAt / 90) % 8, cx = display.width() / 2, cy = GY + 50;
          display.waitDMA();
          for(int i = 0; i < 8; i++){
            const int age = (head - i + 8) % 8;
            display.fillCircle(cx + px[i], cy + py[i], 4, age == 0 ? TFT_WHITE : age < 3 ? 0x8410 : 0x2104);
          }
        }
      }
      const uint8_t* rxf = lfxDrx;              // paket yang akan diproses
      bool got;
      if(pipeOn){                               // LFX_PIPE_V1: pasang transaksi berikutnya SEBELUM memproses paket ini
        if(!lfxArmed && !doomLfxArm(btn, (btn & (BTN_QSAVE|BTN_QLOAD)) ? vidVal : shown, rxb[rcur])) got = false;
        else {
          DLP_T(const uint32_t w0 = micros();)
          got = lfxReap((!played && vidSprOk) ? 16 : 100);
          if(got){
            DLP_T(dlpReap = micros(); dlpGapOn = true; dlp.xfer += dlpReap - w0;)
            rxf = rxb[rcur]; rcur ^= 1;
            doomLfxArm(btn, (btn & (BTN_QSAVE|BTN_QLOAD)) ? vidVal : shown, rxb[rcur]);  // gagal pun tidak apa: lfxArmed false -> dipasang lagi di putaran berikutnya
          }
        }
      } else got = doomLfxXfer(btn, (btn & (BTN_QSAVE|BTN_QLOAD)) ? vidVal : shown, (!played && vidSprOk) ? 16 : 100);
      if(!got){
        const uint32_t now = millis();
        if(!played && now - t0 > DOOM_LFX_START_MS){
          err = emuSys == 4 ? RPTR("Minecraft tidak mengirim gambar.\nCek: Update Luckfox sudah dijalankan\n(program mc terpasang), kabel SPI.") : emuSys ? RPTR("Emulator tidak mengirim gambar.\nCek: Update Luckfox sudah dijalankan\ndan file ROM tidak rusak.") : RPTR("Luckfox tidak mengirim gambar.\nCek: program doom ada di /userdata,\nupdater.sh versi baru, kabel SPI/HS."); break;
        }
        if(emuSys == 3 && played && vidPaused) continue;
        if(emuSys == 3 && played && now - tLast > DOOM_LFX_LOST_MS){ vidDone = true; break; }
        if(played && now - tLast > DOOM_LFX_LOST_MS){ err = emuSys == 4 ? RPTR("Minecraft di Luckfox berhenti.") : emuSys ? RPTR("Emulator di Luckfox berhenti.") : RPTR("DOOM di Luckfox sudah selesai."); break; }
        continue;
      }
      sl_hdr_t h;
      DLP_T(uint32_t tq = micros();)
      const int ropen = sl_open(rxf, &h);
      DLP_T(dlp.open += micros() - tq;)
      if(ropen == SL_OK && h.type == SL_T_WREQ){ if(lfxWebOn) lfxWebRequest(rxf + SL_HDR, h.len); tLast = millis(); continue; }   // WEB_S3_V1
      if(ropen == SL_OK && emuSys == 3 && h.type == 'S' && h.len >= 8){   // VID_PANEL_V2: posisi & durasi
        vidPosMs = sl_get32(rxf + SL_HDR); vidDurMs = sl_get32(rxf + SL_HDR + 4); tLast = millis();
        if(h.len >= 14){   // VID_FPS_PICK_V1
          vidFpsOk = true;
          if((int32_t)(millis() - vidFpsHold) >= 0){ vidFpsSel = sl_get16(rxf + SL_HDR + 8); vidFpsReal = sl_get16(rxf + SL_HDR + 10); vidFpsEff = sl_get16(rxf + SL_HDR + 12); }
        }
        continue; }
      if(ropen == SL_OK && emuSys != 3 && doomPcmOn && h.type == 'A' && h.len > 2 && rxf[SL_HDR + 1] == (emuSys ? 2 : 1)){   // LFX_SND_V1 + EMU_SND_V1: format 1 = Doom PCM s16 mono 11025 Hz, 2 = GBA/NES 22050 Hz
        doomPcmPush((const int16_t*)(rxf + SL_HDR + 2), (h.len - 2) / 2); tLast = millis(); continue; }
      if(ropen == SL_OK && emuSys == 3 && h.type == 'A' && h.len >= 2){   // VID_AUDIO_V1
        const uint8_t* a = rxf + SL_HDR;
        tLast = millis();
        if(!vidAudOut) continue;
        if(h.flags != vidAudGen){                       // segmen baru (lompat/putar): kosongkan buffer
          if(!vidAudFresh){ vidAudClose(vidAudOut); vidAudOut = vidAudOpen(); }
          vidAudFresh = false; vidAudPaused = false; vidAudGen = h.flags;
          if(!vidAudOut) continue;
        }
        const bool p = (a[0] & 1) != 0;
        if(p != vidAudPaused){ vidAudPaused = p; vidAudPause(vidAudOut, p); }
        if(h.len > 2) musExtWrite(a + 2, h.len - 2);
        continue;
      }
      if(ropen == SL_OK && (h.type == SL_T_VIDEOHD || h.type == SL_T_VIDEORC || h.type == SL_T_VIDEORL || h.type == SL_T_VIDEOAQ || h.type == SL_T_VIDEOTQ)){   // AGPU_HD_V1
        if(!sgHdCap) continue;
        doomLfxMouseOK = (h.flags & DOOM_LFX_FLAG_MOUSE) != 0;
        doomLfxRecOn = (h.flags & 2) != 0; if(h.flags & 4) doomShotOkUntil = millis() + 1500;
        tLast = millis();
        if(!sgHdShow) vdWait();   // AGPU_DUAL_V1: mode dual tidak menunggu di sini
        if(!played){ vdWait(); played = true; doomPlaying = true; display.fillScreen(TFT_BLACK); doomDrawOverlay(); toastOn = false; display.clearClipRect(); }
        static uint32_t profUs = 0, profN = 0;   // AGPU_PROF_V1
        const uint32_t profT = micros();
        const bool akhir = sgHdPacket(rxf + SL_HDR, h.len, h.type != SL_T_VIDEOHD, h.type == SL_T_VIDEORL, h.type == SL_T_VIDEOAQ, h.type == SL_T_VIDEOTQ, pal, palx, doomLfxSwapRB, dmab, c);
        const uint32_t pakaiUs = micros() - profT;
        profUs += pakaiUs;
        {   // GULIR_PROF_V1: rata-rata tiap 500 ms untuk layar tes scroll
          static uint32_t acc = 0, fr = 0, t0 = 0;
          acc += pakaiUs;
          if(akhir){
            fr++;
            if(millis() - t0 >= 500){
              const uint32_t lain = sgWaitAcc + sgDrawAcc;
              sgStDec = (uint16_t)((acc > lain ? acc - lain : 0) / fr / 100);
              sgStWait = (uint16_t)(sgWaitAcc / fr / 100);
              sgStLcd = (uint16_t)(sgLcdUs / 100);
              sgStDual = sgHdShow ? 1 : 0;
              acc = 0; fr = 0; sgWaitAcc = 0; sgDrawAcc = 0; t0 = millis();
            }
          }
        }
        if(akhir){
          profN++;
          havePal = true; frames++;
          const uint32_t now = millis();
          if(now - tFps >= 1000){ shown = (uint16_t)(frames * 1000UL / (now - tFps)); frames = 0; tFps = now; }
          if(now - tLog >= 5000){ Serial.printf("[agpu-hd] %u fps, core-spi=%.1f ms/frame, lcd=%.1f ms (%s)\n", (unsigned)shown, profUs / 1000.0f / profN, sgLcdUs / 1000.0f, sgHdShow ? "dual" : "satu core"); profUs = 0; profN = 0; tLog = now; }
        }
        continue;
      }
      const bool hi = ropen == SL_OK && emuSys == 3 && h.type == SL_T_VIDEO565;   // VID_RGB565_V1
      if(emuSys == 3 && ropen == SL_OK && (hi || h.type == SL_T_VIDEO) && vidHiNow != hi){ vidHiNow = hi; vidDirty = true; }
      if(ropen != SL_OK || (h.type != SL_T_VIDEO && !hi) || h.len < VF_HDR) continue;   // NOP / sisa frame RPC / rusak
      doomLfxMouseOK = (!emuSys || emuSys == 4) && (h.flags & DOOM_LFX_FLAG_MOUSE) != 0;   // DOOM_LFX_SPARSE_MOUSE_V1 (+ MC_APP_V1)
      doomLfxRecOn = (h.flags & 2) != 0; if(h.flags & 4) doomShotOkUntil = millis() + 1500;   // REC_LFX_V1
      const uint8_t* p = rxf + SL_HDR;
      const int idx = p[2], y = sl_get16(p + 4), n = sl_get16(p + 6);
      const bool last = (idx == (hi ? VF565_PKTS : VF_PKTS) - 1);
      if(hi){ if(idx >= VF565_PKTS || y != idx * VF565_LINES || n <= 0 || n > VF565_LINES || y + n > VF_H || h.len != VF_HDR + n * VF_W * 2) continue; }
      else if(idx >= VF_PKTS || y != idx * VF_LINES || n <= 0 || y + n > VF_H || h.len != VF_HDR + n * VF_W + (last ? 512 : 0)) continue;
      DLP_T(tq = micros();)
      if(!hi) vf_unpack(&rx, p, h.len, fb, pal);        // isi fb (+ palet di paket terakhir)
      if(last && !hi){
        havePal = true;
        for(int k = 0; k < 256; k++){
          uint16_t v = pal[k];
          if(doomLfxSwapRB) v = (uint16_t)(((v & 0x1F) << 11) | (v & 0x07E0) | (v >> 11));   // DOOM_LFX_RB_TOGGLE_V1 (runtime)
          palx[k] = __builtin_bswap16(v);
        }
      }
      DLP_T(dlp.unp += micros() - tq;)
      tLast = millis();
      if(!played){ played = true; doomPlaying = true; display.fillScreen(TFT_BLACK); doomDrawOverlay(); toastOn = false; }
      if(!hi && !havePal) continue;
      if(hi && dualOn){   // VID_RGB565_DUAL_V1: kumpulkan satu frame di PSRAM
        const size_t bytes = (size_t)VF_W * VF_H * 2;
        if(!hiFb) hiFb = (uint16_t*)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM);
        if(!vd.fb565) vd.fb565 = (uint16_t*)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM);
        if(hiFb && vd.fb565) memcpy(hiFb + (size_t)y * VF_W, p + VF_HDR, (size_t)n * VF_W * 2);
      }
      const bool mcUse = dualOn && mcDual;   // MC_DUAL_V1
      if(mcFull()) mcMask |= 1u << idx;
      const bool vdUse = mcUse || (dualOn && emuSys == 3 && !hudOn && (!hi || (hiFb && vd.fb565)));   // VID_DUAL_V1
      vidDualNow = vdUse;
      if(!vdUse){
      vdWait();
      if(hudOn) display.setClipRect(VID_SL_W, VID_TOP_H, display.width() - VID_SL_W, display.height() - VID_HUD_H - VID_TOP_H);
      else display.clearClipRect();
      // tampilkan 12 baris ini langsung (palet = dari frame sebelumnya bila belum datang; maks 1 frame telat)
      }
      DLP_T(tq = micros();)
      if(!vdUse) display.waitDMA();
      DLP_T(const uint32_t tw = micros(); dlp.dma += tw - tq;)
      uint16_t* d = dmab[c];
      const uint8_t* src = fb + (size_t)y * VF_W;
      if(mcUse){ if(last){ vdSubmitMc(fb, palx, mcMask); mcMask = 0; } }   // MC_DUAL_V1
      else if(vdUse){ if(last){ if(hi) vdSubmit565(hiFb, vidBig); else vdSubmit(fb, palx, vidBig, GX, GY); } }   // VID_DUAL_V1
      else if(hi){ vid565Blit(p + VF_HDR, y, n, vidBig, hudOn, dmab, c); }   // VID_RGB565_V1
      else if(mcFull()){ if(last){ mcDrawFrame(fb, palx, mcMask, dmab, c); mcMask = 0; } }
      else if(j2mePort()){   // J2ME_PORT_V1: potong kotak game dari frame 320x200, gambar 1,5x (4 baris sumber -> 6 baris, 2 px -> 3 px)
        const int cx0 = jpCx0(), cw = jpCw(), ox = jpOx(), oy = jpOy(), ow = jpOw();
        for(int r = 0; r + 4 <= n; r += 4){
          const int dy = oy + (y + r) * 3 / 2;
          const int h = min(6, oy + 300 - dy);
          if(h <= 0) break;
          uint16_t* o = dmab[c];
          static const uint8_t ra[6] = { 0, 0, 1, 2, 2, 3 }, rb[6] = { 0, 1, 1, 2, 3, 3 };
          for(int j = 0; j < 6; j++){
            const uint8_t* la = src + (r + ra[j]) * VF_W + cx0;
            const uint8_t* lb = src + (r + rb[j]) * VF_W + cx0;
            for(int x = 0; x < cw; x += 2){
              uint16_t a = __builtin_bswap16(palx[la[x]]), b = __builtin_bswap16(palx[la[x + 1]]);
              if(la != lb){ a = vidAvg(a, __builtin_bswap16(palx[lb[x]])); b = vidAvg(b, __builtin_bswap16(palx[lb[x + 1]])); }
              *o++ = __builtin_bswap16(a); *o++ = __builtin_bswap16(vidAvg(a, b)); *o++ = __builtin_bswap16(b);
            }
          }
          display.waitDMA();
          display.pushImageDMA(ox, dy, ow, h, (const lgfx::swap565_t*)dmab[c]);
          c ^= 1;
        }
      }
      else if(gameBig && emuSys != 3 && doomWide()){   // GAME_SIZE_V1: skala ke 320 x 240 (GBA 320 x 213), tombol tidak tertimpa
        const int cw = (emuSys == 0 || emuSys == 4) ? VF_W : emuSys == 1 ? 300 : 267;   // lebar isi di frame 320x200
        const int cx0 = (VF_W - cw) / 2, gh = emuSys == 1 ? 213 : 240;
        const int ox = (display.width() - VF_W) / 2, oy = (display.height() - gh) / 2;
        const int end = ((y + n) * gh + VF_H - 1) / VF_H;
        for(int dy = (y * gh + VF_H - 1) / VF_H; dy < end; ){
          const int h = min(6, end - dy);
          uint16_t* o = dmab[c];
          for(int j = 0; j < h; j++){
            const uint8_t* l = src + ((dy + j) * VF_H / gh - y) * VF_W + cx0;
            for(int x = 0; x < VF_W; x++) *o++ = palx[l[x * cw / VF_W]];
          }
          display.waitDMA();
          display.pushImageDMA(ox, oy + dy, VF_W, h, (const lgfx::swap565_t*)dmab[c]);
          c ^= 1;
          dy += h;
        }
      }
      else {
      if(!vidBig) for(int i = 0; i < n * VF_W; i++) d[i] = palx[src[i]];   // VID_FIT_V1: mode besar tidak memakai hasil ini
      if(!vidBig){
        const int vh = hudOn ? min((int)n, (int)(display.height() - VID_HUD_H - (GY + y))) : (int)n;   // VID_PANEL_V2
        if(vh > 0){ display.pushImageDMA(GX, GY + y, VF_W, vh, (const lgfx::swap565_t*)d); c ^= 1; }
      } else {   // VID_HUD_V1: 4 baris sumber -> 6 baris 480 px, muat di buffer DMA lama
        const int ox = (display.width() - 480) / 2, oy = (display.height() - 300) / 2;
        const int limit = hudOn ? display.height() - VID_HUD_H : display.height();
        for(int r = 0; r + 4 <= n; r += 4){
          const int dy = oy + (y + r) * 3 / 2;
          const int h = min(6, limit - dy);
          if(h <= 0) break;
          uint16_t* o = dmab[c];   // VID_FIT_V1: tanpa waitDMA di sini; buffer ini bukan yang sedang dikirim, jadi menghitung berjalan sambil DMA potongan sebelumnya
          static const uint8_t ra[6] = { 0, 0, 1, 2, 2, 3 }, rb[6] = { 0, 1, 1, 2, 3, 3 };   // VID_HALUS_V1
          for(int j = 0; j < 6; j++){
            const uint8_t* la = src + (r + ra[j]) * VF_W;
            const uint8_t* lb = src + (r + rb[j]) * VF_W;
            for(int x = 0; x < VF_W; x += 2){
              uint16_t a = __builtin_bswap16(palx[la[x]]), b = __builtin_bswap16(palx[la[x + 1]]);
              if(la != lb){ a = vidAvg(a, __builtin_bswap16(palx[lb[x]])); b = vidAvg(b, __builtin_bswap16(palx[lb[x + 1]])); }
              *o++ = __builtin_bswap16(a); *o++ = __builtin_bswap16(vidAvg(a, b)); *o++ = __builtin_bswap16(b);
            }
          }
          display.waitDMA();   // VID_FIT_V1: hanya satu transfer berjalan
          display.pushImageDMA(ox, dy, 480, h, (const lgfx::swap565_t*)dmab[c]);
          c ^= 1;
        }
      }
      }
      DLP_T(dlp.draw += micros() - tw; dlp.n++;)
      if(hudOn){ display.waitDMA(); display.clearClipRect(); }
      if(last){
        frames++;
        const uint32_t now = millis();
        if(now - tFps >= 1000){ shown = (uint16_t)(frames * 1000UL / (now - tFps)); frames = 0; tFps = now; vdWait(); display.waitDMA(); doomDrawOverlay();
#if DOOM_LFX_FPS_HUD   // DOOM_LFX_FPS_V1
          if(emuSys != 3 && !mcFull()){ char fb2[16]; snprintf(fb2, sizeof fb2, "fps %u", (unsigned)shown);
            display.fillRect(4, 4, 56, 12, TFT_BLACK);
            display.setTextSize(1); display.setTextColor(TFT_YELLOW);
            display.setCursor(6, 6); display.print(fb2); }
#endif
#if DOOM_LFX_PROF   // LFX_PROF_V1: rata-rata per paket (mikrodetik) selama ~1 dtk terakhir
        if(dlp.n && !mcFull()){
          const uint32_t pn = dlp.n, us = micros() - dlpT0;
          const uint32_t pps = (uint32_t)((uint64_t)pn * 1000000ULL / (us ? us : 1));
          char hb[6][16];
          snprintf(hb[0], 16, "%c %u pps", pipeOn ? 'P' : 'S', (unsigned)pps);
          snprintf(hb[1], 16, "gap %u", (unsigned)(dlp.gap / pn));
          snprintf(hb[2], 16, "wait %u", (unsigned)(dlp.xfer / pn));
          snprintf(hb[3], 16, "dma %u", (unsigned)(dlp.dma / pn));
          snprintf(hb[4], 16, "drw %u", (unsigned)(dlp.draw / pn));
          snprintf(hb[5], 16, "unp %u", (unsigned)((dlp.open + dlp.unp) / pn));
          display.fillRect(4, 18, 64, 62, TFT_BLACK);
          display.setTextSize(1); display.setTextColor(TFT_CYAN);
          for(int i = 0; i < 6; i++){ display.setCursor(6, 20 + i * 10); display.print(hb[i]); }
          if(now - tLog >= 5000)
            Serial.printf("[doom-lfx-prof] %c pps=%u gap=%u(max %u) wait=%u dma=%u drw=%u unp=%u us/paket\n", pipeOn ? 'P' : 'S', (unsigned)pps,
                          (unsigned)(dlp.gap / pn), (unsigned)dlp.gapMax, (unsigned)(dlp.xfer / pn), (unsigned)(dlp.dma / pn),
                          (unsigned)(dlp.draw / pn), (unsigned)((dlp.open + dlp.unp) / pn));
        }
        memset(&dlp, 0, sizeof dlp); dlpT0 = micros();
#endif
        }
        if(now - tLog >= 5000){ Serial.printf("[doom-lfx] %u fps\n", (unsigned)shown); tLog = now; }
      }
    }

    // Minta doom berhenti: kirim BTN_QUIT sampai 3 transaksi terkirim, atau doom sudah hilang (timeout).
    // Kalau HP keluar sebelum doom sempat mulai, tunggu sebentar (maks DOOM_LFX_QUIT_MS) supaya doom yang baru mulai tetap dapat QUIT.
    vdStop();   // VID_DUAL_V1
    sgHdCap = false; sgHdOn = false;   // AGPU_HD_V1
    if(sgHdFb){ display.waitDMA(); heap_caps_free(sgHdFb); sgHdFb = nullptr; }
    if(sgHdShow){ heap_caps_free(sgHdShow); sgHdShow = nullptr; }
    if(hiFb) heap_caps_free(hiFb);
    vidDualNow = false;
    if(pipeOn && lfxArmed) lfxReap(150);        // LFX_PIPE_V1: buang transaksi terpasang (tombol lama) supaya BTN_QUIT tidak telat satu paket
    display.waitDMA();
    const uint32_t q0 = millis();
    const uint32_t budget = played ? 1500 : DOOM_LFX_QUIT_MS;
    int got = 0;
    while(millis() - q0 < budget){
      if(doomLfxXfer(BTN_QUIT, 0, 150)){ if(++got >= 3) break; }
      else if(got > 0 || played) break;
    }
    display.waitDMA();
    display.endWrite();
  }
  if(fb) heap_caps_free(fb);
  if(dmab[0]) heap_caps_free(dmab[0]);
  if(dmab[1]) heap_caps_free(dmab[1]);
  if(lfxDrx2 && !lfxArmed){ heap_caps_free(lfxDrx2); lfxDrx2 = nullptr; }   // LFX_PIPE_V1: kalau masih terpasang, dibiarkan (DMA masih menunjuk ke sini)
  return played;
}

static void doomLfxTaskFunc(void*){
  String err;
  doomLfxMouseOK = false; __atomic_store_n(&doomMouseAcc, 0, __ATOMIC_RELAXED);   // DOOM_LFX_SPARSE_MOUSE_V1
  doomInput.begin();
  // Pegang SPI3 untuk diri sendiri; pemakai lain (HWmonitor, musik dari "SD", dsb) menunggu sampai DOOM selesai.
  // VID_AUDIO_V1: siapkan audio SEBELUM link dikunci (musTask mungkin masih membaca lagu dari SD)
  vidAudOut = 0; vidAudGen = 0; vidAudPaused = false; vidAudFresh = false;
  if(emuSys == 3){ vidAudOut = vidAudOpen(); vidAudFresh = vidAudOut != 0; }
  else if(emuSys <= 2 || emuSys >= 5) doomPcmOn = doomPcmOpen(emuSys ? EMU_PCM_RATE : 11025);   /* EMU_SND_V1: GBA/NES ikut */   // LFX_SND_V1: suara Doom lewat speaker, atau TWS kalau Output = Bluetooth (DOOM_TWS_V1); gagal = Doom tetap jalan tanpa suara
  const bool locked = lfxMux && xSemaphoreTakeRecursive(lfxMux, pdMS_TO_TICKS(5000)) == pdTRUE;
  if(!locked) err = RPTR("Link ke Luckfox sedang dipakai.\nCoba lagi sebentar lagi.");
  else doomLfxRun(err);
  if(vidAudOut){ vidAudClose(vidAudOut); vidAudOut = 0; }
  if(doomPcmOn){ doomPcmClose(); doomPcmOn = false; }   // LFX_SND_V1
  if(locked) xSemaphoreGiveRecursive(lfxMux);
  lfxWebStop();   // WEB_S3_V1
  doomLfxMode = false;
  if(doomRbDirty){                                          // DOOM_LFX_RB_TOGGLE_V1: simpan di luar jalur frame (stack task di RAM internal)
    Preferences pr; if(pr.begin("ui", false)){ pr.putInt("gamebig", gameBig ? 1 : 0); pr.end(); }
    doomRbDirty = false;
  }
  if(err.length()) doomErrorMsg = err;
  doomLfxMouseOK = false;   // DOOM_LFX_SPARSE_MOUSE_V1
  doomReleaseAll();
  doomPlaying = false;
  doomTaskHandle = nullptr;
  doomBusy = false;        // display boleh dipakai core 0 lagi
  needRedrawNow();         // tampilkan pesan (bila ada) lewat drawDoom()
  vTaskDelete(nullptr);
}

// true = ditangani (task jalan, atau doomErrorMsg terisi). false = pakai mode lama (DOOM di ESP32).
static bool doomLfxEnter(){
  if(!sdReady || !lfxAlive()) return false;                 // bukan Accretion v3, atau Luckfox mati
  if(!emuSys){
  if(!lfxSD.exists("/.update/play.ok")) return false;         // updater.sh lama, atau program doom belum dipasang
  doomWadSel = nullptr;
  const size_t n = sizeof(DOOM_WAD_CANDIDATES)/sizeof(DOOM_WAD_CANDIDATES[0]);
  if(doomForceWad && doomForceFs == 2 && lfxSD.exists(doomForceWad)) doomWadSel = doomForceWad;   // DOOM_WADPICK_V1
  if(!doomWadSel){
    doomScanWads(lfxSD, 2);   // DOOM_WADCASE_V1
    for(size_t i = 0; i < n; i++) if(doomWadReal[2][i][0]){ doomWadSel = doomWadReal[2][i]; break; }
  }
  if(!doomWadSel) return false;                               // WAD tidak di folder Luckfox -> mode lama (mungkin di FFat)
  }

  doomPrevOrient = currentOrient;
  { const Orientation want = j2mePortSel() ? ORIENT_PORTRAIT : ORIENT_LANDSCAPE;   // J2ME_PORT_V1
    if(currentOrient != want) applyOrientation(want, false); }
  if(spiOcIdx != 0) display.setSpiFreqMHz(SPI_OC_OPTIONS[0]);
  if(!gameModeActive){ gameModeActive = true; setCpuFrequencyMhz(CPU_MHZ_GAME); }

  doomStopRequested = false;
  doomBackArmUntil = 0;
  drawDoom(canvas); push();                                   // "Memuat..." sekali dari core 0, lalu display diserahkan ke task
  doomBusy = true;
  const BaseType_t res = xTaskCreatePinnedToCore(doomLfxTaskFunc, "doomLfx", 8192, NULL, 2, &doomTaskHandle, 1);
  if(res != pdPASS){
    doomTaskHandle = nullptr; doomBusy = false;
    doomErrorMsg = RPTR("Gagal membuat task DOOM (RAM internal habis).");
    if(spiOcIdx != 0) display.setSpiFreqMHz(SPI_OC_OPTIONS[spiOcIdx]);
    exitGameMode();
    if(currentOrient != doomPrevOrient) applyOrientation(doomPrevOrient, false);
  }
  return true;
}

// =================================================================
// EMU_LFX_V1 -- app "Emulator": daftar ROM .gba / .nes dari folder data Luckfox (/roms dan akar).
// Pilih ROM -> layar main DOOM dipakai ulang; emulatornya jalan di Luckfox.
// =================================================================
#define EMU_MAX 80
#define EMU_ROW 56
#define EMU_TOP 58
#define EMU_COLS (SCR_W >= 420 ? 2 : 1)
#define EMU_MAXS max(0, (emuN + EMU_COLS - 1) / EMU_COLS * EMU_ROW - (SCR_H - EMU_TOP - 44))
static char (*emuList)[96] = nullptr;
static int emuN = 0, emuScroll = 0, emuDownX, emuDownY, emuDownScroll;
static bool emuDown = false, emuMoved = false, emuReady = false, emuVidReady = false;

// VID_LFX_V1: jenis file di daftar. 1 = GBA, 2 = NES, 3 = video (mp4/m4v/mov/mkv, diputar program `vid` di Luckfox), 0 = bukan.
static int emuKind(const char* n){
  const int L = strlen(n);
  if(L < 5) return 0;
  const char* e = n + L - 4;
  if(!strcasecmp(e, ".gba")) return 1;
  if(!strcasecmp(e, ".nes")) return 2;
  if(!strcasecmp(e, ".jar")) return 4;   // J2ME_LFX_V1
  if(!strcasecmp(e, ".cue") || !strcasecmp(e, ".chd") || !strcasecmp(e, ".pbp")) return 6;   // PS1_LFX_V1
  if(!strcasecmp(e, ".mp4") || !strcasecmp(e, ".m4v") || !strcasecmp(e, ".mov") || !strcasecmp(e, ".mkv")) return 3;
  return 0;
}
// Nama video yang dikirim ke updater.sh hanya boleh huruf, angka, . _ - dan / (updater menolak yang lain).
static bool emuSafeName(const char* p){
  if(!*p || strstr(p, "..")) return false;
  for(; *p; p++){ const char c = *p; if(!(isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-' || c == '/' || c == ' ' || c == '(' || c == ')')) return false; }   // VIDNAME_V1
  return true;
}

static void emuScan(const char* path, const char* prefix){
  File d = lfxSD.open(path);
  if(!d) return;
  while(emuN < EMU_MAX){
    File f = d.openNextFile();
    if(!f) break;
    String n = f.name();
    if(!f.isDirectory() && !n.startsWith(".") && (emuKind(n.c_str()) == 1 || emuKind(n.c_str()) == 2 || emuKind(n.c_str()) == 4 || emuKind(n.c_str()) == 6) && n.length() + strlen(prefix) < 96)
      snprintf(emuList[emuN++], 96, "%s%s", prefix, n.c_str());
    f.close();
  }
  d.close();
}

void emuEnter(){
  emuN = 0; emuScroll = 0; emuDown = false; emuReady = false; emuVidReady = false;
  if(!emuList) emuList = (char(*)[96])ps_malloc(EMU_MAX * 96);
  if(emuList && sdReady && lfxAlive()){
    emuReady = lfxSD.exists("/.update/emu.ok");
    emuVidReady = lfxSD.exists("/.update/mp4.ok");   // VID_LFX_V1
    lfxSD.mkdir("/roms");
    lfxSD.mkdir("/videos");
    emuScan("/roms", "roms/");
    emuScan("/videos", "videos/");
    emuScan("/", "");
  }
  needRedraw = true;
}

void emuExit(){}

void vidPlayLfx(const String& path){   // VIDEO_APP_V1
  if(!lfxAlive() || !lfxSD.exists("/.update/mp4.ok")){ showToast(RPTR("Pasang vid + ffmpeg di Luckfox dulu")); return; }
  if(path.length() >= sizeof emuRom || !emuSafeName(path.c_str())){ showToast(RPTR("Nama file ada simbol yang tidak didukung")); return; }
  strlcpy(emuRom, path.c_str(), sizeof emuRom);
  emuSys = 3;
  vibTap();
  navPush(SCR_DOOM);
}

// VID_SWITCH_V1: dipanggil tiap loop; buka lagi pemutar setelah splfsd di Luckfox hidup kembali.
void vidSwitchTick(){
  static uint32_t tryAt = 0; static Screen from;
  if(!vidSwitchPend || doomBusy || curScreen() == SCR_DOOM) return;
  const uint32_t now = millis();
  if(!vidSwitchAt){ vidSwitchAt = now; tryAt = now; from = curScreen(); showToast(RPTR("Mengganti mode video...")); return; }
  if(curScreen() != from || now - vidSwitchAt > 15000){ vidSwitchPend = false; vidModeNext = 0; vidStartNext = 0; return; }
  if(now - tryAt < 700) return;
  tryAt = now;
  if(!lfxAlive() || !lfxSD.exists("/.update/mp4.ok")) return;
  vidSwitchPend = false;
  vidPlayLfx(vidSwitchPath);
}

// LFXUI_V1: teks FreeSans (bukan Font0 yang diperbesar) untuk layar peluncur Luckfox.
static void lfxText(LGFX_Sprite& s, const char* t, int x, int y, const lgfx::IFont* f, uint16_t col, bool center){
  s.setFont(emjF(f)); s.setTextSize(1); s.setTextColor(col);
  s.setTextDatum(center ? lgfx::textdatum_t::middle_center : lgfx::textdatum_t::middle_left);
  s.drawString(t, x, y);
  s.setTextDatum(lgfx::textdatum_t::top_left); s.setFont(emjF(&lgfx::fonts::Font0));
}
static void lfxButton(LGFX_Sprite& s, int y, int h, const char* t, uint16_t bg, uint16_t fg){
  s.fillSmoothRoundRect(16, y, SCR_W - 32, h, h / 2, bg);
  lfxText(s, t, SCR_W / 2, y + h / 2, &lgfx::fonts::FreeSansBold9pt7b, fg, true);
}

void drawEmu(LGFX_Sprite& s){
  s.fillSprite(T().bg);
  s.setTextSize(1);
  const int cw = (SCR_W - 8) / EMU_COLS - 8, h = EMU_ROW - 8;
  for(int i = 0; i < emuN; i++){
    const int x = 8 + (i % EMU_COLS) * (cw + 8), y = EMU_TOP + i / EMU_COLS * EMU_ROW - emuScroll;
    if(y < EMU_TOP - EMU_ROW || y > SCR_H) continue;
    const char* n = strrchr(emuList[i], '/'); n = n ? n + 1 : emuList[i];
    const int L = strlen(n);
    const int k = emuKind(n);
    char b[48]; snprintf(b, sizeof b, "%.*s", min(L - 4, 40), n);
    s.fillSmoothRoundRect(x, y, cw, h, 12, T().surface);
    s.fillSmoothRoundRect(x + 6, y + 6, 40, h - 12, 9, T().surface2);
    lfxText(s, k == 1 ? "GBA" : k == 2 ? "NES" : k == 4 ? "JAR" : k == 6 ? "PS1" : "MP4", x + 26, y + h / 2, &lgfx::fonts::Font0, T().accent, true);
    s.setClipRect(x + 54, max(0, y), cw - 60, h);
    lfxText(s, b, x + 54, y + h / 2, &lgfx::fonts::FreeSans9pt7b, T().text, false);
    s.clearClipRect();
  }
  if(emuN == 0){
    s.setTextColor(T().text); s.setCursor(16, 70); s.print(RPTR("Belum ada ROM."));
    s.setTextColor(T().subtext); s.setCursor(16, 86); s.print(RPTR(".gba/.nes/.jar/.cue/.chd di roms"));
    s.setCursor(16, 100); s.print(RPTR("(atau langsung di akar kartu)"));
  }
  s.fillRect(0, 0, SCR_W, EMU_TOP - 2, T().bg);
  drawStatusBar(s);
  const bool anyReady = emuReady || emuVidReady;
  lfxText(s, anyReady ? RPTR("Emulator - jalan di Luckfox") : RPTR("Jalankan Update Luckfox dulu"), 14, STATUS_H + 18, &lgfx::fonts::FreeSansBold9pt7b, anyReady ? T().text : T().danger, false);
  drawBack(s); drawToast(s);
}

void emuTouch(int x, int y, bool held, bool isNew){
  if(isNew){
    if(isBack(x, y)){ emuDown = false; navBack(); return; }
    emuDown = true; emuMoved = false; emuDownX = x; emuDownY = y; emuDownScroll = emuScroll;
    return;
  }
  if(!emuDown) return;
  if(held){
    if(abs(y - emuDownY) > 8 || abs(x - emuDownX) > 8) emuMoved = true;
    if(emuMoved){
      const int mx = EMU_MAXS;
      const int v = constrain(emuDownScroll + (emuDownY - y), 0, mx);
      if(v != emuScroll){ emuScroll = v; needRedraw = true; }
    }
    return;
  }
  emuDown = false;                                   // jari dilepas
  if(emuMoved || emuDownY < EMU_TOP) return;
  const int col = constrain((emuDownX - 8) / ((SCR_W - 8) / EMU_COLS), 0, EMU_COLS - 1);
  const int i = (emuDownY - EMU_TOP + emuScroll) / EMU_ROW * EMU_COLS + col;
  if(i < 0 || i >= emuN) return;
  const int k = emuKind(emuList[i]);
  if(k == 3){                                         // VID_LFX_V1
    if(!emuVidReady){ showToast(RPTR("Pasang vid + ffmpeg di Luckfox dulu")); return; }
    if(!emuSafeName(emuList[i])){ showToast(RPTR("Nama file ada simbol yang tidak didukung")); return; }
  } else if(!emuReady){ showToast(RPTR("Jalankan Update Luckfox dulu")); return; }
  strlcpy(emuRom, emuList[i], sizeof emuRom);
  emuSys = k == 1 ? 1 : k == 2 ? 2 : k == 4 ? 5 : k == 6 ? 6 : 3;
  vibTap();
  navPush(SCR_DOOM);
}

// =================================================================
// MC_APP_V1 -- app "Minecraft": layar peluncur. Dunianya (program `mc`, accretion_mc/) jalan di Luckfox dan tampil lewat
// layar main DOOM yang sama (emuSys = 4): ketuk Main -> /.update/MC ditulis -> updater.sh menjalankan mc -> frame datang.
// Kontrol sama dengan DOOM (joystick kiri, geser kanan = lihat, tombol bulat), lihat README accretion_mc.
// =================================================================
static bool mcReady = false, mcDown = false;
static int mcDX = 0, mcDY = 0;
#define MC_BTN_H 44
static int mcPlayY(){ return SCR_H - 88; }
static int mcDetY(){ return SCR_H - 38; }
static int mcModeY(){ return SCR_H - 160; }   // MC_GPU_V1

static bool mcMpMode = false;   // MC_MP_V1
void mclEnter(); void mclExit(); void mclDraw(LGFX_Sprite&); void mclTouch1(int,int,bool,bool); void mpPanelShow();
void mcEnter(){
  mcMpMode = false;
  mcReady = false; mcDown = false; mcDetail = false;
  { Preferences pr; if(pr.begin("ui", false)){ mcDetail = pr.getInt("mcdet", 0) != 0; mcView = pr.getInt("mcview", 0) % 5; mcGpu = pr.getInt("mcgpu", 0) != 0; mcTurbo = pr.getInt("mcturbo", 0) != 0; pr.end(); } }
  if(sdReady && lfxAlive()) mcReady = lfxSD.exists("/.update/mc.ok");
  needRedraw = true;
}
void mcExit(){ mcDown = false; if(mcMpMode){ mcMpMode = false; mclExit(); } }

static void mcStart(){
  if(!mcReady){ showToast(RPTR("Jalankan Update Luckfox dulu")); return; }
  lfxWebOn = false;   // WEB_S3_V1
  agpuRun = false;
  emuRom[0] = 0; emuSys = 4;
  if(mcGpu){ mcView = 0; sgNoHd = lfxSD.exists("/.update/nohd"); }   // MC_GPU_V1: AGPU hanya untuk tampilan Penuh
  // MC_TURBO_V1: mc membaca berkas ini saat berjalan; dihapus kalau turbo mati
  if(mcGpu && mcTurbo){ lfxSD.mkdir("/.update"); File t = lfxSD.open("/.update/mc_turbo", "w"); if(t){ t.print("1\n"); t.close(); } }
  else lfxSD.remove("/.update/mc_turbo");
  vibTap();
  navPush(SCR_DOOM);
}

// WEB_PHONE_V1 + WEB_S3_V1: "Web uji" -- menjalankan program `webview` di Luckfox lewat jalur yang sama dengan Minecraft.
// Tombolnya sekarang ada di app Browser (chip "Web uji"), bukan di layar Minecraft. Halaman uji lokal /.web/test.html ditulis bila
// belum ada. /.update/WEB (sekali pakai) berisi baris 1 = alamat http(s):// (updater.sh: webview -u) atau .web/test.html (webview -f);
// updater.sh menjalankan webview, bukan mc. Halaman internet diunduh oleh S3 (lfxWeb*, di atas doomLfxArm).
static const char MC_WEB_HTML[] =
  "<html><head><title>Uji browser Accretion</title></head><body>\n"
  "<h1>Browser Accretion</h1>\n"
  "<p>Ini halaman uji lokal. Geser jari untuk gulir, tombol blok kiri/kanan memilih tautan.</p>\n"
  "<h2>Daftar</h2><ul><li>Satu</li><li>Dua</li><li>Tiga</li></ul>\n"
  "<p><a href=\"https://example.com/\">example.com</a> | <a href=\"https://id.wikipedia.org/\">Wikipedia</a></p>\n"
  "<hr><pre>pre: spasi   dan   kolom\n  tetap</pre>\n"
  "</body></html>\n";
static bool webLfxUrlOk(const char* u){   // harus sama dengan filter di updater.sh (karakter URL aman, huruf kecil pada skema)
  const size_t n = strlen(u);
  if(n < 8 || n > 1000) return false;
  if(strncmp(u, "http://", 7) && strncmp(u, "https://", 8)) return false;
  for(size_t i = 0; i < n; i++){
    const char c = u[i];
    if(!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("._~:/?#@!$&()*+,;=%-", c))) return false;
  }
  return true;
}
// url kosong/NULL = halaman uji lokal. true = layar main dibuka (webview jalan di Luckfox).
bool webLfxStart(const char* url){
  if(!(sdReady && lfxAlive() && lfxSD.exists("/.update/web.ok"))){ showToast(RPTR("Jalankan Update Luckfox dulu")); return false; }
  const bool useUrl = url && url[0];
  if(useUrl && !webLfxUrlOk(url)){ showToast(RPTR("Alamat tidak didukung")); vibWarn(); return false; }
  if(useUrl && !wifiConnected){ showToast(RPTR("WiFi belum terhubung")); vibWarn(); return false; }
  lfxWebStop();
  if(!useUrl){
    lfxSD.mkdir("/.web");
    if(!lfxSD.exists("/.web/test.html")){
      File h = lfxSD.open("/.web/test.html", "w");
      if(!h){ showToast(RPTR("Gagal menulis halaman uji")); return false; }
      h.print(MC_WEB_HTML); h.close();
    }
  }
  lfxSD.mkdir("/.update"); lfxSD.remove("/.update/WEB.tmp");
  File w = lfxSD.open("/.update/WEB.tmp", "w");
  if(!w){ showToast(RPTR("Gagal menghubungi Luckfox")); return false; }
  w.print(useUrl ? url : ".web/test.html"); w.print("\n"); w.close();
  if(!lfxSD.rename("/.update/WEB.tmp", "/.update/WEB")){ showToast(RPTR("Gagal menghubungi Luckfox")); return false; }
  { Preferences pr; if(pr.begin("ui", true)){ mcView = pr.getInt("mcview", 0) % 5; pr.end(); } }   // AGPU_VIEW_V1
  lfxWebOn = true;                                   // tautan di halaman (termasuk halaman uji) dibuka lewat S3
  agpuRun = false;
  emuRom[0] = 0; emuSys = 4;
  vibTap();
  navPush(SCR_DOOM);
  return true;
}

void drawMc(LGFX_Sprite& s){
  if(mcMpMode){ mclDraw(s); return; }
  s.fillSprite(T().bg);
  drawStatusBar(s);
  // logo blok rumput 7x7 kotak
  const int L = min(56, (SCR_H - STATUS_H) / 5), p = max(3, L / 7);
  const int lx = SCR_W / 2 - (7 * p) / 2, ly = STATUS_H + 14;
  static const uint16_t GR[2] = { 0x5D46, 0x4465 }, DT[2] = { 0x8318, 0x6A66 };
  for(int j = 0; j < 7; j++) for(int i = 0; i < 7; i++){
    const int h = (i * 7 + j * 13 + i * j) % 5;
    const bool grass = j < 2 || (j == 2 && h % 3 == 0);
    s.fillRect(lx + i * p, ly + j * p, p, p, grass ? GR[h & 1] : DT[h & 1]);
  }
  s.drawRect(lx - 1, ly - 1, 7 * p + 2, 7 * p + 2, 0x2104);
  int y = ly + 7 * p + 10;
  lfxText(s, "Minecraft", SCR_W / 2, y + 9, &lgfx::fonts::FreeSansBold12pt7b, T().text, true);
  y += 24;
  s.setTextSize(1);
  s.setTextColor(mcReady ? T().subtext : T().danger);
  { const char* t = mcReady ? RPTR("Dunia blok - jalan di Luckfox") : RPTR("Jalankan Update Luckfox dulu"); s.setCursor(SCR_W / 2 - s.textWidth(t) / 2, y); s.print(t); }
  y += 18;
  if(SCR_H >= 380){
    static const char* const HINT[4] = {
      "Stik kiri gerak (dorong penuh = lari)",
      "Geser layar untuk melihat sekeliling",
      "Ketuk = taruh   Tahan = hancurkan",
      "Ketuk hotbar = pilih blok (keluar = tersimpan)" };
    s.setTextColor(T().subtext);
    for(int i = 0; i < 4; i++){ s.setCursor(SCR_W / 2 - s.textWidth(HINT[i]) / 2, y); s.print(HINT[i]); y += 14; }
  }
  const int py = mcPlayY(), dy = mcDetY();
  lfxButton(s, py, MC_BTN_H, RPTR("Main"), mcReady ? T().accent : T().surface, mcReady ? T().bg : T().subtext);
  { const int bw = (SCR_W - 40) / 2;   // MC_VIEW_V1
    static const char* const VN[5] = { "Layar: Penuh", "Layar: Selang-seling", "Layar: Kecil", "Layar: Lebar", "Layar: Selang halus" };
    const char* cap[2] = { mcDetail ? "Detail: Tajam" : "Detail: Ringan", VN[mcView] };
    s.setTextSize(1); s.setTextColor(T().text);
    for(int k = 0; k < 2; k++){
      const int bx = 16 + k * (bw + 8);
      s.fillRoundRect(bx, dy, bw, 30, 8, T().surface);
      s.setCursor(bx + bw / 2 - s.textWidth(cap[k]) / 2, dy + 11); s.print(cap[k]);
    } }
  { const char* m = mcGpu ? (mcTurbo ? (mcFull() ? "Mode: AGPU Turbo" : "Mode: AGPU Turbo (landscape)") : (mcFull() ? "Mode: AGPU" : "Mode: AGPU (landscape)")) : RPTR("Mode: Bawaan");   // MC_GPU_V1
    s.fillRoundRect(16, mcModeY(), SCR_W - 32, 30, 8, T().surface); s.setTextSize(1); s.setTextColor(T().text);
    s.setCursor(SCR_W / 2 - s.textWidth(m) / 2, mcModeY() + 11); s.print(m); }
  s.fillRoundRect(16, SCR_H - 124, SCR_W - 32, 30, 8, T().surface);   // MC_MP_V1
  s.setTextSize(1); s.setTextColor(T().text); s.setCursor(SCR_W / 2 - s.textWidth(RPTR("Main Bareng")) / 2, SCR_H - 113); s.print(RPTR("Main Bareng"));
  drawBack(s); drawToast(s);
}

void mcTouch(int x, int y, bool held, bool isNew){
  if(mcMpMode){ mclTouch1(x, y, held, isNew); return; }
  if(isNew){
    if(isBack(x, y)){ mcDown = false; navBack(); return; }
    mcDown = true; mcDX = x; mcDY = y;
    return;
  }
  if(held || !mcDown) return;                       // aksi dijalankan saat jari dilepas
  mcDown = false;
  if(mcDY >= mcModeY() && mcDY < mcModeY() + 30){   // MC_GPU_V1
    if(!mcGpu){ mcGpu = true; mcTurbo = false; }       // MC_TURBO_V1: Bawaan -> AGPU -> AGPU Turbo -> Bawaan
    else if(!mcTurbo) mcTurbo = true;
    else { mcGpu = false; mcTurbo = false; }
    { Preferences pr; if(pr.begin("ui", false)){ pr.putInt("mcgpu", mcGpu ? 1 : 0); pr.putInt("mcturbo", mcTurbo ? 1 : 0); pr.end(); } }
    vibTap(); needRedraw = true; return;
  }
  if(mcDY >= SCR_H - 124 && mcDY < SCR_H - 94){ mclEnter(); mcMpMode = true; mpPanelShow(); return; }
  if(mcDY >= mcPlayY() && mcDY < mcPlayY() + MC_BTN_H){ mcStart(); return; }
  if(mcDY >= mcDetY() - 4 && mcDY < mcDetY() + 34){
    if(mcDX < SCR_W / 2) mcDetail = !mcDetail; else mcView = (mcView + 1) % 5;   // MC_VIEW_V1
    { Preferences pr; if(pr.begin("ui", false)){ pr.putInt("mcdet", mcDetail ? 1 : 0); pr.putInt("mcview", mcView); pr.end(); } }
    vibTap(); needRedraw = true;
  }
}

// AGPU_APP_V1: peluncur penampil 3D (program agpu di Luckfox), tampil lewat layar DOOM seperti Minecraft.
static bool agpuReady = false, agpuDown = false, agpuMoved = false;
// AGPU_PICK_V1: daftar .obj/.stl di folder SD dan .agpu; ketuk nama untuk menampilkannya.
#define AGPU_MAX 32
#define AGPU_ROW 64
#define AGPU_CHIP_W (SCR_W >= 420 ? 200 : 150)
#define AGPU_FLOOR_W 120
EXT_RAM_BSS_ATTR static char agpuFiles[AGPU_MAX][96];
static uint8_t agpuView = 0;   // AGPU_VIEW_V1: mode layar milik AGPU sendiri (NVS ui/sgview), terpisah dari Minecraft
static const char* const AGPU_VN[5] = { "Tampilan: Penuh", "Tampilan: Selang-seling", "Tampilan: Kecil", "Tampilan: Lebar", "Tampilan: Selang halus" };
static int agpuN = 0, agpuScroll = 0, agpuDownScroll = 0, agpuDX = 0, agpuDY = 0, agpuHi = -1;   // AGPU_UI_V2: baris yang sedang ditekan
// AGPU_UI_V3: header ringkas + grid kartu (2 kolom di layar lebar).
static int agpuCols(){ return SCR_W >= 420 ? 2 : 1; }
static int agpuTop(){ return STATUS_H + 54; }
static int agpuBottom(){ return backHidden() ? SCR_H - 28 : backY() - 8; }
static int agpuCardW(){ return (SCR_W - 24 - 8 * (agpuCols() - 1)) / agpuCols(); }
static int agpuMax(){ return max(0, (agpuN + agpuCols() - 1) / agpuCols() * AGPU_ROW - (agpuBottom() - agpuTop())); }   // AGPU_SCROLL_V1
static int agpuStartY(){ return (agpuTop() + agpuBottom()) / 2 - 22; }
static int agpuAt(int x, int y){   // indeks kartu di titik sentuh, -1 = tidak ada
  if(y < agpuTop() || y >= agpuBottom() || x < 12) return -1;
  const int c = (x - 12) / (agpuCardW() + 8), ry = y - agpuTop() + agpuScroll;
  if(c >= agpuCols() || (x - 12) % (agpuCardW() + 8) >= agpuCardW() || ry % AGPU_ROW >= AGPU_ROW - 8) return -1;
  const int i = ry / AGPU_ROW * agpuCols() + c;
  return i < agpuN ? i : -1;
}
static void agpuScan(const char* dir, const char* pre){
  File d = lfxSD.open(dir);
  if(!d) return;
  for(File f = d.openNextFile(); f && agpuN < AGPU_MAX; f = d.openNextFile()){
    const char* n = f.name(); const char* sl = strrchr(n, '/'); if(sl) n = sl + 1;
    const size_t len = strlen(n);
    if(!f.isDirectory() && len > 4 && strlen(pre) + len < sizeof(agpuFiles[0]) && (!strcasecmp(n + len - 4, ".obj") || !strcasecmp(n + len - 4, ".stl") || !strcasecmp(n + len - 4, ".ply") || !strcasecmp(n + len - 4, ".off") || !strcasecmp(n + len - 4, ".glb")))
      snprintf(agpuFiles[agpuN++], sizeof(agpuFiles[0]), "%s%s", pre, n);
  }
  d.close();
}
void agpuEnter(){
  agpuDown = false; agpuN = 0; agpuHi = -1;
  { Preferences pr; if(pr.begin("ui", true)){ agpuView = pr.getInt("sgview", 0) % 5; sgFloor = pr.getInt("sgfloor", 0) != 0; pr.end(); } }
  agpuReady = sdReady && lfxAlive() && lfxSD.exists("/.update/agpu.ok");
  if(agpuReady){ agpuScan("/", ""); agpuScan("/3D", "3D/"); agpuScan("/.sgpu", ".sgpu/"); }
  agpuScroll = constrain(agpuScroll, 0, agpuMax());   // posisi gulir diingat
  needRedraw = true;
}
void agpuExit(){ agpuDown = false; }
static void agpuCube(LGFX_Sprite& s, int cx, int cy, uint16_t col){   // ikon kubus isometrik
  const int w = 13, h = 7;
  s.drawLine(cx, cy - 2 * h, cx + w, cy - h, col); s.drawLine(cx + w, cy - h, cx + w, cy + h, col);
  s.drawLine(cx + w, cy + h, cx, cy + 2 * h, col); s.drawLine(cx, cy + 2 * h, cx - w, cy + h, col);
  s.drawLine(cx - w, cy + h, cx - w, cy - h, col); s.drawLine(cx - w, cy - h, cx, cy - 2 * h, col);
  s.drawLine(cx - w, cy - h, cx, cy, col); s.drawLine(cx + w, cy - h, cx, cy, col); s.drawLine(cx, cy, cx, cy + 2 * h, col);
}
void drawAgpu(LGFX_Sprite& s){
  s.fillScreen(T().bg);
  const int cw = agpuCardW(), h = AGPU_ROW - 8;
  for(int i = 0; i < agpuN; i++){
    const char* p = agpuFiles[i]; const char* sl = strrchr(p, '/'); const char* n = sl ? sl + 1 : p;
    const int x = 12 + (i % agpuCols()) * (cw + 8), y = agpuTop() + i / agpuCols() * AGPU_ROW - agpuScroll;
    if(y + h <= agpuTop() || y >= agpuBottom()) continue;
    const bool hi = i == agpuHi, last = !strcmp(p, agpuPick);
    if(last){ s.fillSmoothRoundRect(x, y, cw, h, 14, T().accent); s.fillSmoothRoundRect(x + 2, y + 2, cw - 4, h - 4, 12, hi ? T().surface2 : T().surface); }
    else s.fillSmoothRoundRect(x, y, cw, h, 14, hi ? T().surface2 : T().surface);
    agpuCube(s, x + 26, y + h / 2, T().accent);
    char nm[92]; snprintf(nm, sizeof(nm), "%.*s", (int)strlen(n) - (p[0] == '@' ? 0 : 4), p[0] == '@' ? n + 1 : n);
    s.setClipRect(x + 50, y, cw - 58, h);
    lfxText(s, nm, x + 50, y + 19, &lgfx::fonts::FreeSans9pt7b, T().text, false);
    lfxText(s, p[0] == '@' ? "GAME" : !strcasecmp(n + strlen(n) - 4, ".stl") ? "STL" : !strcasecmp(n + strlen(n) - 4, ".ply") ? "PLY" : !strcasecmp(n + strlen(n) - 4, ".off") ? "OFF" : !strcasecmp(n + strlen(n) - 4, ".glb") ? "GLB" : "OBJ", x + 50, y + 40, &lgfx::fonts::Font0, T().subtext, false);
    s.clearClipRect();
  }
  s.fillRect(0, 0, SCR_W, agpuTop(), T().bg);
  s.fillRect(0, agpuBottom(), SCR_W, SCR_H - agpuBottom(), T().bg);
  drawStatusBar(s);
  lfxText(s, "3D Viewer", 14, STATUS_H + 18, &lgfx::fonts::FreeSansBold12pt7b, T().text, false);
  const char* t = !agpuReady ? RPTR("Jalankan Update Luckfox dulu") : agpuN ? RPTR("Pilih model") : RPTR("Belum ada model .obj / .stl");
  lfxText(s, t, 14, STATUS_H + 41, &lgfx::fonts::Font0, agpuReady ? T().subtext : T().danger, false);
  const char* v = RPTR(AGPU_VN[agpuView]); const char* c = strstr(v, ": ");   // chip mode layar
  const int chx = SCR_W - 12 - AGPU_CHIP_W;
  s.fillSmoothRoundRect(chx, STATUS_H + 6, AGPU_CHIP_W, 28, 14, T().surface);
  lfxText(s, c && SCR_W < 420 ? c + 2 : v, chx + AGPU_CHIP_W / 2, STATUS_H + 20, &lgfx::fonts::FreeSans9pt7b, T().accent, true);
  const int fx = chx - 8 - AGPU_FLOOR_W;   // AGPU_FLOOR_V1: chip lantai
  s.fillSmoothRoundRect(fx, STATUS_H + 6, AGPU_FLOOR_W, 28, 14, T().surface);
  lfxText(s, sgFloor ? RPTR("Lantai: Ada") : RPTR("Lantai: Mati"), fx + AGPU_FLOOR_W / 2, STATUS_H + 20, &lgfx::fonts::FreeSans9pt7b, sgFloor ? T().accent : T().subtext, true);
  if(agpuMax() > 0){   // batang gulir
    const int area = agpuBottom() - agpuTop(), bar = max(24, area * area / (area + agpuMax()));
    s.fillRoundRect(SCR_W - 7, agpuTop() + (area - bar) * agpuScroll / agpuMax(), 3, bar, 1, T().subtext);
  }
  if(!agpuN) lfxButton(s, agpuStartY(), 44, RPTR("Mulai"), agpuReady ? T().accent : T().surface, agpuReady ? T().bg : T().subtext);
  drawBack(s); drawToast(s);
}
// AGPU_HOST_V1: satu-satunya jalan masuk ke layar GPU, dipakai 3D Viewer dan gpuStart().
static void gpuLaunch(const char* model){
  snprintf(agpuPick, sizeof(agpuPick), "%s", model);
  sgBersih = !strcmp(model, ":gulir") || !strcmp(model, ":app");
  sgDirtyOff = lfxSD.exists("/.update/nodirty");
  sgNoHd = lfxSD.exists("/.update/nohd");   // AGPU_HD_V1
  mcView = agpuView;   // AGPU_VIEW_V1
  lfxWebOn = false; agpuRun = true; emuRom[0] = 0; emuSys = 4;
  vibTap(); navPush(SCR_DOOM);
}
static void agpuStart(const char* file){ gpuReset(); gpuLaunch(file); }
bool gpuAvailable(){ return sdReady && lfxAlive() && lfxSD.exists("/.update/agpu.ok"); }
bool gpuHostStart(){
  if(!gpuAvailable()) return false;
  { Preferences pr; if(pr.begin("ui", true)){ agpuView = pr.getInt("sgview", 0) % 5; pr.end(); } }
  gpuLaunch(""); return true;
}
void gpuStop(){ if(agpuRun && curScreen() == SCR_DOOM) navBack(); }
void agpuTouch(int x, int y, bool held, bool isNew){
  if(isNew){ if(isBack(x, y)){ agpuDown = false; navBack(); return; }
    agpuDown = true; agpuMoved = false; agpuDX = x; agpuDY = y; agpuDownScroll = agpuScroll; agpuHi = -1;
    agpuHi = agpuAt(x, y);
    if(agpuHi >= 0) needRedraw = true;
    return;
  }
  if(!agpuDown) return;
  if(held){
    if(!agpuMoved && (abs(x - agpuDX) > 8 || abs(y - agpuDY) > 8)){ agpuMoved = true; agpuHi = -1; needRedraw = true; }
    if(agpuMoved && agpuDY >= agpuTop() && agpuDY < agpuBottom()){
      const int v = constrain(agpuDownScroll + (agpuDY - y), 0, agpuMax());
      if(v != agpuScroll){ agpuScroll = v; needRedraw = true; }
    }
    return;
  }
  agpuDown = false;
  const int hit = agpuHi;
  if(agpuHi >= 0){ agpuHi = -1; needRedraw = true; }
  if(agpuMoved) return;
  const bool btn = !agpuN && agpuDY >= agpuStartY() && agpuDY < agpuStartY() + 44;
  if(!agpuReady){ if(btn) showToast(RPTR("Jalankan Update Luckfox dulu")); return; }
  if(btn){ agpuStart(""); return; }
  if(agpuDY >= STATUS_H + 6 && agpuDY < agpuTop() && agpuDX >= SCR_W - 20 - AGPU_CHIP_W){
    agpuView = (agpuView + 1) % 5;
    { Preferences pr; if(pr.begin("ui", false)){ pr.putInt("sgview", agpuView); pr.end(); } }
    vibTap(); needRedraw = true; return;
  }
  if(agpuDY >= STATUS_H + 6 && agpuDY < agpuTop() && agpuDX >= SCR_W - 28 - AGPU_CHIP_W - AGPU_FLOOR_W && agpuDX < SCR_W - 20 - AGPU_CHIP_W){   // AGPU_FLOOR_V1
    sgFloor = !sgFloor;
    { Preferences pr; if(pr.begin("ui", false)){ pr.putInt("sgfloor", sgFloor ? 1 : 0); pr.end(); } }
    vibTap(); needRedraw = true; return;
  }
  if(hit >= 0 && hit < agpuN) agpuStart(agpuFiles[hit]);
}
#endif  // RP_LFX_LINK

// -----------------------------------------------------------------
// DRAW (fallback) -- HANYA kepanggil selagi doomPlaying==false, yaitu:
// (a) sesaat sebelum task sempat mulai pas app baru dibuka, atau
// (b) doomEnter() gagal (WAD hilang / PSRAM kurang / dst) & doomErrorMsg
//     terisi -- task TIDAK PERNAH start, jadi ini jalan terus sbg layar
//     error yg jelas (bukan hang/crash diam-diam).
// -----------------------------------------------------------------
void drawDoom(LGFX_Sprite& s){
  s.fillSprite(TFT_BLACK);
  if(doomPickActive && !emuSys){ doomPickDraw(s); return; }   // DOOM_WADPICK_V1
  if(emuSys == 3 && vidDone){   // VID_END_V1
    const int cx = s.width() / 2, cy = s.height() / 2 - 20;
    s.fillCircle(cx, cy, 36, T().accent);
    s.fillTriangle(cx - 11, cy - 17, cx - 11, cy + 17, cx + 19, cy, TFT_BLACK);
    s.setTextSize(2); s.setTextColor(TFT_WHITE);
    s.setCursor(cx - 78, cy + 52); s.print(RPTR("Video selesai"));
    s.setTextSize(1); s.setTextColor(T().subtext);
    s.setCursor(cx - 54, cy + 76); s.print(RPTR("Ketuk untuk kembali"));
    return;
  }
  s.setTextColor(TFT_WHITE); s.setTextSize(2);
  s.setCursor(SCR_W/2-60, SCR_H/2-40); s.print(emuSys == 6 ? "PS1" : emuSys == 5 ? "J2ME" : emuSys == 1 ? "GBA" : emuSys == 2 ? "NES" : emuSys == 3 ? "VIDEO" : emuSys == 4 ? "MINECRAFT" : "DOOM");
  s.setTextSize(1); s.setTextColor(T().subtext);
  if(doomErrorMsg.length()>0){
    // wrap kasar per baris (pesan sengaja pendek, lihat doomEnter())
    int ly=SCR_H/2-10; int start=0;
    for(int i=0;i<=doomErrorMsg.length();i++){
      if(i==doomErrorMsg.length() || doomErrorMsg[i]=='\n'){
        s.setCursor(SCR_W/2-100, ly); s.print(doomErrorMsg.substring(start,i));
        ly+=14; start=i+1;
      }
    }
    s.setCursor(SCR_W/2-60, ly+10); s.setTextColor(T().accent); s.print(RPTR("< Back utk kembali"));
  } else {
    // SPLASH_V2: frame ini hanya digambar sekali, jadi tanpa ring (diam). Judul + status di tengah, tidak bertumpuk.
    const char* nama = emuSys == 6 ? "PS1" : emuSys == 5 ? "J2ME" : emuSys == 1 ? "GBA" : emuSys == 2 ? "NES" : emuSys == 3 ? "Video" : emuSys == 4 ? "Minecraft" : "Doom";
    const char* st = RPTR("Memuat...");
    s.fillSprite(TFT_BLACK);
    s.setTextSize(3); s.setTextColor(TFT_WHITE);
    s.setCursor((SCR_W - s.textWidth(nama)) / 2, SCR_H/2 - 30); s.print(nama);
    s.fillRect(SCR_W/2 - 16, SCR_H/2 + 4, 32, 3, T().accent);
    s.setTextSize(1); s.setTextColor(T().subtext);
    s.setCursor((SCR_W - s.textWidth(st)) / 2, SCR_H/2 + 18); s.print(st);
  }
  drawBack(s);
}
