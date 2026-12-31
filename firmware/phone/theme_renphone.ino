// theme_renphone.ino -- app bawaan "Theme": tab Wallpaper (foto Picsum / Unsplash + pratinjau) dan tab Icons (Icon Pack unduhan).   // THEME_BUILTIN_V1, WALL_UNSPLASH_V1, WALL_STABLE_V1, ICONPACK_V1
//
// ICONPACK_V1: tab "Icons" mengunduh pack ikon (Tabler, Lucide, Feather, Bootstrap, Heroicons, Phosphor lain) dari rilis GitHub
// "iconpacks" (dibuat tools/gen_iconpacks.py + .github/workflows/build-iconpacks.yml). Unduhan memakai worker + thBuf yg SAMA dgn
// wallpaper (satu pekerjaan jaringan dalam satu waktu). Berkas pack + pilihan aktif disimpan di FFat (BUKAN NVS) -- lihat
// iconpack_renphone.ino. UI tab Icons sengaja berbeda dari Nyx Store: kartu dgn pratinjau 4 ikon langsung di baris.
//
// Pengganti app ELF "Theme". Alur: New / Search -> task FreeRTOS mengunduh JPG (sesuai ukuran layar) ke buffer PSRAM dan
// mendekodenya ke sprite PRATINJAU (thPrev) -> layar menampilkan pratinjau + tombol Apply / Next / Discard -> Apply
// menulis /wallpaper1.jpg (potret) atau /wallpaper2.jpg (lanskap) di SD (FFat bila tidak ada SD) lewat loop() dan memanggil
// loadWallpaper(). Sumber: Picsum (acak, tanpa kunci) dan Unsplash (cari kata kunci / acak, butuh Access Key di
// /unsplash_key.txt). JPEG progresif (sering dikirim Picsum / Unsplash) didekode lewat stb_image (lihat musicbt_renphone.ino)
// lalu disimpan sbg JPEG baseline supaya JPEGDEC (pemuat wallpaper) bisa membacanya. Logika murni: wallpaper_core.h.
//
// ATURAN PENTING: task ber-stack PSRAM DILARANG menyentuh flash (FFat/NVS) -> assert esp_task_stack_is_sane_cache_disabled
// (lihat musfs.h). Karena itu task HANYA mengunduh + mendekode di RAM; baca kunci, tulis file + loadWallpaper() dikerjakan
// di konteks loop(). Tidak ada tipe buatan sendiri di signature fungsi (prototipe otomatis arduino-cli).

#include "wallpaper_core.h"

#define TH_BUF      (160 * 1024)   // JSON Unsplash (10 foto) atau JPG 480x320 (biasanya 30-90 KB)
#define TH_MAXPIX   400000L        // batas piksel JPEG progresif (stb butuh ~6 byte/piksel di PSRAM)
#define TH_IDLE     0
#define TH_LOADING  1
#define TH_OK       2
#define TH_ERR      3
#define TH_PREVIEW  4
#define TH_GO_W     52

static volatile uint8_t  thState = TH_IDLE;
static volatile uint8_t  thPhase = 0;          // 0 mencari, 1 mengunduh, 2 mendekode
static volatile uint32_t thGot = 0, thTot = 0; // progres unduhan (byte)
static volatile bool     thWantApply = false;  // tombol Apply ditekan -> loop() menyimpan
static volatile bool     thDiscard = false;    // app ditutup saat task jalan -> buang hasilnya
static uint32_t          thLen = 0;
static uint8_t           thKind = 1;           // 1 baseline, 2 progresif (hasil terakhir)
static uint8_t*          thBuf = nullptr;
static WlItem*           thItems = nullptr;    // hasil Unsplash (PSRAM)
static int               thCount = 0, thPos = 0, thPage = 0, thTotalPages = -1;
static bool              thFresh = true;       // daftar harus dimuat ulang
static uint8_t           thSrc = 0;            // 0 Picsum, 1 Unsplash
static uint8_t           thStyle = 0;          // 0 normal, 1 hitam-putih, 2 blur
static String            thQuery;              // teks di kotak cari
static char              thQApplied[WL_QUERY_LEN + 1] EXT_RAM_BSS_ATTR = "";
static char              thKey[96] EXT_RAM_BSS_ATTR = "";
EXT_RAM_BSS_ATTR static char              thPingId[WL_ID_LEN] = "";   // foto yg sudah dipakai, tinggal dilaporkan ke Unsplash
// pekerjaan yg diberikan loop() ke task
static uint8_t  thJobSrc = 0, thJobStyle = 0;
static bool     thJobImg = true, thJobList = false;
static int      thJobPage = 0, thJobPick = 0;
static uint32_t thJobSeed = 0;
static char     thJobQ[WL_QUERY_LEN + 1] EXT_RAM_BSS_ATTR = "";
// foto yg sedang dipratinjau
static uint8_t  thShownSrc = 0;
static int      thShownIdx = 0;
static uint32_t thShownSeed = 0;
EXT_RAM_BSS_ATTR static char     thShownId[WL_ID_LEN] = "", thShownAuthor[WL_AUTH_LEN] = "";
EXT_RAM_BSS_ATTR static char     thNewId[WL_ID_LEN] = "", thNewAuthor[WL_AUTH_LEN] = "";
static char              thMsg[40] EXT_RAM_BSS_ATTR = "";
static TaskHandle_t      thWorkerH = NULL;     // WALL_STABLE_V1: worker dibuat SEKALI, tidak pernah dihapus (tak ada TCB/stack statis yg dipakai ulang)
static volatile bool     thBusy = false;       // worker sedang memproses pekerjaan
static uint32_t          thT0 = 0;             // awal pekerjaan (untuk penjaga macet)
static WiFiClient*       thLiveClient = nullptr;
static StackType_t*      thStack = nullptr; static StaticTask_t* thTcb = nullptr;
static LGFX_Sprite EXT_RAM_BSS_ATTR       thPrev(&display);
static PsramJpeg         thJpeg;
static const char* const TH_STYLE[3]  = { "Normal", "Black & white", "Blur" };
static const char* const TH_SRCNAME[2] = { "Picsum", "Unsplash" };
static const char* const TH_KEY_FILE = "/unsplash_key.txt";

// ---- ICONPACK_V1: tab Icons ----
#include "iconpack_core.h"
#define ICP_BASE      "https://github.com/silentproject2025/ren_phone/releases/download/iconpacks/"
#define ICP_INDEX     "iconpacks.json"
#define TH_TAB_WALL   0
#define TH_TAB_ICON   1
#define TH_ICP_ROW    56      // tinggi baris (kartu 50 + jarak 6)
#define TH_ICP_TOP    94      // awal daftar, di bawah kartu status
#define TH_ICP_BTN_W  58
#define TH_ICP_BTN_H  26
#define TH_ICP_PREV   2048    // 4 mask x 512 byte per pack
static uint8_t           thTab = TH_TAB_WALL;
static volatile uint8_t  icpJobSt = 0;         // 0 diam, 1 jalan, 2 selesai ok, 3 gagal (langkah TERAKHIR worker)
static uint8_t           icpJobKind = 0;       // 1 indeks katalog, 2 berkas pack
static int               icpJobIdx = -1;       // pack yg sedang diunduh
static bool              icpDiscard = false;   // app ditutup saat unduhan jalan -> hasil dibuang
static bool              icpHaveIndex = false;
static iconpack::Pack    icpList[ICP_MAX_PACKS] EXT_RAM_BSS_ATTR;
static int               icpN = 0;
EXT_RAM_BSS_ATTR static bool              icpHave[ICP_MAX_PACKS];      // pack sudah ada di FFat (di-cache; jangan FFat.exists tiap frame)
EXT_RAM_BSS_ATTR static uint8_t           icpPrevMask[ICP_MAX_PACKS];  // bit i = pratinjau simbol i tersedia
static uint8_t*          icpPrevBuf = nullptr;        // ICP_MAX_PACKS x 2048 (PSRAM)
static int               icpPrevPos = 0;              // pratinjau dimuat satu pack per putaran loop()
static char              icpMsg[48] EXT_RAM_BSS_ATTR = "";
static float             icpScroll = 0;
static int               icpDownY = 0, icpLastX = 0, icpLastY = 0, icpPrevY = 0;
static bool              icpDrag = false, icpMoved = false;

static void thSetErr(const char* m){
  strncpy(thMsg, m, sizeof(thMsg) - 1); thMsg[sizeof(thMsg) - 1] = 0;
  thState = TH_ERR;                             // SELALU langkah terakhir task (setelah itu buffer boleh dibebaskan loop)
}
static void thSetCode(int code){
  char m[40];
  if(thJobSrc == 1 && code == 401) strcpy(m, "Unsplash key rejected");
  else if(thJobSrc == 1 && code == 403) strcpy(m, "Unsplash limit reached");
  else if(code == -100) strcpy(m, "Connect failed");
  else if(code == -101) strcpy(m, "Image too big");
  else if(code == -102) strcpy(m, "Download incomplete");
  else snprintf(m, sizeof(m), "HTTP %d", code);
  thSetErr(m);
}

// 1 = JPEG baseline, 2 = progresif, 0 = bukan JPEG
static int thJpegKind(const uint8_t* b, int n){
  int p = 2;
  if(n < 4 || b[0] != 0xFF || b[1] != 0xD8) return 0;
  while(p + 4 <= n){
    int m;
    if(b[p] != 0xFF){ p++; continue; }
    m = b[p + 1];
    if(m == 0xFF){ p++; continue; }
    if(m == 0 || m == 0x01 || m == 0xD8 || (m >= 0xD0 && m <= 0xD7)){ p += 2; continue; }
    if(m == 0xC0 || m == 0xC1) return 1;
    if(m == 0xC2) return 2;
    if(m == 0xDA) return 0;
    p += 2 + ((b[p + 2] << 8) | b[p + 3]);
  }
  return 0;
}

// ---- penampung keluaran HTTPClient::writeToStream (mengurus chunked) -> thBuf, dengan hitung progres ----
class ThSink : public Stream {
 public:
  bool over = false; size_t len = 0;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* d, size_t n) override {
    size_t room = (size_t)TH_BUF - 1 - len;
    if(n > room){ n = room; over = true; }
    if(n){ memcpy(thBuf + len, d, n); len += n; thGot = (uint32_t)len; }
    return n;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

// ---- unduh (jalan di task ber-stack PSRAM: JANGAN sentuh SD/FFat di sini) ----
// Isi thBuf (diakhiri NUL). Mengembalikan 200 bila lengkap; kode HTTP lain; -100 koneksi gagal; -101 terlalu besar; -102 tak lengkap.
static int thHttpGet(const char* url, size_t* outLen){
  WiFiClientSecure sc; HTTPClient http;
  sc.setInsecure(); sc.setTimeout(15);          // detik (WiFiClient::setTimeout), bukan ms
  if(!http.begin(sc, url)) return -100;
  http.setTimeout(15000); http.setConnectTimeout(15000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);   // picsum.photos membalas 302
  int code = rpHttpGetRetry(http, sc, String(url), 15000, true);   // NET_ADAPTIF_V1: retry kegagalan koneksi
  if(code != HTTP_CODE_OK){ http.end(); return code > 0 ? code : -100; }
  int len = http.getSize();
  if(len > (int)(TH_BUF - 1)){ http.end(); return -101; }
  thGot = 0; thTot = len > 0 ? (uint32_t)len : 0;
  size_t got = 0;
  if(len > 0){
    // Content-Length diketahui: baca sendiri dgn batas macet 12 dtk / total 60 dtk. HTTPClient::writeToStream tidak punya batas
    // waktu saat koneksi diam -> worker bisa menggantung selamanya dan app Wallpaper tak bisa dipakai lagi sampai restart.
    WiFiClient* st = http.getStreamPtr();
    uint32_t t0 = millis(), last = t0;
    while(got < (size_t)len){
      int av = st->available();
      if(av > 0){
        size_t n = (size_t)av;
        if(n > (size_t)len - got) n = (size_t)len - got;
        if(n > 2048) n = 2048;
        int r = st->readBytes(thBuf + got, n);
        if(r > 0){ got += (size_t)r; thGot = (uint32_t)got; last = millis(); }
      } else {
        if(!st->connected()) break;
        if(millis() - last > 12000UL || millis() - t0 > 60000UL) break;
        vTaskDelay(pdMS_TO_TICKS(5));
      }
    }
    http.end();
    if(got != (size_t)len) return -102;
  } else {
    ThSink sink;                                  // chunked (JSON Unsplash): writeToStream mengurus pecahan
    thLiveClient = &sc;
    http.writeToStream(&sink);
    thLiveClient = nullptr;
    http.end();
    if(sink.over) return -101;
    if(sink.len == 0) return -102;
    got = sink.len;
  }
  thBuf[got] = 0;
  *outLen = got;
  return 200;
}

// laporan unduhan ke Unsplash (pedoman API): sekali per foto yg dipakai, hasilnya tak penting
static void thDoPing(){
  char url[200];
  if(!thPingId[0] || !thKey[0]) return;
  wlUnsplashTrackUrl(url, sizeof(url), thPingId, thKey);
  thPingId[0] = 0;
  WiFiClientSecure sc; HTTPClient http;
  sc.setInsecure(); sc.setTimeout(8);
  if(!http.begin(sc, url)) return;
  http.setTimeout(8000); http.setConnectTimeout(8000);
  http.GET();
  http.end();
}

static int thJpegDraw(JPEGDRAW* pDraw){
  thPrev.pushImage(pDraw->x, pDraw->y, pDraw->iWidth, pDraw->iHeight, (lgfx::swap565_t*)pDraw->pPixels);
  return 1;
}

// thBuf (kind 1 baseline / 2 progresif) -> sprite pratinjau SCR_W x SCR_H bergaya "cover" (sama dgn loadWallpaper). Isi pesan galat sendiri.
static bool thDecodePreview(int kind, size_t n){
  thPrev.deleteSprite();
  thPrev.setPsram(true);
  if(!thPrev.createSprite(SCR_W, SCR_H)){ thSetErr("Out of PSRAM"); return false; }
  if(thPrev.getColorDepth() != 16 || !thPrev.getBuffer()){ thPrev.deleteSprite(); thSetErr("Decode failed"); return false; }
  thPrev.fillSprite(T().bg);
  if(kind == 1){
    if(!thJpeg->openRAM(thBuf, (int)n, thJpegDraw)){ thPrev.deleteSprite(); thSetErr("Decode failed"); return false; }
    int iw = thJpeg->getWidth(), ih = thJpeg->getHeight();
    int scale = 0;
    float ratio = min((float)iw / SCR_W, (float)ih / SCR_H);
    if(ratio > 4) scale = JPEG_SCALE_EIGHTH;
    else if(ratio > 2) scale = JPEG_SCALE_QUARTER;
    else if(ratio > 1) scale = JPEG_SCALE_HALF;
    int sh = (scale == JPEG_SCALE_EIGHTH) ? 3 : (scale == JPEG_SCALE_QUARTER) ? 2 : (scale == JPEG_SCALE_HALF) ? 1 : 0;
    int dx = (SCR_W - (iw >> sh)) / 2, dy = (SCR_H - (ih >> sh)) / 2;
    thJpeg->setPixelType(RGB565_BIG_ENDIAN);
    int ok = thJpeg->decode(dx, dy, scale);
    thJpeg->close();
    if(!ok){ thPrev.deleteSprite(); thSetErr("Decode failed"); return false; }
    return true;
  }
#ifdef STBI_VERSION
  int rc = wlDecodeCover565(thBuf, (int)n, SCR_W, SCR_H, (uint16_t*)thPrev.getBuffer(), true, TH_MAXPIX);
  if(rc){ thPrev.deleteSprite(); thSetErr(rc == 2 ? "Progressive too big" : "Progressive decode failed"); return false; }
  return true;
#else
  thPrev.deleteSprite(); thSetErr("Progressive JPEG unsupported"); return false;   // stb_image.h tidak ada di firmware/phone
#endif
}

// ---- ICONPACK_V1: pekerjaan worker utk tab Icons. TIDAK menyentuh FFat (task ber-stack PSRAM dilarang) ----
static void icpFail(const char* m){
  strncpy(icpMsg, m, sizeof(icpMsg) - 1); icpMsg[sizeof(icpMsg) - 1] = 0;
  icpJobSt = 3;                                  // langkah terakhir
}
static void icpFailCode(int code){
  char m[48];
  if(code == 404) strcpy(m, "Not published yet (404)");
  else if(code == -100) strcpy(m, "Connect failed");
  else if(code == -101) strcpy(m, "File too big");
  else if(code == -102) strcpy(m, "Download incomplete");
  else snprintf(m, sizeof(m), "HTTP %d", code);
  icpFail(m);
}
static void thRunIcons(){
  char url[200];
  if(icpJobKind == 1) snprintf(url, sizeof(url), "%s%s", ICP_BASE, ICP_INDEX);
  else {
    int i = icpJobIdx;
    if(i < 0 || i >= icpN){ icpFail("No pack"); return; }
    snprintf(url, sizeof(url), "%s%s", ICP_BASE, icpList[i].file);
  }
  thPhase = 1; thGot = 0; thTot = 0;
  size_t n = 0; int code = thHttpGet(url, &n);
  if(code != 200){ icpFailCode(code); return; }
  if(icpJobKind == 1){
    int sk = 0;
    int cnt = iconpack::parseIndex((const char*)thBuf, n, icpList, ICP_MAX_PACKS, &sk);
    if(cnt < 0){ icpFail("Bad catalog"); return; }
    if(cnt == 0){ icpFail(RPTR("Catalog is empty")); return; }
    icpN = cnt;
  } else thLen = (uint32_t)n;                    // SHA + tulis FFat dikerjakan loop() (icpFinish)
  icpJobSt = 2;                                  // langkah terakhir
}
static void thRun(){
  char url[400];
  if(icpJobSt == 1){ thRunIcons(); return; }     // ICONPACK_V1
  thDoPing();                                    // laporan foto sebelumnya (kalau ada)
  if(!thJobImg) return;
  if(thJobSrc == 1 && thJobList){
    thPhase = 0;
    wlUnsplashApiUrl(url, sizeof(url), thJobQ, thJobPage, WL_MAX_ITEMS, SCR_W >= SCR_H, thKey);
    size_t n = 0; int code = thHttpGet(url, &n);
    if(code != 200){ thSetCode(code); return; }
    int tp = -1;
    int cnt = wlParseUnsplash((const char*)thBuf, (int)n, thItems, WL_MAX_ITEMS, &tp);
    if(cnt <= 0){ thSetErr(thJobQ[0] ? RPTR("No results") : "Empty response"); return; }
    thCount = cnt; thPage = thJobPage; thTotalPages = tp; thPos = 0; thJobPick = 0;
  }
  thNewId[0] = 0; thNewAuthor[0] = 0;
  if(thJobSrc == 1){
    if(thJobPick < 0 || thJobPick >= thCount){ thSetErr(RPTR("No photo")); return; }
    WlItem* it = &thItems[thJobPick];
    wlUnsplashImageUrl(url, sizeof(url), it->raw, SCR_W, SCR_H, thJobStyle);
    strncpy(thNewId, it->id, sizeof(thNewId) - 1); thNewId[sizeof(thNewId) - 1] = 0;
    strncpy(thNewAuthor, it->author, sizeof(thNewAuthor) - 1); thNewAuthor[sizeof(thNewAuthor) - 1] = 0;
    thPos = thJobPick + 1;                       // foto yg gagal diunduh tidak diulang terus
  } else {
    wlPicsumUrl(url, sizeof(url), SCR_W, SCR_H, (unsigned long)thJobSeed, thJobStyle);
  }
  thPhase = 1;
  size_t n = 0; int code = thHttpGet(url, &n);
  if(code != 200){ thSetCode(code); return; }
  int kind = thJpegKind(thBuf, (int)n);
  if(kind == 0){ thSetErr("Not a valid JPEG"); return; }
  thPhase = 2;
  if(!thDecodePreview(kind, n)) return;
  int srcKind = kind;
  if(kind == 2){
    // WALL_STABLE_V1: progresif -> baseline SEKARANG, di task (dulu di loop() saat Apply: UI beku 1-3 dtk + butuh 160 KB PSRAM baru).
    // thBuf (JPEG progresif asli) sudah tak dipakai sesudah didekode, jadi hasil encode menimpanya.
    size_t el = wlJpegEncode565((const uint16_t*)thPrev.getBuffer(), true, SCR_W, SCR_H, 88, thBuf, TH_BUF);
    if(!el) el = wlJpegEncode565((const uint16_t*)thPrev.getBuffer(), true, SCR_W, SCR_H, 72, thBuf, TH_BUF);
    if(!el){ thPrev.deleteSprite(); thSetErr("Convert failed"); return; }
    n = el;
  }
  thKind = (uint8_t)srcKind; thLen = (uint32_t)n;
  thShownSrc = thJobSrc; thShownIdx = thJobPick; thShownSeed = thJobSeed;
  strcpy(thShownId, thNewId); strcpy(thShownAuthor, thNewAuthor);
  thState = TH_PREVIEW;                          // langkah terakhir: setelah ini loop() boleh memakai thPrev / thBuf
}
// WALL_STABLE_V1: worker permanen. Dulu tiap unduhan membuat task baru lalu vTaskDelete(NULL) dgn TCB + stack STATIS yg
// langsung dipakai ulang; sebelum idle task selesai membersihkan, task baru menimpa TCB lama -> daftar FreeRTOS rusak
// -> crash di IDLE. Sekarang task dibuat sekali dan menunggu notifikasi.
static void thTaskFunc(void*){
  for(;;){
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    thRun();
    thBusy = false;                              // langkah terakhir pekerjaan
  }
}
// konteks loop(): serahkan pekerjaan ke worker
static bool thKick(){
  if(thBusy) return false;
  if(!thWorkerH){
    BaseType_t r = createTaskPsramStack(thTaskFunc, "thTask", 20480, NULL, &thStack, &thTcb, &thWorkerH, 1);
    if(r != pdPASS){ thWorkerH = NULL; return false; }
  }
  thT0 = millis();
  thBusy = true;
  xTaskNotifyGive(thWorkerH);
  return true;
}

// ---- kunci Unsplash (konteks loop()): /unsplash_key.txt di SD (FFat bila tak ada SD); dienkripsi di tempat seperti nasa_key.txt ----
static bool thFsExists(const char* p){ return sdReady ? SD_MMC.exists(p) : (ffatReady ? FFat.exists(p) : false); }
static bool thLoadKey(){
  thKey[0] = 0;
  if(!sdReady && !ffatReady) return false;
  File f;
  if(!thFsExists(TH_KEY_FILE)){                  // buat contoh berkas, lalu minta pengguna mengisinya
    if(sdReady) f = SD_MMC.open(TH_KEY_FILE, FILE_WRITE); else f = FFat.open(TH_KEY_FILE, FILE_WRITE);
    if(f){
      f.print("# Unsplash Access Key for the Wallpaper app.\r\n");
      f.print("# Get a free one at https://unsplash.com/developers (New Application).\r\n");
      f.print("# Paste it on a line below (no quotes). It is encrypted on first use.\r\n");
      f.close();
    }
    return false;
  }
  if(sdReady) f = SD_MMC.open(TH_KEY_FILE, FILE_READ); else f = FFat.open(TH_KEY_FILE, FILE_READ);
  if(!f) return false;
  String key = ""; bool migrate = false;
  while(f.available()){
    String line = sanitizeKeyLine(f.readStringUntil('\n'));
    if(line.length() && line.charAt(0) != '#'){
      String dec; int kd = keyDecode(line, dec);
      if(kd == 1) key = dec;
      else if(kd == 0){ key = line; migrate = true; }
      break;                                     // kd == -1: terenkripsi perangkat lain -> dianggap kosong
    }
  }
  f.close();
  if(key.length() < 16 || (size_t)key.length() >= sizeof(thKey) || key.indexOf(' ') >= 0) return false;
  if(migrate){
    File w;
    if(sdReady) w = SD_MMC.open(TH_KEY_FILE, FILE_WRITE); else w = FFat.open(TH_KEY_FILE, FILE_WRITE);
    if(w){
      w.print("# Unsplash Access Key, stored encrypted (enc1:...) and readable only on this device.\r\n");
      w.print("# To change it: delete the line below and paste a new key (plain text); it is encrypted again.\r\n");
      w.print(keyEncode(key)); w.print("\r\n"); w.close();
    }
  }
  strncpy(thKey, key.c_str(), sizeof(thKey) - 1); thKey[sizeof(thKey) - 1] = 0;
  return true;
}

// ---- simpan + terapkan (konteks loop()) ----
static void thRm(const char* p){
  if(sdReady) SD_MMC.remove(p);
  else if(ffatReady) FFat.remove(p);
}
// buang pratinjau + buffer (konteks loop(), tidak ada task yg jalan)
static void thRelease(){
  thPrev.deleteSprite();
  if(thBuf){ heap_caps_free(thBuf); thBuf = nullptr; }
  if(thItems){ heap_caps_free(thItems); thItems = nullptr; }
  thLen = 0; thCount = 0; thPos = 0; thPage = 0; thTotalPages = -1; thFresh = true;
}
// WALL_STABLE_V1: tulis lewat berkas sementara + potongan 4 KB, lalu rename. Satu f.write() besar ke FFat (SD tak terdeteksi)
// menahan loop() lama dgn cache flash mati berulang (WiFi core 0 ikut terhenti); potongan + yield menjaga UI/WiFi tetap hidup,
// dan listrik putus di tengah jalan tidak lagi meninggalkan wallpaper terpotong.
static bool thSaveFile(const char* dst, const uint8_t* data, size_t len){
  const char* tmp = "/wallpaper.tmp";
  File f;
  if(sdReady) f = SD_MMC.open(tmp, FILE_WRITE); else f = FFat.open(tmp, FILE_WRITE);
  if(!f) return false;
  size_t off = 0; bool ok = true;
  while(off < len){
    size_t n = len - off; if(n > 4096) n = 4096;
    if(f.write(data + off, n) != n){ ok = false; break; }
    off += n;
    vTaskDelay(1);
  }
  f.close();
  if(!ok){ thRm(tmp); return false; }
  if(thFsExists(dst)) thRm(dst);
  bool rn = sdReady ? SD_MMC.rename(tmp, dst) : FFat.rename(tmp, dst);
  if(!rn){ thRm(tmp); return false; }
  return true;
}
static void thApplyNow(){
  if(thState != TH_PREVIEW) return;
  bool ok = false; const char* why = RPTR("Save failed");
  if(thPrev.width() != SCR_W || thPrev.height() != SCR_H) why = "Screen rotated, tap New";
  else if(!sdReady && !ffatReady) why = "No SD / flash storage";
  else if(!thBuf || !thLen) why = "Convert failed";
  else {
    const char* dst = (SCR_W >= SCR_H) ? WALLPAPER_FILE_L : WALLPAPER_FILE_P;   // sama dgn wallpaperResolve()
    ok = thSaveFile(dst, thBuf, thLen);          // thBuf sudah JPEG baseline (progresif di-encode di worker)
#if RP_SD_REMOTE
    if(ok) wpcInvalidate(dst);                   // WPPIPE_V1: cache Luckfox utk file ini usang
#endif
    if(ok){
#if RP_SD_REMOTE   // WP_FFAT_V1
      if(sdReady && ffatReady && FFat.exists(dst)) FFat.remove(dst);
#endif
      if(thFsExists("/apps/theme/data/wallpaper1.jpg")) thRm("/apps/theme/data/wallpaper1.jpg");   // sisa app ELF lama: menang atas file di root
      if(thFsExists("/apps/theme/data/wallpaper2.jpg")) thRm("/apps/theme/data/wallpaper2.jpg");
      ok = loadWallpaper();
      if(!ok) why = "Decode failed";
    }
  }
  if(ok){
    if(thShownSrc == 1 && thShownId[0]){ strncpy(thPingId, thShownId, sizeof(thPingId) - 1); thPingId[sizeof(thPingId) - 1] = 0; }
    thPrev.deleteSprite();
    if(thBuf){ heap_caps_free(thBuf); thBuf = nullptr; }
    thLen = 0; thState = TH_OK; showToast("Wallpaper applied");
  } else { thSetErr(why); vibError(); }
  needRedraw = true;
}
static void thReset(){
  thRm("/wallpaper1.jpg"); thRm("/wallpaper2.jpg");
#if RP_SD_REMOTE   // WP_FFAT_V1
  if(ffatReady){ FFat.remove("/wallpaper1.jpg"); FFat.remove("/wallpaper2.jpg"); }
#endif
  thRm("/apps/theme/data/wallpaper1.jpg"); thRm("/apps/theme/data/wallpaper2.jpg");
  loadWallpaper();                               // tidak ada sumber -> Home kembali ke warna solid tema
  thState = TH_IDLE; thMsg[0] = 0;
  showToast("Wallpaper removed"); needRedraw = true;
}

// ---- ICONPACK_V1: logika tab Icons di konteks loop() (FFat BOLEH disentuh di sini) ----
static void icpRefreshStates(){
  for(int i = 0; i < icpN; i++) icpHave[i] = icpHasPack(icpList[i].id);
  icpPrevPos = 0;                                // pratinjau dimuat ulang, satu pack per putaran loop()
  memset(icpPrevMask, 0, sizeof(icpPrevMask));
}
static void icpFreeBuf(){
  if(thBuf && thState != TH_PREVIEW){ heap_caps_free(thBuf); thBuf = nullptr; }
}
// hasil worker -> pasang ke FFat (SHA-256 + format dicek di icpInstall)
static void icpFinish(){
  uint8_t st = icpJobSt, kind = icpJobKind;
  icpJobSt = 0; icpJobKind = 0;
  if(icpDiscard){ icpDiscard = false; thRelease(); needRedraw = true; return; }   // app ditutup saat unduhan jalan
  if(st == 3){
    if(kind == 1){ icpHaveIndex = false; icpN = 0; }
    vibError();
  } else if(kind == 1){
    icpHaveIndex = true; icpMsg[0] = 0;
    icpRefreshStates();
  } else {
    int i = icpJobIdx;
    if(i < 0 || i >= icpN || !thBuf) snprintf(icpMsg, sizeof(icpMsg), "Download lost");
    else {
      int rc = icpInstall(icpList[i].id, thBuf, thLen, icpList[i].sha);
      if(rc == 0){ icpMsg[0] = 0; icpRefreshStates(); showToast("Pack downloaded"); }
      else {
        snprintf(icpMsg, sizeof(icpMsg), "%s", rc == 1 ? "Checksum mismatch" : (rc == 2 ? "Bad pack file" : "SD card write failed"));
        vibError();
      }
    }
  }
  icpFreeBuf();
  needRedraw = true;
}
// tiap putaran loop(): hasil worker, pratinjau (satu pack per putaran), animasi titik
static void icpTick(){
  if(icpJobSt == 2 || icpJobSt == 3) icpFinish();
  if(thTab == TH_TAB_ICON && icpHaveIndex && icpPrevPos < icpN && curScreen() == SCR_THEME){
    if(!icpPrevBuf) icpPrevBuf = (uint8_t*)heap_caps_calloc(ICP_MAX_PACKS, TH_ICP_PREV, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(icpPrevBuf){
      int i = icpPrevPos++;
      icpPrevMask[i] = icpHave[i] ? (uint8_t)icpPreview(icpList[i].id, icpPrevBuf + (size_t)i * TH_ICP_PREV) : 0;
      needRedraw = true;
    } else icpPrevPos = icpN;                    // tanpa PSRAM: tanpa pratinjau, daftar tetap jalan
  }
  if(thTab == TH_TAB_ICON && icpJobSt == 1 && curScreen() == SCR_THEME){
    static uint32_t lastIc = 0; uint32_t now = millis();
    if(now - lastIc >= 120UL){ lastIc = now; needRedraw = true; }
  }
}
// siapkan buffer + worker utk pekerjaan jaringan tab Icons. false = tidak bisa mulai (pesan sudah ditampilkan)
static bool icpKick(uint8_t kind, int idx){
  if(icpJobSt != 0 || thBusy || thState == TH_LOADING){ showToast("Please wait"); return false; }
  if(WiFi.status() != WL_CONNECTED){ showToast(RPTR("WiFi not connected")); vibError(); return false; }
  if(kind == 2 && !ffatReady){ showToast("Flash storage not ready"); vibError(); return false; }
  if(thState == TH_ERR || thState == TH_OK){ thState = TH_IDLE; thMsg[0] = 0; }   // supaya thLoopTick tak membebaskan thBuf
  if(!thBuf) thBuf = (uint8_t*)heap_caps_malloc(TH_BUF, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!thBuf){ showToast("Out of PSRAM"); vibError(); return false; }
  nasaHeapReadyForTask();
  if(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) < 8192){ showToast("Low memory, close other apps"); vibError(); return false; }
  if(kind == 1){ icpN = 0; icpHaveIndex = false; }
  icpJobKind = kind; icpJobIdx = idx; icpMsg[0] = 0; icpDiscard = false;
  thPhase = 1; thGot = 0; thTot = 0;
  icpJobSt = 1;
  if(!thKick()){ icpJobSt = 0; icpJobKind = 0; showToast("Task failed"); vibError(); return false; }
  needRedraw = true;
  return true;
}
static void icpOpenTab(){
  if(thState == TH_PREVIEW){                     // pratinjau wallpaper memakai thBuf -> buang dulu
    thPrev.deleteSprite();
    if(thBuf){ heap_caps_free(thBuf); thBuf = nullptr; }
    thState = TH_IDLE;
  } else if(thState == TH_ERR || thState == TH_OK){ thState = TH_IDLE; thMsg[0] = 0; }
  thTab = TH_TAB_ICON; icpScroll = 0; icpDrag = false;
  if(kbVisible && kbTarget == &thQuery){ kbVisible = false; kbTarget = nullptr; }
  if(icpHaveIndex) icpRefreshStates();
  else if(icpJobSt == 0 && !thBusy) icpKick(1, -1);
  needRedraw = true;
}

// dipanggil dari loop() tiap putaran (murah): simpan hasil, bebaskan buffer, animasi loading
void thLoopTick(){
  if(thWantApply){ thWantApply = false; thApplyNow(); }
  else if(thState == TH_ERR && thBuf && icpJobSt != 1){ heap_caps_free(thBuf); thBuf = nullptr; }   // ICONPACK_V1: jangan bebaskan buffer unduhan pack
  icpTick();
  if(thDiscard && thState != TH_LOADING && !thBusy){ thDiscard = false; thRelease(); if(thState != TH_ERR) thState = TH_IDLE; }
  if(thState == TH_PREVIEW && (thPrev.width() != SCR_W || thPrev.height() != SCR_H)){   // layar diputar
    thRelease(); thState = TH_IDLE; needRedraw = true;
  }
  if(thState == TH_LOADING && curScreen() == SCR_THEME){
    // WALL_STABLE_V1: dulu needRedraw tiap putaran loop() -> kartu kaca + wallpaper penuh digambar ulang sekencang mungkin dan
    // merebut CPU core 1 dari worker (unduh/dekode jadi lebih lama). Cukup ~8 fps utk animasi titik dan persen.
    static uint32_t lastRd = 0; uint32_t now = millis();
    if(now - lastRd >= 120UL){ lastRd = now; needRedraw = true; }
  }
  // penjaga macet: unduhan tanpa kemajuan > 45 dtk -> putuskan soket supaya worker lepas (hanya jalur chunked yg bisa menggantung)
  if(thBusy && thLiveClient && millis() - thT0 > 45000UL){ thLiveClient->stop(); thT0 = millis(); }
}

// same = unduh ULANG foto yg sedang dipratinjau (mis. setelah ganti gaya); selain itu foto berikutnya
static void thStart(bool same){
  if(thState == TH_LOADING) return;
  if(thBusy){ showToast("Please wait"); return; }
  if(WiFi.status() != WL_CONNECTED){ showToast(RPTR("WiFi not connected")); vibError(); return; }
  if(!sdReady && !ffatReady){ showToast("No SD / flash storage"); vibError(); return; }
  uint8_t src = same ? thShownSrc : thSrc;
  bool needList = false; int pick = 0, page = 0;
  if(src == 1){
    if(!thLoadKey()){ thSetErr("Add key to /unsplash_key.txt"); vibError(); needRedraw = true; return; }
    if(!thItems) thItems = (WlItem*)heap_caps_calloc(WL_MAX_ITEMS, sizeof(WlItem), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(!thItems){ thSetErr("Out of PSRAM"); vibError(); needRedraw = true; return; }
    if(same) pick = thShownIdx;
    else {
      if(thFresh){ thCount = 0; thPos = 0; thPage = 0; thTotalPages = -1; thFresh = false; }
      if(thPos >= thCount){
        needList = true; page = thPage + 1;
        if(thQApplied[0] && thTotalPages > 0 && page > thTotalPages) page = 1;   // habis -> kembali ke halaman 1
      }
      pick = needList ? 0 : thPos;
    }
  }
  if(!thBuf) thBuf = (uint8_t*)heap_caps_malloc(TH_BUF, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!thBuf){ thSetErr("Out of PSRAM"); vibError(); needRedraw = true; return; }
  thPrev.deleteSprite();                         // pratinjau lama dibuang di sini; task membuat yang baru
  nasaHeapReadyForTask();                        // lihat catatan "v63 FIX": cek/bersihkan RAM internal SEBELUM task dibuat
  if(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) < 8192){   // WALL_STABLE_V1: TLS pasti gagal/crash kalau RAM internal setipis ini
    thSetErr("Low memory, close other apps"); vibError(); needRedraw = true; return;
  }
  thJobSrc = src; thJobStyle = thStyle; thJobImg = true; thJobList = needList; thJobPage = page; thJobPick = pick;
  thJobSeed = same ? thShownSeed : (esp_random() % 1000000UL);
  strncpy(thJobQ, thQApplied, sizeof(thJobQ) - 1); thJobQ[sizeof(thJobQ) - 1] = 0;
  thPhase = (needList ? 0 : 1); thGot = 0; thTot = 0; thMsg[0] = 0; thDiscard = false; thWantApply = false;
  thState = TH_LOADING;
  if(!thKick()){ thSetErr("Task failed"); vibError(); }
  needRedraw = true;
}

// terapkan teks di kotak cari sebagai pencarian baru
static void thSubmit(){
  if(thState == TH_LOADING){ showToast("Please wait"); return; }
  if(thSrc != 1){ thSrc = 1; showToast("Source: Unsplash"); }
  wlCleanQuery(thQuery.c_str(), thQApplied, sizeof(thQApplied));
  thFresh = true;
  thStart(false);
}
static bool thQueryChanged(){
  char q[WL_QUERY_LEN + 1]; wlCleanQuery(thQuery.c_str(), q, sizeof(q));
  return strcmp(q, thQApplied) != 0;
}
static void thNext(){ if(thSrc == 1 && thQueryChanged()) thSubmit(); else thStart(false); }

// ---- UI ----
// geometri dipakai bareng oleh gambar DAN hit-test
static void thGeo(int* styleY, int* rowY, int* bh){
  *bh = 32; *rowY = SCR_H - BACK_H - 9 - *bh; *styleY = *rowY - *bh - 8;
}
// ICONPACK_V1: header sekarang = judul + tab (y 22..56); kotak cari pindah ke baris sendiri (y 60..94)
#define TH_SEARCH_Y   60
static bool thHitBox(int x, int y){ return y >= TH_SEARCH_Y + 4 && y <= TH_SEARCH_Y + 32 && x >= 8 && x <= SCR_W - 10 - TH_GO_W - 4; }
static bool thHitGo(int x, int y){ return y >= TH_SEARCH_Y + 4 && y <= TH_SEARCH_Y + 32 && x > SCR_W - 10 - TH_GO_W - 4 && x <= SCR_W - 6; }
static bool thHitTabs(int x, int y){ return y >= 24 && y <= 54 && x >= 70; }
static int  thTabAt(int x){ return x < 70 + (SCR_W - 10 - 70) / 2 ? TH_TAB_WALL : TH_TAB_ICON; }
// kolom tombol baris bawah: n = 2 (New | Reset) atau 3 (Apply | Next | Discard)
static void thCols(int n, int* cx, int* cwid){
  int cw = SCR_W - 16;
  int a = (n == 3) ? cw * 40 / 100 : cw * 62 / 100;
  int b = (n == 3) ? cw * 30 / 100 : cw - a - 8;
  cx[0] = 8; cwid[0] = a;
  cx[1] = 8 + a + 8; cwid[1] = b;
  if(n == 3){ cx[2] = cx[1] + b + 8; cwid[2] = cw - a - b - 16; }
}
static void thBtn(LGFX_Sprite& s, int x, int y, int w, int h, const char* t, bool primary, bool on){
  if(primary) nyxAaRR(s, x, y, w, h, h / 2, on ? T().accent : T().divider);
  else drawGlassCard(s, x, y, w, h, h / 2, T().surface2, 190);
  s.setTextSize(1);
  s.setTextColor(!on ? T().subtext : (primary ? T().bg : T().text));
  s.setCursor(x + (w - s.textWidth(t)) / 2, y + (h - 8) / 2); s.print(t);
}
// Font0 hanya ASCII: huruf non-ASCII (UTF-8) jadi '?'
static void thAscii(char* dst, const char* src, int cap){
  int n = 0;
  for(; *src && n + 1 < cap; src++){
    uint8_t c = (uint8_t)*src;
    if(c >= 0x80){ if(c >= 0xC0) dst[n++] = '?'; }
    else dst[n++] = (char)c;
  }
  dst[n] = 0;
}
static void thFit(LGFX_Sprite& s, char* b, int maxW){
  int n = (int)strlen(b); bool cut = false;
  while(n > 3 && s.textWidth(b) > maxW){ b[--n] = 0; cut = true; }
  if(cut){ b[n - 1] = '.'; b[n - 2] = '.'; }
}

// ---- ICONPACK_V1: tampilan tab Icons ----
static const char TH_PREV_SYM[4] = { 'p', 'm', 'k', '@' };   // urutan SAMA dgn icpPreview()
static const uint8_t* thBuiltinMask(char sym){
  for(int i = 0; i < NYX_ICON_COUNT; i++) if(nyxIconTbl[i].sym == sym) return nyxIconTbl[i].m;
  return nullptr;
}
static int icpListBot(){ return backY() - 4; }
static int icpRows(){ return 1 + icpN; }                      // baris 0 = Phosphor bawaan
static void icpClampScroll(){
  float maxS = (float)(icpRows() * TH_ICP_ROW - (icpListBot() - TH_ICP_TOP));
  if(maxS < 0) maxS = 0;
  if(icpScroll > maxS) icpScroll = maxS;
  if(icpScroll < 0) icpScroll = 0;
}
// geometri satu baris (dipakai DRAW dan HIT-TEST). y = tepi atas baris di layar
static void icpRowGeo(int y, int idx, int* btnX, int* btnY, int* delX, bool* hasDel){
  int w = SCR_W - 16, h = TH_ICP_ROW - 6;
  *btnX = 8 + w - 8 - TH_ICP_BTN_W; *btnY = y + (h - TH_ICP_BTN_H) / 2;
  *hasDel = (idx >= 0 && icpHave[idx]);
  *delX = *btnX - 4 - 22;
}
static void icpDrawRow(LGFX_Sprite& s, int y, int idx){
  const bool isDef = (idx < 0);
  const char* id = isDef ? "" : icpList[idx].id;
  const bool active = icpIsActive(id);
  const bool have = isDef || icpHave[idx];
  const bool dl = (icpJobSt == 1 && icpJobKind == 2 && icpJobIdx == idx);
  const bool busy = (icpJobSt == 1);
  int w = SCR_W - 16, h = TH_ICP_ROW - 6;
  drawGlassCard(s, 8, y, w, h, 14, T().surface, 200);
  int bx, by, dx; bool hasDel; icpRowGeo(y, idx, &bx, &by, &dx, &hasDel);
  // pratinjau 4 ikon (hanya yg ikonnya tersedia: bawaan atau sudah diunduh)
  int px1 = hasDel ? dx - 4 : bx - 4;
  int px0 = px1 - 4 * 24;
  bool showPrev = isDef || (have && icpPrevBuf && icpPrevMask[idx] != 0);
  int textR = showPrev ? px0 - 6 : px1 - 4;
  uint16_t chip = blend565(T().bg, T().text, 36);
  if(showPrev){
    for(int i = 0; i < 4; i++){
      const uint8_t* m = isDef ? thBuiltinMask(TH_PREV_SYM[i]) : ((icpPrevMask[idx] & (1 << i)) ? icpPrevBuf + (size_t)idx * TH_ICP_PREV + i * ICP_MASK_BYTES : nullptr);
      int cx = px0 + 12 + i * 24, cy = y + h / 2;
      modernIconBase(s, cx, cy, 10, chip);
      if(m) nyxIconDrawMask(s, m, cx, cy, 10, appIconInk(chip));
    }
  }
  // nama + info
  char nm[32], sub[48];
  thAscii(nm, isDef ? "Tabler" : icpList[idx].name, sizeof(nm));
  if(isDef) snprintf(sub, sizeof(sub), "Built-in  bold");
  else snprintf(sub, sizeof(sub), "%s  %s  %lu KB", icpList[idx].lic, icpList[idx].style, (unsigned long)((icpList[idx].size + 1023UL) / 1024UL));
  { char t[48]; thAscii(t, sub, sizeof(t)); strcpy(sub, t); }
  thFit(s, nm, textR - 20); thFit(s, sub, textR - 20);
  s.setTextColor(T().text);    s.setCursor(20, y + 11); s.print(nm);
  s.setTextColor(T().subtext); s.setCursor(20, y + 27); s.print(sub);
  // tombol hapus (pack terunduh)
  if(hasDel){
    nyxAaRR(s, dx, by + 2, 22, 22, 11, T().divider);
    s.setTextColor(T().danger); s.setCursor(dx + (22 - s.textWidth("x")) / 2, by + 2 + 7); s.print("x");
  }
  // tombol aksi
  if(active){
    nyxAaRR(s, bx, by, TH_ICP_BTN_W, TH_ICP_BTN_H, TH_ICP_BTN_H / 2, T().good);
    s.setTextColor(T().bg); s.setCursor(bx + (TH_ICP_BTN_W - s.textWidth("Active")) / 2, by + (TH_ICP_BTN_H - 8) / 2); s.print("Active");
  } else if(dl){
    char b[12];
    if(thTot > 0) snprintf(b, sizeof(b), "%lu%%", (unsigned long)(thGot * 100UL / thTot));
    else snprintf(b, sizeof(b), "%lu KB", (unsigned long)(thGot / 1024UL));
    thBtn(s, bx, by, TH_ICP_BTN_W, TH_ICP_BTN_H, b, false, false);
  } else if(have) thBtn(s, bx, by, TH_ICP_BTN_W, TH_ICP_BTN_H, "Use", true, !busy);
  else thBtn(s, bx, by, TH_ICP_BTN_W, TH_ICP_BTN_H, "Get", true, !busy);
}
static void icpDrawTab(LGFX_Sprite& s){
  // kartu status / muat ulang
  drawGlassPanel(s, 4, 60, SCR_W - 8, 30, 12, T().surface, 200);
  char l[64]; uint16_t c = T().subtext;
  if(icpJobSt == 1 && icpJobKind == 1){
    int d = (int)((millis() / 350UL) % 4UL);
    snprintf(l, sizeof(l), "Loading catalog%s", "..." + (3 - d)); c = T().accent;
  } else if(icpMsg[0]){ snprintf(l, sizeof(l), "%s  -  tap to retry", icpMsg); c = T().danger; }
  else if(icpHaveIndex) snprintf(l, sizeof(l), "%d packs online  -  tap to refresh", icpN);
  else snprintf(l, sizeof(l), "Tap to load the catalog");
  thFit(s, l, SCR_W - 36);
  s.setTextColor(c); s.setCursor(16, 71); s.print(l);
  // daftar (digulir, dipotong di antara kartu status dan tombol Back)
  icpClampScroll();
  int top = TH_ICP_TOP, bot = icpListBot();
  s.setClipRect(0, top, SCR_W, bot - top);
  for(int i = 0; i < icpRows(); i++){
    int y = top + i * TH_ICP_ROW - (int)icpScroll;
    if(y + TH_ICP_ROW < top || y > bot) continue;
    icpDrawRow(s, y, i - 1);
  }
  s.clearClipRect();
}
static void icpTap(int x, int y){
  int top = TH_ICP_TOP;
  int row = (y - top + (int)icpScroll) / TH_ICP_ROW;
  if(y < top || row < 0 || row >= icpRows()) return;
  int idx = row - 1;
  int ry = top + row * TH_ICP_ROW - (int)icpScroll;
  int bx, by, dx; bool hasDel; icpRowGeo(ry, idx, &bx, &by, &dx, &hasDel);
  const char* id = (idx < 0) ? "" : icpList[idx].id;
  bool onBtn = (x >= bx - 4 && x < bx + TH_ICP_BTN_W + 6);
  bool onDel = (hasDel && x >= dx - 4 && x < dx + 26);
  if(onDel && !onBtn){
    vibTap();
    if(icpJobSt == 1){ showToast("Please wait"); return; }
    icpRemovePack(id); icpRefreshStates();
    showToast("Pack removed"); needRedraw = true; return;
  }
  if(!onBtn) return;
  if(icpIsActive(id) && (idx < 0 || icpHave[idx])) return;       // sudah aktif
  vibTap();
  if(idx < 0 || icpHave[idx]){
    if(icpUse(id)) showToast(idx < 0 ? "Icons: built-in" : "Icon pack applied");
    else { showToast("Could not load pack"); vibError(); }
    needRedraw = true; return;
  }
  icpKick(2, idx);                                               // Get
}
static void icpTouch(int x, int y, bool held, bool isNew){
  if(isNew){
    icpLastX = x; icpLastY = y;
    if(isBack(x, y)){ navBack(); return; }
    if(thHitTabs(x, y)){ if(thTabAt(x) == TH_TAB_WALL){ vibTap(); thTab = TH_TAB_WALL; needRedraw = true; } return; }
    if(y >= 60 && y <= 90){ vibTap(); if(icpJobSt == 0) icpKick(1, -1); else showToast("Please wait"); return; }
    icpDrag = (y >= TH_ICP_TOP && y <= icpListBot()); icpDownY = y; icpPrevY = y; icpMoved = false;
    return;
  }
  if(!held){                                                     // jari dilepas: ketukan = aksi baris
    if(icpDrag && !icpMoved) icpTap(icpLastX, icpLastY);
    icpDrag = false; return;
  }
  icpLastX = x; icpLastY = y;
  if(!icpDrag) return;
  if(abs(y - icpDownY) > 8) icpMoved = true;
  icpScroll += (float)(icpPrevY - y); icpPrevY = y;
  icpClampScroll();
  needRedraw = true;
}

void thEnter(){ if(thState != TH_LOADING) thState = TH_IDLE; thMsg[0] = 0; thDiscard = false; thTab = TH_TAB_WALL; icpDiscard = false; }
void thExit(){
  if(kbVisible && kbTarget == &thQuery){ kbVisible = false; kbTarget = nullptr; }
  thWantApply = false;
  if(icpPrevBuf){ heap_caps_free(icpPrevBuf); icpPrevBuf = nullptr; }   // ICONPACK_V1: pratinjau pack hanya hidup selama app terbuka
  icpPrevPos = 0;
  if(icpJobSt == 1){ icpDiscard = true; return; }          // unduhan pack dibuang saat selesai (loop -> icpFinish)
  if(thState == TH_LOADING){ thDiscard = true; return; }   // unduhan dibuang saat selesai (loop -> thLoopTick)
  thRelease();
  if(thState != TH_ERR) thState = TH_IDLE;
  if(thPingId[0] && thKey[0] && !thBusy && WiFi.status() == WL_CONNECTED){   // laporkan foto Unsplash terakhir yg dipakai
    thJobImg = false;
    thKick();
  }
}

void drawTheme(LGFX_Sprite& s){
  uint8_t st = thState;
  bool kbOn = kbVisible && kbTarget == &thQuery;
  if(st == TH_PREVIEW && thPrev.getBuffer() && thPrev.width() == SCR_W && thPrev.height() == SCR_H) thPrev.pushSprite(&s, 0, 0);
  else if(!wallpaperBackdrop(s)) iosBackdrop(s);   // GLASS_PANEL_V1
  drawStatusBar(s);
  s.unloadFont(); s.setFont(&lgfx::fonts::Font0); s.setTextSize(1);
  int cw = SCR_W - 16;
  uint16_t chip = blend565(T().bg, T().text, 28);
  // ICONPACK_V1: kepala = judul + dua tab (Wallpaper | Icons)
  drawGlassPanel(s, 4, 22, SCR_W - 8, 34, 12, T().surface, 200);
  iosTitle(s, 10, 26, RPTR("Theme"));
  {
    int tx = 70, tw = (SCR_W - 10 - tx - 6) / 2;
    static const char* const TN[2] = { "Wallpaper", "Icons" };
    for(int i = 0; i < 2; i++){
      int x0 = tx + i * (tw + 6); bool on = (thTab == i);
      nyxAaRR(s, x0, 28, tw, 22, 11, on ? T().accent : chip);
      s.setTextColor(on ? T().bg : T().subtext);
      s.setCursor(x0 + (tw - s.textWidth(TN[i])) / 2, 35); s.print(TN[i]);
    }
  }
  if(thTab == TH_TAB_ICON){ icpDrawTab(s); drawBack(s); drawToast(s); return; }
  // baris cari: kotak + tombol Search
  drawGlassPanel(s, 4, TH_SEARCH_Y, SCR_W - 8, 34, 12, T().surface, 200);
  int bx = 14, bw = SCR_W - 10 - TH_GO_W - 4 - bx;
  bool uns = (thSrc == 1);
  nyxAaRR(s, bx, TH_SEARCH_Y + 7, bw, 20, 10, chip);
  char q[44]; strncpy(q, thQuery.c_str(), sizeof(q) - 1); q[sizeof(q) - 1] = 0;
  { char qa[44]; thAscii(qa, q, sizeof(qa)); strcpy(q, qa); }
  thFit(s, q, bw - 20);
  s.setTextColor(q[0] ? T().text : T().subtext);
  s.setCursor(bx + 10, TH_SEARCH_Y + 13); s.print(q[0] ? q : (uns ? "search keyword" : "keyword (Unsplash)"));
  if(kbOn && q[0]){ int cx = bx + 11 + s.textWidth(q); if(cx < bx + bw - 8) s.fillRect(cx, TH_SEARCH_Y + 11, 1, 12, T().accent); }
  nyxAaRR(s, SCR_W - 10 - TH_GO_W, TH_SEARCH_Y + 7, TH_GO_W, 20, 10, uns ? T().accent : T().divider);
  s.setTextColor(uns ? T().bg : T().subtext);
  s.setCursor(SCR_W - 10 - TH_GO_W + (TH_GO_W - s.textWidth(RPTR("Search"))) / 2, TH_SEARCH_Y + 13); s.print(RPTR("Search"));
  // panel status
  drawGlassPanel(s, 8, TH_SEARCH_Y + 38, cw, 44, 14, T().surface, 190);
  char l1[64], l2[64], t[64];
  if(st == TH_PREVIEW){
    if(thShownSrc == 1){
      char au[WL_AUTH_LEN]; thAscii(au, thShownAuthor, sizeof(au));
      snprintf(l1, sizeof(l1), "Photo by %s / Unsplash", au[0] ? au : "?");
    } else snprintf(l1, sizeof(l1), "Picsum  #%lu", (unsigned long)thShownSeed);
  } else snprintf(l1, sizeof(l1), "%s  %dx%d", TH_SRCNAME[thSrc], SCR_W, SCR_H);
  uint16_t c2 = T().text;
  if(st == TH_LOADING){
    int d = (int)((millis() / 350UL) % 4UL);
    if(thPhase == 0) snprintf(l2, sizeof(l2), "Searching%s", "..." + (3 - d));
    else if(thPhase == 2) snprintf(l2, sizeof(l2), "Decoding%s", "..." + (3 - d));
    else if(thTot > 0) snprintf(l2, sizeof(l2), "Downloading %lu%%", (unsigned long)(thGot * 100UL / thTot));
    else snprintf(l2, sizeof(l2), "Downloading%s  %lu KB", "..." + (3 - d), (unsigned long)(thGot / 1024UL));
    c2 = T().accent;
  } else if(st == TH_PREVIEW){
    snprintf(l2, sizeof(l2), "Preview%s", thKind == 2 ? " (progressive)" : "");
    if(thShownSrc == 1 && thCount > 0){ snprintf(t, sizeof(t), "  %d/%d", thShownIdx + 1, thCount); strncat(l2, t, sizeof(l2) - strlen(l2) - 1); }
    c2 = T().good;
  } else if(st == TH_OK){
    snprintf(l2, sizeof(l2), "Applied"); c2 = T().good;
  } else if(st == TH_ERR){
    snprintf(l2, sizeof(l2), "%s", thMsg); c2 = T().danger;
  } else if(uns && thQApplied[0]){
    thAscii(t, thQApplied, sizeof(t)); snprintf(l2, sizeof(l2), "Tap New for more: %s", t);
  } else snprintf(l2, sizeof(l2), "Tap New for a random photo");
  thFit(s, l1, cw - 24); thFit(s, l2, cw - 24);
  s.setTextColor(T().subtext); s.setCursor(20, TH_SEARCH_Y + 48); s.print(l1);
  s.setTextColor(c2); s.setCursor(20, TH_SEARCH_Y + 64); s.print(l2);

  if(kbOn){ drawKb(s); drawToast(s); return; }
  bool busy = (st == TH_LOADING);
  int sy, ry, bh; thGeo(&sy, &ry, &bh);
  int half = (cw - 8) / 2;
  char sl[40]; snprintf(sl, sizeof(sl), "Source: %s", TH_SRCNAME[thSrc]);
  thBtn(s, 8, sy, half, bh, sl, false, !busy);
  snprintf(sl, sizeof(sl), "Style: %s", TH_STYLE[thStyle]);
  thBtn(s, 8 + half + 8, sy, cw - half - 8, bh, sl, false, !busy);
  int cx[3], cwd[3];
  if(st == TH_PREVIEW){
    thCols(3, cx, cwd);
    thBtn(s, cx[0], ry, cwd[0], bh, "Apply", true, true);
    thBtn(s, cx[1], ry, cwd[1], bh, "Next", false, true);
    thBtn(s, cx[2], ry, cwd[2], bh, RPTR("Discard"), false, true);
  } else {
    thCols(2, cx, cwd);
    thBtn(s, cx[0], ry, cwd[0], bh, RPTR("New"), true, !busy);
    thBtn(s, cx[1], ry, cwd[1], bh, "Reset", false, !busy);
  }
  drawBack(s); drawToast(s);
}

void themeTouch(int x, int y, bool held, bool isNew){
  if(thTab == TH_TAB_ICON){ icpTouch(x, y, held, isNew); return; }   // ICONPACK_V1
  if(!isNew) return;
  bool kbOn = kbVisible && kbTarget == &thQuery;
  if(kbOn){
    if(y >= kbY() - 2){ kbTouch(x, y); needRedraw = true; return; }
    if(thHitGo(x, y)){ kbVisible = false; kbTarget = nullptr; vibTap(); thSubmit(); return; }
    if(thHitBox(x, y)){ kbVisible = false; kbTarget = nullptr; needRedraw = true; }   // tutup keyboard
    return;
  }
  if(isBack(x, y)){ navBack(); return; }
  if(thHitTabs(x, y)){ if(thTabAt(x) == TH_TAB_ICON){ vibTap(); icpOpenTab(); } return; }   // ICONPACK_V1
  if(thHitGo(x, y)){ vibTap(); thSubmit(); return; }
  if(thHitBox(x, y)){
    if(thState == TH_LOADING) return;
    if(thSrc != 1){ thSrc = 1; thFresh = true; showToast("Source: Unsplash"); }   // kata kunci = Unsplash
    kbTarget = &thQuery; kbVisible = true; kbMode = KB_LOWER; needRedraw = true; return;
  }
  int cw = SCR_W - 16, sy, ry, bh; thGeo(&sy, &ry, &bh);
  if(thState == TH_LOADING) return;
  if(y >= sy && y < sy + bh && x >= 8 && x < 8 + cw){
    vibTap();
    if(x < 8 + (cw - 8) / 2){ thSrc = (uint8_t)(1 - thSrc); thFresh = true; }
    else {
      thStyle = (uint8_t)((thStyle + 1) % 3);
      if(thState == TH_PREVIEW){ thStart(true); return; }     // foto yang sama, gaya baru
    }
    needRedraw = true; return;
  }
  if(y >= ry && y < ry + bh){
    int cx[3], cwd[3];
    if(thState == TH_PREVIEW){
      thCols(3, cx, cwd);
      if(x >= cx[0] && x < cx[0] + cwd[0]){ vibTap(); thWantApply = true; return; }
      if(x >= cx[1] && x < cx[1] + cwd[1]){ vibTap(); thNext(); return; }
      if(x >= cx[2] && x < cx[2] + cwd[2]){
        vibTap(); thPrev.deleteSprite(); if(thBuf){ heap_caps_free(thBuf); thBuf = nullptr; }
        thState = TH_IDLE; needRedraw = true; return;
      }
    } else {
      thCols(2, cx, cwd);
      if(x >= cx[0] && x < cx[0] + cwd[0]){ vibTap(); thNext(); return; }
      if(x >= cx[1] && x < cx[1] + cwd[1]){ vibTap(); thReset(); return; }
    }
  }
}
