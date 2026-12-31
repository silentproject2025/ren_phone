// =====================================================================
//  avi_renphone.ino -- Pemutar AVI (video MJPEG + audio MP3) NyxOS / Ren Phone
//
//  Video : MJPEG di-decode JPEGDEC -> layar (sama spt pemutar .mjpeg lama).
//  Audio : byte MP3 dari AVI dikirim ke ESP32-CAM lewat jalur "audio eksternal"
//          di musicbt_renphone.ino (musExt*) -> CAM decode -> A2DP ke TWS.
//  Sinkron: JAM UTAMA = posisi putar audio di CAM (musExtClockMs), dikurangi
//          AVI_BT_LATENCY_MS. Frame video yg telat DILEWATI (bukan diperlambat),
//          jadi suara tidak pernah tertinggal. Tanpa audio / audio gagal -> jam
//          dinding (millis).
//
//  Format yg didukung (cara bikin: lihat README, bagian "Pemutar AVI"):
//    video MJPEG (fourcc MJPG), audio MP3 44.1 kHz (wFormatTag 0x0055)
//    ffmpeg -i in.mp4 -vf "scale=320:240:force_original_aspect_ratio=decrease,fps=15" \
//           -c:v mjpeg -q:v 7 -c:a libmp3lame -ar 44100 -ac 2 -b:a 128k out.avi
//
//  SEEK + RESUME:
//    - Indeks idx1 di akhir file AVI dibaca sekali saat dibuka -> tabel titik
//      lompat tiap ~1 dtk (offset file + posisi audio). MJPEG = tiap frame
//      keyframe, jadi lompat bisa ke titik mana saja tanpa artefak.
//    - Usap kanan/kiri = +/-10 dtk | ketuk = panel kontrol (bar progres, -10/+10, cerah, volume).
//    - Usap atas/bawah: separuh kiri = kecerahan, separuh kanan = volume (video tetap jalan).
//    - Posisi terakhir (menit:detik) disimpan di NVS (namespace "avires", 8 video
//      terakhir). Buka video yg sama lagi -> ditanya Lanjut / Awal.
//    - Audio di-restart di CAM tiap seek (musExtEnd + musExtBegin) dan jam audio
//      diberi offset awal (aviAudOriginMs) supaya sinkron tetap benar.
//    - File tanpa idx1: video tetap main normal, seek/resume dimatikan.
//
//  Alur memori: antrean frame terkompresi di PSRAM (baca-di-depan, ~2-3 dtk)
//  supaya audio selalu punya cadangan di CAM walau decode JPEG sesekali telat.
//
//  JANGAN pakai tipe buatan sendiri di signature fungsi (auto-prototype
//  arduino-cli disisipkan sebelum tipe dikenal) -- makanya semua state global.
// =====================================================================
#include <new>
#include <esp_heap_caps.h>
#include <Preferences.h>
#include "boot_loader_core.h"   // AVI_LOADER_V1

// ---- API audio eksternal (definisi: musicbt_renphone.ino; file ini dikompilasi LEBIH DULU) ----
int      musExtBegin();
uint32_t musExtFree();
uint32_t musExtWrite(const uint8_t* d, uint32_t n);
void     musExtFinishStream();
bool     musExtActive();
bool     musExtEnded();
uint32_t musExtClockMs();
void     musExtPause(bool p);
void     musExtEnd();
extern void (*musExtWaitHook)();   // AVI_LOADER_V1: dipanggil musExtBegin() tiap putaran tunggu (definisi: musicbt_renphone.ino)
void     musExtFastLink(bool on);   // true = audio AVI boleh naik ke baud link cepat; false = sesi selesai, turunkan lagi
int      musExtGetVol();
void     musExtSetVol(int v);   // 0..127
extern int brightness;          // phone.ino (10..255)

// Jeda CAM -> TWS (buffer A2DP + decode earbuds). Video terlihat DULUAN dari suara -> naikkan;
// suara duluan dari video -> turunkan. Satuan ms.
#define AVI_BT_LATENCY_MS   160
#define AVI_SLOTS_MAX       40          // jumlah slot antrean frame (dicoba turun kalau PSRAM kurang)
#define AVI_AUD_CHUNK       2048
#define AVI_MIN_AUD_FREE    8192        // baca chunk baru hanya kalau ring audio punya >= ini
#define AVI_SEEK_STEP_MS    10000       // lompatan usap kanan/kiri
#define AVI_CK_MAX          8192        // maks titik lompat di tabel (3 x 32 KB PSRAM)
#define AVI_RESUME_MIN_MS   5000        // < ini dari awal: tdk disimpan
#define AVI_RESUME_TAIL_MS  5000        // sisa < ini dianggap sudah tamat: tdk disimpan
#define AVI_RESUME_SAVE_MS  30000       // simpan posisi berkala saat memutar
#define AVI_RESUME_SLOTS    8           // jumlah video yg diingat posisinya
#define AVI_BAR_HIDE_MS     3000        // garis progres tipis hilang setelah ini (muncul lagi saat disentuh / loncat)

// =====================================================================
//  VID_MEWAH_V1 -- tampilan pemutar video "mewah": palet hitam + ember (selaras ikon api boot),
//  tombol kaca anti-alias (digambar di sprite), OSD berbentuk pil, ketuk 2x tepi = +/-10 dtk,
//  kunci layar, kecepatan (video tanpa suara), latar frame video di dialog Lanjut & layar loading.
//  Primitif anti-alias HANYA dipakai pada sprite (membaca piksel latar lewat readPixel);
//  jangan dipanggil langsung ke `display` (baca balik panel lambat / tidak didukung).
// =====================================================================
#define AVI_RGB(r,g,b)   ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define AVI_ACC      AVI_RGB(255, 138, 36)     // aksen ember
#define AVI_ACC2     AVI_RGB(255, 208, 140)    // sorot emas
#define AVI_SHEET    AVI_RGB(14, 14, 18)       // lembar bawah / kartu
#define AVI_PILL     AVI_RGB(10, 10, 14)       // pil & tombol di atas video
#define AVI_GLASS    AVI_RGB(26, 26, 32)       // tombol kaca
#define AVI_GLASS_H  AVI_RGB(46, 46, 56)       // tombol kaca aktif / ditekan / lintasan
#define AVI_RING     AVI_RGB(56, 56, 68)       // garis tepi tipis
#define AVI_TXT2     AVI_RGB(150, 150, 164)    // teks sekunder
#define AVI_CARD_COL AVI_SHEET
#define AVI_OSD_W    188
#define AVI_OSD_H    42
#define AVI_OSD_Y    10
#define AVI_DIM_K    70                        // kecerahan latar video saat dialog / loading (0..255)

// prototipe dari nyxextras_renphone.ino (urutan kompilasi antar .ino tidak dijamin)
void nyxAaCircle(lgfx::LGFXBase&, int, int, int, uint16_t);
void nyxAaCircleRing(lgfx::LGFXBase&, int, int, int, uint16_t);
void nyxAaRR(lgfx::LGFXBase&, int, int, int, int, int, uint16_t);
void nyxAaRRRing(lgfx::LGFXBase&, int, int, int, int, int, uint16_t);

static bool     aviDimOn = false;             // frame video digelapkan (latar dialog / loading)
static int      aviOsdKind = 0;               // ikon OSD: 1 cerah 2 volume 3 maju 4 mundur 5 kunci 6 buka 7 kecepatan
static int      aviOsdX = 0;                  // posisi X OSD (di tengah atas)
static int      aviSeekDir = 1;               // arah loncatan terakhir (+1 / -1) utk ikon OSD
static bool     aviLocked = false;            // layar terkunci (semua gestur mati kecuali tahan utk buka)
static bool     aviReqLock = false;           // diset panel: kunci setelah panel ditutup
static int      aviSpd100 = 100;              // kecepatan putar x100 (hanya tanpa jam audio)
static int      aviSpdIdx = 2;
static const uint16_t aviSpdTab[6] = { 50, 75, 100, 125, 150, 200 };
static const char* const aviSpdLbl[6] = { "0.5x", "0.75x", "1x", "1.25x", "1.5x", "2x" };
// geometri panel tambahan
static int pnSH = 100, pnTopH = 44, pnBtnY = 22, pnCloseX = 0, pnHomeX = 0, pnZoomX = 0, pnLockX = 0, pnMoreX = 0;

// jam dinding dgn kecepatan: waktu video = (millis - T0 - jeda) * kecepatan / 100
static unsigned long aviWallT0For(uint32_t ms) {
  uint32_t sp = aviSpd100 > 0 ? (uint32_t)aviSpd100 : 100;
  return millis() - (unsigned long)(((uint64_t)ms * 100ULL) / sp);
}

// ---- metadata file ----
static File     aviFile;
static uint32_t aviFileSize = 0;
static uint32_t aviPos = 0;             // posisi header chunk berikutnya (logis)
static uint32_t aviRd  = 0;             // posisi baca file yg sebenarnya
static uint32_t aviMoviEnd = 0;
static bool     aviEof = false;
static uint32_t aviUsPerFrame = 66667;
static uint32_t aviW = 0, aviH = 0, aviTotalFrames = 0;
static int      aviVidStream = -1, aviAudStream = -1;
static uint16_t aviAudFmt = 0, aviAudCh = 0;
static uint32_t aviAudRate = 0;
static bool     aviVidIsMjpg = false;
static bool     aviAudioOn = false;     // audio benar2 dikirim ke CAM
static uint32_t aviAudBps = 0;          // nAvgBytesPerSec audio (utk hitung waktu audio di titik lompat)
static uint32_t aviMoviTag = 0;         // posisi tag 'movi' (acuan offset idx1)
static uint32_t aviMoviFirst = 0;       // posisi chunk pertama di movi

// ---- antrean frame video (PSRAM, slot ukuran tetap) ----
static uint8_t* aviVq = nullptr;
static uint32_t aviSlotSize = 0;
static int      aviSlotN = 0;
static uint32_t aviVqSize[AVI_SLOTS_MAX] EXT_RAM_BSS_ATTR;
static uint32_t aviVqIdx[AVI_SLOTS_MAX] EXT_RAM_BSS_ATTR;
static int      aviVqHead = 0, aviVqCount = 0;
static uint32_t aviFrameNo = 0;         // nomor frame yg sudah dibaca dari file
static uint8_t* aviTmp = nullptr;       // buffer sementara audio
static JPEGDEC* aviJpeg = nullptr;
static void*    aviJpegMem = nullptr;

// ---- decode / layar ----
static bool     aviScaleReady = false;
static int      aviScaleOpt = 0, aviOffX = 0, aviOffY = 0, aviMaxMcus = 20;
static uint32_t aviShown = 0, aviDropped = 0, aviBigSkipped = 0;

// ---- jam ----
static bool          aviAudioClk = false;
static unsigned long aviT0 = 0, aviPausedAccum = 0;

// ---- seek / resume ----
static uint32_t* aviCkOff = nullptr;    // [i] = posisi file header chunk video ke (i*aviCkStep)
static uint32_t* aviCkAud = nullptr;    // [i] = waktu audio (ms) chunk audio pertama setelah titik itu
static int       aviCkN = 0;            // 0 = tdk ada indeks -> seek/resume mati
static uint32_t  aviCkStep = 15;        // frame per titik lompat
static uint32_t  aviIdxFrames = 0;      // jumlah frame video menurut idx1
static uint32_t  aviAudOriginMs = 0;    // waktu audio saat stream CAM mulai (setelah seek)
static uint32_t  aviWallOriginMs = 0;   // waktu video di titik mulai (utk jam dinding)
static uint32_t  aviCurMs = 0;          // posisi putar terakhir (ms)
static bool      aviFinSig = false;     // musExtFinishStream sudah dikirim
static uint32_t  aviKey = 0;            // kunci resume (hash nama+ukuran file)
static unsigned long aviOsdUntil = 0;
static bool      aviOsdOn = false;
EXT_RAM_BSS_ATTR static char      aviOsdTxt[24];
static int       aviOsdBar = -1;                               // persen bar OSD (-1 = tanpa bar)
static char      aviTitle[40] EXT_RAM_BSS_ATTR;                                 // judul tampilan (nama file)
static int       aviSplashY = 0;
static bool      aviReqStop = false, aviReqHome = false;       // diset panel kontrol
static int       aviVolCur = 80, aviVolPend = -1;              // volume 0..127 (nilai terbaru / belum terkirim)
static unsigned long aviVolMs = 0;
static LGFX_Sprite EXT_RAM_BSS_ATTR aviOsdSpr(&display);                      // OSD kecil (di-push 1x per frame)
static bool aviOsdSprOk = false, aviOsdDirty = false, aviBarDirty = true;
static int  aviBarFw = -1;
static bool aviBarShow = true;                      // garis progres tipis tampil / sembunyi otomatis
static unsigned long aviBarUntil = 0;
// geometri panel kontrol
static int pnW = 0, pnH = 0, pnBy0 = 0, pnBarX = 0, pnBarW = 0, pnBarY = 0, pnCy = 0;
static int pnPlayX = 0, pnBackX = 0, pnFwdX = 0, pnSlY = 0, pnSlH = 0, pnSlBX = 0, pnSlVX = 0;

// =====================================================================
//  Util baca little-endian
// =====================================================================
static uint32_t aviLE32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t aviLE16(const uint8_t* p) {
  return (uint16_t)(p[0] | (p[1] << 8));
}
static bool aviIs(const uint8_t* p, const char* s) {
  return memcmp(p, s, 4) == 0;
}

// baca/seek dgn pelacakan posisi supaya seek hanya dilakukan kalau perlu
static int aviRead(uint8_t* buf, uint32_t n) {
  int r = (int)aviFile.read(buf, n);
  if (r > 0) aviRd += (uint32_t)r;
  return r;
}
static void aviSeekTo(uint32_t pos) {
  if (pos == aviRd) return;
  aviFile.seek(pos);
  aviRd = pos;
}

// =====================================================================
//  PARSER HEADER AVI
// =====================================================================
static bool aviParseStrl(uint32_t start, uint32_t end, int streamNo) {
  uint32_t pos = start;
  bool isVid = false, isAud = false;
  uint32_t scale = 0, rate = 0;
  uint8_t h[8], b[64];
  while (pos + 8 <= end) {
    aviSeekTo(pos);
    if (aviRead(h, 8) != 8) return false;
    uint32_t sz = aviLE32(h + 4);
    if (aviIs(h, "strh") && sz >= 28) {
      uint32_t n = sz < sizeof(b) ? sz : sizeof(b);
      if (aviRead(b, n) != (int)n) return false;
      isVid = aviIs(b, "vids");
      isAud = aviIs(b, "auds");
      scale = aviLE32(b + 20);
      rate  = aviLE32(b + 24);
    } else if (aviIs(h, "strf")) {
      uint32_t n = sz < 40 ? sz : 40;
      if (aviRead(b, n) != (int)n) return false;
      if (isVid && aviVidStream < 0 && n >= 20) {
        aviVidStream = streamNo;
        int32_t bh = (int32_t)aviLE32(b + 8);
        if (bh < 0) bh = -bh;
        aviW = aviLE32(b + 4);
        aviH = (uint32_t)bh;
        // biCompression: MJPG (huruf besar/kecil)
        aviVidIsMjpg = (memcmp(b + 16, "MJPG", 4) == 0) || (memcmp(b + 16, "mjpg", 4) == 0);
        if (scale && rate) aviUsPerFrame = (uint32_t)(((uint64_t)scale * 1000000ULL) / rate);
      } else if (isAud && aviAudStream < 0 && n >= 8) {
        aviAudStream = streamNo;
        aviAudFmt  = aviLE16(b);
        aviAudCh   = aviLE16(b + 2);
        aviAudRate = aviLE32(b + 4);
        aviAudBps  = (n >= 12) ? aviLE32(b + 8) : 0;
      }
    }
    pos += 8 + sz + (sz & 1);
  }
  return true;
}

static bool aviParseHdrl(uint32_t start, uint32_t end) {
  uint32_t pos = start;
  int stream = 0;
  uint8_t h[8], b[64];
  while (pos + 8 <= end) {
    aviSeekTo(pos);
    if (aviRead(h, 8) != 8) return false;
    uint32_t sz = aviLE32(h + 4);
    if (aviIs(h, "avih") && sz >= 40) {
      uint32_t n = sz < sizeof(b) ? sz : sizeof(b);
      if (aviRead(b, n) != (int)n) return false;
      uint32_t us = aviLE32(b);
      if (us > 0) aviUsPerFrame = us;
      aviTotalFrames = aviLE32(b + 16);
      if (aviW == 0) aviW = aviLE32(b + 32);
      if (aviH == 0) aviH = aviLE32(b + 36);
    } else if (aviIs(h, "LIST")) {
      uint8_t t[4];
      if (aviRead(t, 4) != 4) return false;
      if (aviIs(t, "strl")) {
        if (!aviParseStrl(pos + 12, pos + 8 + sz, stream)) return false;
        stream++;
      }
    }
    pos += 8 + sz + (sz & 1);
  }
  return true;
}

// return nullptr kalau OK, selain itu pesan error singkat (utk toast)
static const char* aviParseFile() {
  uint8_t h[12];
  aviPos = 0; aviRd = 0;
  aviSeekTo(0);
  if (aviRead(h, 12) != 12) return RPTR("File AVI rusak");
  if (!aviIs(h, "RIFF") || memcmp(h + 8, "AVI ", 4) != 0) return RPTR("Bukan file AVI");

  aviVidStream = -1; aviAudStream = -1; aviVidIsMjpg = false;
  aviW = aviH = 0; aviTotalFrames = 0; aviUsPerFrame = 66667;
  aviAudFmt = 0; aviAudCh = 0; aviAudRate = 0; aviAudBps = 0;

  bool gotHdrl = false, gotMovi = false;
  uint32_t pos = 12;
  while (!gotMovi && pos + 12 <= aviFileSize) {
    aviSeekTo(pos);
    if (aviRead(h, 12) != 12) break;
    uint32_t sz = aviLE32(h + 4);
    if (aviIs(h, "LIST")) {
      if (aviIs(h + 8, "hdrl")) {
        if (!aviParseHdrl(pos + 12, pos + 8 + sz)) return RPTR("Header AVI rusak");
        gotHdrl = true;
      } else if (aviIs(h + 8, "movi")) {
        aviPos = pos + 12;
        aviMoviTag = pos + 8;
        aviMoviFirst = aviPos;
        aviMoviEnd = pos + 8 + sz;
        if (aviMoviEnd > aviFileSize || aviMoviEnd < aviPos) aviMoviEnd = aviFileSize;
        gotMovi = true;
        break;
      }
    }
    pos += 8 + sz + (sz & 1);
  }
  if (!gotHdrl || !gotMovi) return "Struktur AVI tdk dikenal";
  if (aviVidStream < 0)     return RPTR("AVI tanpa video");
  if (!aviVidIsMjpg)        return RPTR("Video harus MJPEG (MJPG)");
  if (aviW == 0 || aviH == 0 || aviW > 1024 || aviH > 1024) return RPTR("Resolusi video tdk valid");
  aviSeekTo(aviPos);
  aviEof = false;
  return nullptr;
}

// =====================================================================
//  DEMUX: baca 1 chunk dari file -> antrean video / ring audio
//  return: 1 = ada progres | 0 = tertahan (antrean/ring penuh) | -1 = EOF
// =====================================================================
static int aviPump() {
  if (aviEof) return -1;
  if (aviVqCount >= aviSlotN) return 0;
  if (aviAudioOn && musExtFree() < AVI_MIN_AUD_FREE) return 0;
  if (aviPos + 8 > aviMoviEnd) { aviEof = true; return -1; }

  aviSeekTo(aviPos);
  uint8_t hd[8];
  if (aviRead(hd, 8) != 8) { aviEof = true; return -1; }
  uint32_t sz = aviLE32(hd + 4);
  uint32_t body = aviPos + 8;

  if (aviIs(hd, "LIST")) {            // mis. 'rec ' di dalam movi: masuk ke dalamnya
    aviPos = body + 4;
    return 1;
  }
  if (aviIs(hd, "idx1")) { aviEof = true; return -1; }
  if (body + sz > aviFileSize) { aviEof = true; return -1; }   // chunk terpotong

  uint32_t next = body + sz + (sz & 1);
  bool digits = (hd[0] >= '0' && hd[0] <= '9' && hd[1] >= '0' && hd[1] <= '9');
  int sn = digits ? ((hd[0] - '0') * 10 + (hd[1] - '0')) : -1;

  if (sn == aviVidStream && hd[2] == 'd') {
    int slot = (aviVqHead + aviVqCount) % aviSlotN;
    uint32_t keep = 0;
    if (sz > 0 && sz <= aviSlotSize) {
      if (aviRead(aviVq + (size_t)slot * aviSlotSize, sz) == (int)sz) keep = sz;
      else { aviEof = true; return -1; }
    } else if (sz > aviSlotSize) {
      aviBigSkipped++;                // frame kebesaran utk slot: dilewati (ulang frame sebelumnya)
    }
    aviVqSize[slot] = keep;
    aviVqIdx[slot]  = aviFrameNo++;
    aviVqCount++;
  } else if (sn == aviAudStream && hd[2] == 'w' && aviAudioOn) {
    uint32_t done = 0;
    unsigned long t0 = millis();
    while (done < sz && aviAudioOn) {
      uint32_t n = sz - done;
      if (n > AVI_AUD_CHUNK) n = AVI_AUD_CHUNK;
      int r = aviRead(aviTmp, n);
      if (r <= 0) { aviEof = true; return -1; }
      uint32_t w = 0;
      while (w < (uint32_t)r) {
        uint32_t a = musExtWrite(aviTmp + w, (uint32_t)r - w);
        w += a;
        if (a == 0) {
          if (!musExtActive() || millis() - t0 > 3000) { aviAudioOn = false; break; }   // CAM mati / macet
          delay(2);
        }
      }
      done += (uint32_t)r;
    }
  }
  aviPos = next;
  return 1;
}

// =====================================================================
//  DECODE & TAMPIL 1 FRAME
// =====================================================================
static void aviComputeScale(int dispW, int dispH) {
  float ratio = (float)aviH / (float)dispH;
  float rw = (float)aviW / (float)dispW;
  if (rw > ratio) ratio = rw;
  int shift = 0;
  if (ratio <= 1.0f)      { aviScaleOpt = 0;                shift = 0; aviMaxMcus = dispW / 16; }
  else if (ratio <= 2.0f) { aviScaleOpt = JPEG_SCALE_HALF;    shift = 1; aviMaxMcus = dispW / 8; }
  else if (ratio <= 4.0f) { aviScaleOpt = JPEG_SCALE_QUARTER; shift = 2; aviMaxMcus = dispW / 4; }
  else                    { aviScaleOpt = JPEG_SCALE_EIGHTH;  shift = 3; aviMaxMcus = dispW / 2; }
  if (aviMaxMcus < 1) aviMaxMcus = 1;
  int sw = (int)(aviW >> shift), sh = (int)(aviH >> shift);
  aviOffX = (dispW > sw) ? (dispW - sw) / 2 : 0;
  aviOffY = (dispH > sh) ? (dispH - sh) / 2 : 0;
  aviScaleReady = true;
}

// =====================================================================
//  ZOOM OTOMATIS: video yg lebih kecil dari layar diperbesar (rasio tetap).
//  Decode skala penuh ke buffer PSRAM -> bilinear -> 1x pushImage ke layar.
//  Video 135x240 di layar portrait 240x320 -> 180x320. Bisa dimatikan dari panel.
// =====================================================================
static bool      aviZoomPref = true;     // pilihan user (disimpan di NVS)
static bool      aviZoomCan = false;     // video lebih kecil dari layar -> zoom mungkin
static bool      aviZoomActive = false;  // zoom benar2 dipakai (buffer siap)
static int       aviZoomDW = 0, aviZoomDH = 0;
static uint16_t* aviZoomSrc = nullptr;   // frame hasil decode (aviW x aviH)
static uint16_t* aviZoomOut = nullptr;   // frame hasil perbesar (DW x DH)
static int16_t*  aviZoomX0 = nullptr;    // peta kolom sumber
static uint8_t*  aviZoomWx = nullptr;    // bobot horizontal 0..31

static void aviZoomFree() {
  if (aviZoomSrc) { heap_caps_free(aviZoomSrc); aviZoomSrc = nullptr; }
  if (aviZoomOut) { heap_caps_free(aviZoomOut); aviZoomOut = nullptr; }
  if (aviZoomX0)  { heap_caps_free(aviZoomX0);  aviZoomX0 = nullptr; }
  if (aviZoomWx)  { heap_caps_free(aviZoomWx);  aviZoomWx = nullptr; }
  aviZoomActive = false;
}
static void aviZoomPrefLoad() {
  Preferences p;
  if (p.begin("avires", true)) { aviZoomPref = p.getInt("zoom", 1) != 0; p.end(); }
  else aviZoomPref = true;
}
static void aviZoomPrefSave() {
  Preferences p;
  if (p.begin("avires", false)) { p.putInt("zoom", aviZoomPref ? 1 : 0); p.end(); }
}
// hitung ulang zoom utk orientasi layar saat ini (panggil setelah setRotation / saat tombol Zoom ditekan)
static void aviZoomSetup() {
  aviZoomFree();
  aviZoomCan = false;
  int sw = display.width(), sh = display.height();
  if (aviW == 0 || aviH == 0) return;
  float f = (float)sw / (float)aviW;
  float fh = (float)sh / (float)aviH;
  if (fh < f) f = fh;
  if (f < 1.08f) return;                         // sudah (hampir) memenuhi layar: tdk ada yg diperbesar
  aviZoomCan = true;
  if (!aviZoomPref) return;
  int dw = (int)((float)aviW * f), dh = (int)((float)aviH * f);
  if (dw > sw) dw = sw;
  if (dh > sh) dh = sh;
  if (dw < 2 || dh < 2) return;
  aviZoomSrc = (uint16_t*)heap_caps_malloc((size_t)aviW * aviH * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  aviZoomOut = (uint16_t*)heap_caps_malloc((size_t)dw * dh * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  aviZoomX0  = (int16_t*) heap_caps_malloc((size_t)dw * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  aviZoomWx  = (uint8_t*) heap_caps_malloc((size_t)dw, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!aviZoomSrc || !aviZoomOut || !aviZoomX0 || !aviZoomWx) { aviZoomFree(); return; }
  for (int x = 0; x < dw; x++) {
    uint32_t fx = (uint32_t)(((uint64_t)x * (aviW - 1) * 256ULL) / (uint64_t)(dw - 1));
    aviZoomX0[x] = (int16_t)(fx >> 8);
    aviZoomWx[x] = (uint8_t)(((fx & 255) * 32) >> 8);
  }
  aviZoomDW = dw; aviZoomDH = dh;
  aviOffX = (sw - dw) / 2; aviOffY = (sh - dh) / 2;
  aviZoomActive = true;
}

static int aviZoomDraw(JPEGDRAW* d) {
  if (!aviZoomSrc) return 0;
  const uint16_t* src = (const uint16_t*)d->pPixels;
  for (int yy = 0; yy < d->iHeight; yy++) {
    int dy = d->y + yy;
    if (dy < 0 || dy >= (int)aviH) continue;
    for (int xx = 0; xx < d->iWidth; xx++) {
      int dx = d->x + xx;
      if (dx >= 0 && dx < (int)aviW) {
        uint16_t pv = src[yy * d->iWidth + xx];                 // BIG_ENDIAN dari JPEGDEC
        aviZoomSrc[(size_t)dy * aviW + dx] = (uint16_t)((pv >> 8) | (pv << 8));   // -> native utk blend
      }
    }
  }
  return 1;
}
// campur 2 piksel RGB565, bobot w = 0..32 (trik mask 0x07E0F81F)
static inline uint16_t aviBlend(uint16_t a, uint16_t b, uint32_t w) {
  uint32_t ma = ((uint32_t)a | ((uint32_t)a << 16)) & 0x07E0F81FUL;
  uint32_t mb = ((uint32_t)b | ((uint32_t)b << 16)) & 0x07E0F81FUL;
  uint32_t r = ((ma * (32 - w)) + (mb * w)) >> 5;
  r &= 0x07E0F81FUL;
  return (uint16_t)(r | (r >> 16));
}
// VID_MEWAH_V1: gelapkan frame (data format swap565 / big-endian) -- latar dialog Lanjut & layar loading
static void aviDimSwapped(uint16_t* p, size_t n) {
  const uint32_t k = AVI_DIM_K;
  for (size_t i = 0; i < n; i++) {
    uint16_t v = p[i];
    v = (uint16_t)((v >> 8) | (v << 8));
    uint32_t r = (((v >> 11) & 31) * k) >> 8, g = (((v >> 5) & 63) * k) >> 8, b = ((v & 31) * k) >> 8;
    v = (uint16_t)((r << 11) | (g << 5) | b);
    p[i] = (uint16_t)((v >> 8) | (v << 8));
  }
}
static bool aviZoomShow(const uint8_t* data, uint32_t size) {
  if (!aviJpeg->openRAM((uint8_t*)data, (int)size, aviZoomDraw)) return false;
  aviJpeg->setPixelType(RGB565_BIG_ENDIAN);
  aviJpeg->setMaxOutputSize(20);
  int rc = aviJpeg->decode(0, 0, 0);
  aviJpeg->close();
  if (!rc) return false;
  const int dw = aviZoomDW, dh = aviZoomDH;
  const int sw = (int)aviW, sh = (int)aviH;
  for (int y = 0; y < dh; y++) {
    uint32_t fy = (uint32_t)(((uint64_t)y * (sh - 1) * 256ULL) / (uint64_t)(dh - 1));
    int y0 = (int)(fy >> 8);
    int y1 = (y0 + 1 < sh) ? y0 + 1 : y0;
    uint32_t wy = ((fy & 255) * 32) >> 8;
    const uint16_t* r0 = aviZoomSrc + (size_t)y0 * sw;
    const uint16_t* r1 = aviZoomSrc + (size_t)y1 * sw;
    uint16_t* o = aviZoomOut + (size_t)y * dw;
    for (int x = 0; x < dw; x++) {
      int x0 = aviZoomX0[x];
      int x1 = (x0 + 1 < sw) ? x0 + 1 : x0;
      uint32_t wx = aviZoomWx[x];
      uint16_t t = aviBlend(r0[x0], r0[x1], wx);
      uint16_t b = aviBlend(r1[x0], r1[x1], wx);
      uint16_t px = aviBlend(t, b, wy);
      o[x] = (uint16_t)((px >> 8) | (px << 8));                  // balik ke format swap565
    }
  }
  if (aviDimOn) aviDimSwapped(aviZoomOut, (size_t)dw * (size_t)dh);
  display.pushImage(aviOffX, aviOffY, dw, dh, (lgfx::swap565_t*)aviZoomOut);
  return true;
}

static int aviDimDraw(JPEGDRAW* d) {
  aviDimSwapped((uint16_t*)d->pPixels, (size_t)d->iWidth * (size_t)d->iHeight);
  display.pushImage(d->x, d->y, d->iWidth, d->iHeight, (lgfx::swap565_t*)d->pPixels);
  return 1;
}

static bool aviShowFrame(const uint8_t* data, uint32_t size) {
  if (!aviJpeg) return false;
  if (aviZoomActive) return aviZoomShow(data, size);
  if (!aviJpeg->openRAM((uint8_t*)data, (int)size, aviDimOn ? aviDimDraw : mjpegDrawCallback)) return false;
  if (!aviScaleReady) aviComputeScale(display.width(), display.height());
  aviJpeg->setPixelType(RGB565_BIG_ENDIAN);
  aviJpeg->setMaxOutputSize(aviMaxMcus);
  int rc = aviJpeg->decode(aviOffX, aviOffY, aviScaleOpt);
  aviJpeg->close();
  return rc != 0;
}

// =====================================================================
//  JAM, SENTUHAN, OVERLAY
// =====================================================================
static uint32_t aviNowMs() {
  if (aviAudioClk) {
    uint32_t c = musExtClockMs();
    uint32_t cc = c > AVI_BT_LATENCY_MS ? c - AVI_BT_LATENCY_MS : 0;
    return aviAudOriginMs + cc;            // origin != 0 setelah seek / resume
  }
  uint32_t el = (uint32_t)(millis() - aviT0 - aviPausedAccum);
  return aviSpd100 == 100 ? el : (uint32_t)(((uint64_t)el * (uint32_t)aviSpd100) / 100ULL);
}

static uint32_t aviDurMs() {
  uint32_t fr = aviIdxFrames ? aviIdxFrames : aviTotalFrames;
  return (uint32_t)(((uint64_t)fr * aviUsPerFrame) / 1000ULL);
}

// 0 = ketuk (pause/lanjut) | 1 = tahan (berhenti) | 2 = usap tepi bawah ke atas (Home)
// 3 = usap ke kanan (+10 dtk) | 4 = usap ke kiri (-10 dtk)
static int aviTouchGesture(int startX, int startY) {
  bool nearBottom = startY > display.height() - 40;
  unsigned long t0 = millis();
  lgfx::touch_point_t tp;
  tp.x = startX; tp.y = startY;
  while (getInputPoint(tp)) {
    int dx = (int)tp.x - startX, dy = (int)tp.y - startY;
    if (nearBottom && (-dy) > 28) {
      while (getInputPoint(tp)) delay(10);     // tunggu jari benar2 diangkat
      return 2;
    }
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    if (adx > 40 && adx > ady * 2) {
      while (getInputPoint(tp)) delay(10);
      return dx > 0 ? 3 : 4;
    }
    if (millis() - t0 >= 600) return 1;
    delay(10);
  }
  return 0;
}

// ---- warna ----
#define AVI_GRAY   0x8410
#define AVI_DARK   0x4208
#define AVI_TRACK  0x2104

static void aviBarWake();

// ---- primitif anti-alias utk SPRITE (VID_MEWAH_V1) ----
static inline void aviAaPx(lgfx::LGFXBase& g, int x, int y, uint16_t col, float a) {
  if (a <= 0.02f) return;
  if (x < 0 || y < 0 || x >= g.width() || y >= g.height()) return;
  if (a >= 0.98f) { g.drawPixel(x, y, col); return; }
  g.drawPixel(x, y, lerpColor565((uint16_t)g.readPixel(x, y), col, a));
}
// garis tebal berujung bulat
static void aviAaLine(lgfx::LGFXBase& g, float x0, float y0, float x1, float y1, float wd, uint16_t col) {
  float hw = wd * 0.5f;
  int ix0 = (int)floorf(fminf(x0, x1) - hw - 1.0f), ix1 = (int)ceilf(fmaxf(x0, x1) + hw + 1.0f);
  int iy0 = (int)floorf(fminf(y0, y1) - hw - 1.0f), iy1 = (int)ceilf(fmaxf(y0, y1) + hw + 1.0f);
  float dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
  for (int y = iy0; y <= iy1; y++) {
    for (int x = ix0; x <= ix1; x++) {
      float px = (float)x + 0.5f - x0, py = (float)y + 0.5f - y0;
      float t = l2 > 0.0f ? (px * dx + py * dy) / l2 : 0.0f;
      if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
      float ex = px - t * dx, ey = py - t * dy;
      float a = hw + 0.5f - sqrtf(ex * ex + ey * ey);
      if (a > 1.0f) a = 1.0f;
      if (a > 0.0f) aviAaPx(g, x, y, col, a);
    }
  }
}
// segitiga terisi, supersampel 3x3
static void aviAaTri(lgfx::LGFXBase& g, float ax, float ay, float bx, float by, float cx, float cy, uint16_t col) {
  int x0 = (int)floorf(fminf(ax, fminf(bx, cx))), x1 = (int)ceilf(fmaxf(ax, fmaxf(bx, cx)));
  int y0 = (int)floorf(fminf(ay, fminf(by, cy))), y1 = (int)ceilf(fmaxf(ay, fmaxf(by, cy)));
  for (int y = y0; y <= y1; y++) {
    for (int x = x0; x <= x1; x++) {
      int hit = 0;
      for (int sy = 0; sy < 3; sy++) for (int sx = 0; sx < 3; sx++) {
        float px = (float)x + ((float)sx + 0.5f) / 3.0f, py = (float)y + ((float)sy + 0.5f) / 3.0f;
        float d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
        float d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
        float d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
        bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0), pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
        if (!(neg && pos)) hit++;
      }
      if (hit) aviAaPx(g, x, y, col, (float)hit / 9.0f);
    }
  }
}
// teks di tengah (otomatis turun ke ukuran 1 kalau kelebihan lebar)
static void aviGText(LGFX_Sprite& g, const char* t, int cx, int y, int size, uint16_t col) {
  g.setTextSize(size);
  if (size > 1 && g.textWidth(t) > g.width() - 8) g.setTextSize(1);
  g.setTextColor(col);
  g.setCursor(cx - g.textWidth(t) / 2, y);
  g.print(t);
  g.setTextSize(1);
}

// ---- ikon (sprite) ----
static void aviIcSun(LGFX_Sprite& g, int cx, int cy, uint16_t col) {
  nyxAaCircle(g, cx, cy, 4, col);
  for (int k = 0; k < 8; k++) {
    float a = (float)k * 0.785398f, c = cosf(a), s = sinf(a);
    aviAaLine(g, (float)cx + c * 7.0f, (float)cy + s * 7.0f, (float)cx + c * 10.0f, (float)cy + s * 10.0f, 1.6f, col);
  }
}
static void aviIcSpk(LGFX_Sprite& g, int cx, int cy, bool muted, uint16_t col) {
  g.fillRect(cx - 9, cy - 3, 4, 7, col);
  aviAaTri(g, (float)(cx - 5), (float)cy - 3.5f, (float)(cx + 1), (float)cy - 8.0f, (float)(cx + 1), (float)cy + 8.0f, col);
  aviAaTri(g, (float)(cx - 5), (float)cy - 3.5f, (float)(cx + 1), (float)cy + 8.0f, (float)(cx - 5), (float)cy + 3.5f, col);
  if (muted) {
    aviAaLine(g, (float)(cx + 5), (float)(cy - 4), (float)(cx + 11), (float)(cy + 4), 1.8f, col);
    aviAaLine(g, (float)(cx + 11), (float)(cy - 4), (float)(cx + 5), (float)(cy + 4), 1.8f, col);
  } else {
    aviAaLine(g, (float)(cx + 4), (float)(cy - 3), (float)(cx + 6.5f), (float)cy, 1.6f, col);
    aviAaLine(g, (float)(cx + 6.5f), (float)cy, (float)(cx + 4), (float)(cy + 3), 1.6f, col);
    aviAaLine(g, (float)(cx + 7), (float)(cy - 6), (float)(cx + 10.5f), (float)cy, 1.6f, col);
    aviAaLine(g, (float)(cx + 10.5f), (float)cy, (float)(cx + 7), (float)(cy + 6), 1.6f, col);
  }
}
// dir +1 = '>' , -1 = '<'
static void aviIcChev(LGFX_Sprite& g, int cx, int cy, int dir, int sz, float wd, uint16_t col) {
  float h = (float)sz * 0.5f * (float)dir;
  aviAaLine(g, (float)cx - h, (float)(cy - sz), (float)cx + h, (float)cy, wd, col);
  aviAaLine(g, (float)cx + h, (float)cy, (float)cx - h, (float)(cy + sz), wd, col);
}
static void aviIcLock(LGFX_Sprite& g, int cx, int cy, bool locked, uint16_t col, uint16_t bg) {
  nyxAaRR(g, cx - 6, cy - 1, 12, 9, 2, col);
  g.fillRect(cx - 1, cy + 2, 2, 3, bg);
  aviAaLine(g, (float)(cx - 4), (float)(cy - 1), (float)(cx - 4), (float)(cy - 4), 1.6f, col);
  aviAaLine(g, (float)(cx - 4), (float)(cy - 4), (float)(cx - 2), (float)(cy - 7), 1.6f, col);
  aviAaLine(g, (float)(cx - 2), (float)(cy - 7), (float)(cx + 2), (float)(cy - 7), 1.6f, col);
  if (locked) {
    aviAaLine(g, (float)(cx + 2), (float)(cy - 7), (float)(cx + 4), (float)(cy - 4), 1.6f, col);
    aviAaLine(g, (float)(cx + 4), (float)(cy - 4), (float)(cx + 4), (float)(cy - 1), 1.6f, col);
  } else {
    aviAaLine(g, (float)(cx + 2), (float)(cy - 7), (float)(cx + 4), (float)(cy - 5), 1.6f, col);
  }
}
static void aviIcX(LGFX_Sprite& g, int cx, int cy, uint16_t col) {
  aviAaLine(g, (float)(cx - 5), (float)(cy - 5), (float)(cx + 5), (float)(cy + 5), 1.8f, col);
  aviAaLine(g, (float)(cx + 5), (float)(cy - 5), (float)(cx - 5), (float)(cy + 5), 1.8f, col);
}
static void aviIcHome(LGFX_Sprite& g, int cx, int cy, uint16_t col) {
  aviAaLine(g, (float)(cx - 8), (float)cy, (float)cx, (float)(cy - 7), 1.7f, col);
  aviAaLine(g, (float)cx, (float)(cy - 7), (float)(cx + 8), (float)cy, 1.7f, col);
  aviAaLine(g, (float)(cx - 5.5f), (float)(cy - 1), (float)(cx - 5.5f), (float)(cy + 7), 1.7f, col);
  aviAaLine(g, (float)(cx + 5.5f), (float)(cy - 1), (float)(cx + 5.5f), (float)(cy + 7), 1.7f, col);
  aviAaLine(g, (float)(cx - 5.5f), (float)(cy + 7), (float)(cx + 5.5f), (float)(cy + 7), 1.7f, col);
}

// ---- OSD berbentuk pil di tengah atas: ikon + teks + bar opsional ----
// Digambar ke sprite lalu di-push SEKALI per frame (0x0000 = transparan) -> tdk berkedip.
static void aviOsdRender(LGFX_Sprite& g) {
  const int W = AVI_OSD_W, H = AVI_OSD_H;
  g.fillSprite(0x0000);
  nyxAaRR(g, 0, 0, W, H, H / 2, AVI_PILL);
  nyxAaRRRing(g, 0, 0, W, H, H / 2, AVI_RING);
  nyxAaCircle(g, 22, H / 2, 15, AVI_GLASS_H);
  const int ic = 22, iy = H / 2;
  switch (aviOsdKind) {
    case 1: aviIcSun(g, ic, iy, AVI_ACC2); break;
    case 2: aviIcSpk(g, ic - 1, iy, aviOsdBar == 0, AVI_ACC2); break;
    case 4: aviIcChev(g, ic - 4, iy, -1, 5, 2.0f, AVI_ACC2); aviIcChev(g, ic + 3, iy, -1, 5, 2.0f, AVI_ACC2); break;
    case 5: aviIcLock(g, ic, iy + 1, true, AVI_ACC2, AVI_GLASS_H); break;
    case 6: aviIcLock(g, ic, iy + 1, false, AVI_ACC2, AVI_GLASS_H); break;
    default: aviIcChev(g, ic - 3, iy, 1, 5, 2.0f, AVI_ACC2); aviIcChev(g, ic + 4, iy, 1, 5, 2.0f, AVI_ACC2); break;
  }
  g.setTextColor(TFT_WHITE);
  g.setTextSize(2);
  g.setCursor(46, aviOsdBar >= 0 ? 7 : 13);
  g.print(aviOsdTxt);
  g.setTextSize(1);
  if (aviOsdBar >= 0) {
    const int bx = 46, bw = W - 62, by = 28;
    nyxAaRR(g, bx, by, bw, 5, 2, AVI_GLASS_H);
    int fw = aviOsdBar * bw / 100;
    if (fw >= 5) nyxAaRR(g, bx, by, fw, 5, 2, AVI_ACC);
    else if (fw > 0) g.fillRect(bx, by, fw, 5, AVI_ACC);
  }
}
static void aviOsdPush() {
  if (!aviOsdSprOk) return;                          // sprite gagal dibuat -> tanpa OSD (video tetap normal)
  if (aviOsdDirty) { aviOsdRender(aviOsdSpr); aviOsdDirty = false; }
  aviOsdSpr.pushSprite(aviOsdX, AVI_OSD_Y, (uint16_t)0x0000);
}
static void aviOsdSetTxt(const char* txt, int pct) {
  snprintf(aviOsdTxt, sizeof(aviOsdTxt), "%s", txt);
  aviOsdBar = pct > 100 ? 100 : pct;
  aviOsdOn = true;
  aviOsdDirty = true;
  aviBarWake();
  aviOsdUntil = millis() + 1200;
  aviOsdPush();
}
// loncat: teks = waktu tujuan, ikon = arah terakhir (aviSeekDir)
static void aviOsdSet(const char* prefix, uint32_t ms) {
  (void)prefix;
  uint32_t s = ms / 1000, dur = aviDurMs();
  char b[24];
  snprintf(b, sizeof(b), "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
  aviOsdKind = aviSeekDir >= 0 ? 3 : 4;
  aviOsdSetTxt(b, dur ? (int)(((uint64_t)ms * 100ULL) / dur) : -1);
}
// garis progres tipis di tepi bawah. Video di-clip supaya tdk menimpanya, jadi
// cukup digambar saat berubah (bukan tiap frame) -> tdk berkedip.
static void aviDrawMiniBar(bool force) {
  uint32_t dur = aviDurMs();
  if (!dur) return;
  int W = display.width(), H = display.height();
  uint32_t cur = aviCurMs > dur ? dur : aviCurMs;
  int fw = (int)(((uint64_t)cur * (uint32_t)W) / dur);
  if (!force && !aviBarDirty && fw == aviBarFw) return;
  display.fillRect(fw, H - 3, W - fw, 3, AVI_TRACK);
  if (fw > 0) display.fillRect(0, H - 3, fw, 3, AVI_ACC);
  aviBarFw = fw; aviBarDirty = false;
}
static void aviBarWake() {            // munculkan garis progres, sembunyi lagi setelah AVI_BAR_HIDE_MS
  aviBarUntil = millis() + AVI_BAR_HIDE_MS;
  if (!aviBarShow) { aviBarShow = true; aviBarDirty = true; }
}
static void aviOsdTick() {           // dipanggil setelah tiap frame tampil
  if (aviBarShow && (long)(millis() - aviBarUntil) > 0) {
    aviBarShow = false;              // video tdk di-clip lagi -> frame berikut menimpa garisnya
    if (aviOffX > 0 || aviOffY > 0) display.fillRect(0, display.height() - 3, display.width(), 3, TFT_BLACK);
  }
  if (aviBarShow) aviDrawMiniBar(false);
  if (!aviOsdOn) return;
  if (millis() < aviOsdUntil) aviOsdPush();
  else {
    aviOsdOn = false;                // frame yg baru tampil sudah menimpa area OSD
    if (aviOffX > 0 || aviOffY > 0) display.fillRect(aviOsdX, AVI_OSD_Y, AVI_OSD_W, AVI_OSD_H, TFT_BLACK);   // video tdk full-layar: bersihkan manual
  }
}

// ---- cerah & volume ----
static void aviSetBri(int b) {
  if (b < 10) b = 10;
  if (b > 255) b = 255;
  if (b == brightness) return;
  brightness = b;
  display.setBrightness((uint8_t)b);
}
static void aviVolApply(int v, bool force) {      // kirim ke CAM maks tiap 60 ms, nilai akhir selalu terkirim
  if (v < 0) v = 0;
  if (v > 127) v = 127;
  aviVolCur = v; aviVolPend = v;
  if (force || millis() - aviVolMs >= 60) { musExtSetVol(v); aviVolMs = millis(); aviVolPend = -1; }
}
static void aviVolFlush() {
  if (aviVolPend >= 0) { musExtSetVol(aviVolPend); aviVolPend = -1; aviVolMs = millis(); }
}

// ---- helper teks ----
static void aviTextC(const char* t, int cx, int y, int size, uint16_t col) {
  display.setTextSize(size);
  if (display.textWidth(t) > display.width() - 8) display.setTextSize(1);
  display.setTextColor(col);
  display.setCursor(cx - display.textWidth(t) / 2, y);
  display.print(t);
  display.setTextSize(1);
}
static void aviFmtTime(char* out, size_t n, uint32_t ms) {
  uint32_t s = ms / 1000;
  if (s >= 3600) snprintf(out, n, "%u:%02u:%02u", (unsigned)(s / 3600), (unsigned)((s / 60) % 60), (unsigned)(s % 60));
  else           snprintf(out, n, "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

// ---- layar pembuka ----
// AVI_LOADER_V1: loading app Video = cincin 3 komet (sama dgn loading boot, boot_loader_core.h) + ikon play di tengah.
// Digambar ke sprite 49x49 lalu di-push 1x per frame. Ikut berputar selama proses blocking lewat aviLoaderTick()
// (dipanggil dari loop pengisian antrean, pembuatan indeks, dan tunggu BT di musExtBegin lewat musExtWaitHook).
// VID_MEWAH_V1: loader duduk di dalam KARTU kaca (aviCardSpr) di atas frame video yg digelapkan;
// latar sprite loader = warna kartu (aviLdBg) supaya persegi sprite tak kelihatan.
static LGFX_Sprite EXT_RAM_BSS_ATTR aviLdSpr(&display);
static bool          aviLdOn = false, aviLdSprOk = false;
static int           aviLdCx = 0, aviLdCy = 0;
static unsigned long aviLdT0 = 0, aviLdLast = 0;
static uint16_t      aviLdBg = 0x0000;
static uint8_t       aviLdPlay[22 * 22] EXT_RAM_BSS_ATTR;   // cakupan AA segitiga play (0..255)

// kartu kaca (dipakai juga oleh dialog Lanjut)
static LGFX_Sprite EXT_RAM_BSS_ATTR aviCardSpr(&display);
static bool aviCardOk = false;
static int  aviCardX = 0, aviCardY = 0, aviCardW = 0, aviCardH = 0;
static bool aviSpHints = false;
static char aviSpInfo[48] EXT_RAM_BSS_ATTR;
static char aviSpStat[40] EXT_RAM_BSS_ATTR;

static void aviCardFree() {
  if (aviCardOk) { aviCardSpr.deleteSprite(); aviCardOk = false; }
}
static bool aviCardMake(int w, int h) {
  aviCardFree();
  aviCardSpr.setColorDepth(16);
  aviCardSpr.setPsram(true);
  aviCardOk = aviCardSpr.createSprite(w, h);
  if (!aviCardOk) { aviCardSpr.setPsram(false); aviCardOk = aviCardSpr.createSprite(w, h); }
  return aviCardOk;
}

static void aviLoaderRender(float fade) {
  if (!aviLdSprOk) return;
  const int E = BL_EXT;
  const float t = (float)(millis() - aviLdT0) / 1000.0f;
  BlParams p; blParams(t, p);
  const uint16_t c0 = bootRGB(250, 62, 4), c1 = bootRGB(255, 205, 185);
  aviLdSpr.fillSprite(aviLdBg);
  for (int y = -E; y <= E; y++) for (int x = -E; x <= E; x++) {
    float m; float a = blPixel((float)x, (float)y, p, &m) * fade;
    if (a <= 0.01f) continue;
    aviLdSpr.drawPixel(E + x, E + y, lerpColor565(aviLdBg, lerpColor565(c0, c1, m), a));
  }
  for (int y = 0; y < 22; y++) for (int x = 0; x < 22; x++) {
    uint8_t q = aviLdPlay[y * 22 + x];
    if (q) aviLdSpr.drawPixel(E - 11 + x, E - 11 + y, lerpColor565(aviLdBg, 0xFFFF, (float)q / 255.0f * fade * 0.9f));
  }
  aviLdSpr.pushSprite(aviLdCx - E, aviLdCy - E);
}
static void aviLoaderTick() {
  if (!aviLdOn) return;
  unsigned long now = millis();
  if (now - aviLdLast < 16) return;
  aviLdLast = now;
  float fade = (float)(now - aviLdT0) / 250.0f; if (fade > 1.0f) fade = 1.0f;
  aviLoaderRender(fade);
}
static void aviLoaderEnd(bool fade) {
  if (!aviLdOn) { aviCardFree(); return; }
  if (fade) {
    unsigned long f0 = millis();
    for (;;) { float k = 1.0f - (float)(millis() - f0) / 180.0f; if (k <= 0.0f) break; aviLoaderRender(k); delay(1); }
  }
  aviLdOn = false;
  musExtWaitHook = nullptr;
  if (aviLdSprOk) { aviLdSpr.deleteSprite(); aviLdSprOk = false; }
  aviCardFree();
}
static void aviLoaderBegin(int cx, int cy) {
  if (aviLdOn) aviLoaderEnd(false);
  const int S = 2 * BL_EXT + 1;
  aviLdSpr.setColorDepth(16); aviLdSpr.setPsram(false);
  aviLdSprOk = aviLdSpr.createSprite(S, S);
  if (!aviLdSprOk) { aviLdSpr.setPsram(true); aviLdSprOk = aviLdSpr.createSprite(S, S); }
  if (!aviLdSprOk) return;
  // segitiga play (sedikit digeser ke kanan supaya pusat visualnya di tengah cincin), 4x4 supersampel
  const float ax = -3.5f, ay = -6.0f, bx = -3.5f, by = 6.0f, qx = 6.5f, qy = 0.0f;
  for (int y = 0; y < 22; y++) for (int x = 0; x < 22; x++) {
    int hit = 0;
    for (int sy = 0; sy < 4; sy++) for (int sx = 0; sx < 4; sx++) {
      float px = (float)(x - 11) + ((float)sx + 0.5f) / 4.0f, py = (float)(y - 11) + ((float)sy + 0.5f) / 4.0f;
      float d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
      float d2 = (px - qx) * (by - qy) - (bx - qx) * (py - qy);
      float d3 = (px - ax) * (qy - ay) - (qx - ax) * (py - ay);
      bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0), pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
      if (!(neg && pos)) hit++;
    }
    aviLdPlay[y * 22 + x] = (uint8_t)(hit * 255 / 16);
  }
  aviLdCx = cx; aviLdCy = cy; aviLdT0 = millis(); aviLdLast = 0; aviLdOn = true;
  musExtWaitHook = aviLoaderTick;
  aviLoaderTick();
}

// gambar isi kartu ke sprite lalu push 1x (cincin loader digambar terpisah di atasnya)
static void aviCardRender() {
  if (!aviCardOk) return;
  LGFX_Sprite& g = aviCardSpr;
  g.fillSprite(0x0000);
  nyxAaRR(g, 0, 0, aviCardW, aviCardH, 18, AVI_CARD_COL);
  nyxAaRRRing(g, 0, 0, aviCardW, aviCardH, 18, AVI_RING);
  g.drawFastHLine(26, 1, aviCardW - 52, AVI_RGB(44, 44, 54));          // kilau tipis di tepi atas
  const int cx = aviCardW / 2;
  aviGText(g, aviTitle, cx, 73, 2, TFT_WHITE);
  aviGText(g, aviSpInfo, cx, 95, 1, AVI_TXT2);
  aviGText(g, aviSpStat, cx, 109, 1, AVI_ACC);
  if (aviSpHints) {
    g.drawFastHLine(30, 126, aviCardW - 60, AVI_RING);
    aviGText(g, RPTR("Ketuk 2x tepi: -/+10 dtk"), cx, 136, 1, AVI_TXT2);
    aviGText(g, RPTR("Usap atas/bawah: cerah|volume"), cx, 148, 1, AVI_TXT2);
    aviGText(g, RPTR("Ketuk: panel | Tahan: stop"), cx, 160, 1, AVI_TXT2);
  }
  g.pushSprite(aviCardX, aviCardY, (uint16_t)0x0000);
}
static void aviSplashStatus(const char* msg) {
  snprintf(aviSpStat, sizeof(aviSpStat), "%s", msg);
  if (aviCardOk) { aviCardRender(); return; }
  int W = display.width();
  display.fillRect(0, aviSplashY - 2, W, 14, TFT_BLACK);
  aviTextC(msg, W / 2, aviSplashY, 1, AVI_GRAY);
}
static void aviSplash(const char* status, bool hints) {
  int W = display.width(), H = display.height();
  if (aviLdOn) aviLoaderEnd(false);                      // loader + kartu lama dibuang dulu (aviLoaderEnd ikut membebaskan kartu)
  aviCardFree();
  if (!aviDimOn) display.fillScreen(TFT_BLACK);          // ada latar frame video -> biarkan
  aviSpHints = hints;
  aviCardW = (W - 32 > 260) ? 260 : W - 32;
  aviCardH = hints ? 172 : 132;
  aviCardX = (W - aviCardW) / 2;
  aviCardY = (H - aviCardH) / 2 - 6;
  if (aviCardY < 4) aviCardY = 4;
  {
    char dt[12];
    uint32_t dms = (uint32_t)(((uint64_t)aviTotalFrames * aviUsPerFrame) / 1000ULL);
    aviFmtTime(dt, sizeof(dt), dms);
    uint32_t fps10 = aviUsPerFrame ? (uint32_t)(10000000ULL / aviUsPerFrame) : 0;
    snprintf(aviSpInfo, sizeof(aviSpInfo), "%ux%u | %u.%u fps | %s", (unsigned)aviW, (unsigned)aviH,
             (unsigned)(fps10 / 10), (unsigned)(fps10 % 10), dt);
  }
  snprintf(aviSpStat, sizeof(aviSpStat), "%s", status);
  aviCardMake(aviCardW, aviCardH);
  aviLdBg = aviCardOk ? AVI_CARD_COL : (uint16_t)0x0000;
  int cx = aviCardOk ? aviCardX + aviCardW / 2 : W / 2;
  int cy = aviCardOk ? aviCardY + 38 : H / 2 - 40;
  aviCardRender();
  aviLoaderBegin(cx, cy);                         // AVI_LOADER_V1; gagal alokasi sprite -> ikon lama di bawah
  if (aviCardOk) return;
  // cadangan tanpa sprite kartu: tampilan polos seperti dulu
  if (!aviLdOn) {
    display.drawCircle(cx, cy, 28, TFT_WHITE);
    display.drawCircle(cx, cy, 27, TFT_WHITE);
    display.fillTriangle(cx - 8, cy - 13, cx - 8, cy + 13, cx + 15, cy, TFT_WHITE);
  }
  aviTextC(aviTitle, cx, cy + 42, 2, TFT_WHITE);
  aviTextC(aviSpInfo, cx, cy + 62, 1, AVI_GRAY);
  aviSplashY = cy + 78;
  aviSplashStatus(status);
}

// =====================================================================
//  PANEL KONTROL (muncul saat ketuk = pause)  -- VID_MEWAH_V1
//   atas   : pil judul (nama + resolusi/fps) | tombol bulat Zoom, Home, Tutup
//   kiri   : slider cerah | kanan: slider volume (kapsul kaca, isi ember)
//   bawah  : lembar gelap: bar progres (geser), waktu, deret tombol
//            [kunci] [-10] [PLAY] [+10] [kecepatan]
//  Semua digambar ke sprite (anti-alias) lalu di-push; sprite dibuat saat panel
//  dibuka & dibebaskan saat ditutup. Piksel 0x0000 = transparan -> video tetap tampak.
// =====================================================================
static LGFX_Sprite EXT_RAM_BSS_ATTR aviPnTop(&display);    // pw x pnTopH
static LGFX_Sprite EXT_RAM_BSS_ATTR aviPnBar(&display);    // pw x 52  (tepi lembar + waktu + bar progres)
static LGFX_Sprite EXT_RAM_BSS_ATTR aviPnTr(&display);     // pw x (pnSH-52)  (deret tombol)
static LGFX_Sprite EXT_RAM_BSS_ATTR aviPnSl(&display);     // 30 x pnSlH  (dipakai bergantian utk 2 slider)

static void aviPanelLayout() {
  pnW = display.width(); pnH = display.height();
  pnTopH = 44; pnBtnY = 22;
  pnSH   = (pnH >= 300) ? 120 : 100;
  pnBy0  = pnH - pnSH;
  pnBarX = 16;
  pnBarW = pnW - 32;
  pnBarY = pnBy0 + 38;                           // pusat lintasan progres
  pnCy   = pnBy0 + 52 + (pnSH - 52) / 2;         // pusat deret tombol
  int sp = (pnW >= 300) ? 58 : 46;
  pnPlayX = pnW / 2;
  pnBackX = pnPlayX - sp;  pnFwdX = pnPlayX + sp;
  pnLockX = pnPlayX - 2 * sp;  pnMoreX = pnPlayX + 2 * sp;
  pnCloseX = pnW - 22;  pnHomeX = pnW - 56;  pnZoomX = pnW - 90;
  pnSlY  = pnTopH + 6;
  pnSlH  = pnBy0 - 8 - pnSlY;
  if (pnSlH < 50) pnSlH = 50;
  pnSlBX = 8;
  pnSlVX = pnW - 38;
}
static bool aviNear(int x, int y, int cx, int cy, int r) {
  int dx = x - cx, dy = y - cy;
  return dx * dx + dy * dy <= r * r;
}
static int aviBriPct() { return brightness * 100 / 255; }
static int aviVolPct() { return aviVolCur * 100 / 127; }

static void aviPnFree() {
  aviPnTop.deleteSprite(); aviPnBar.deleteSprite(); aviPnTr.deleteSprite(); aviPnSl.deleteSprite();
}
static bool aviPnMake(LGFX_Sprite& s, int w, int h) {
  s.setColorDepth(16);
  s.setPsram(true);
  if (s.createSprite(w, h)) return true;
  s.setPsram(false);
  return s.createSprite(w, h);
}
static bool aviPnAlloc() {
  bool ok = aviPnMake(aviPnTop, pnW, pnTopH) && aviPnMake(aviPnBar, pnW, 52) &&
            aviPnMake(aviPnTr, pnW, pnSH - 52) && aviPnMake(aviPnSl, 30, pnSlH);
  if (!ok) aviPnFree();
  return ok;
}

// rentang vertikal lintasan slider (koordinat sprite slider)
static void aviSlSpan(int* t0, int* t1) {
  bool shortSl = pnSlH < 110;
  *t0 = shortSl ? 30 : 34;
  *t1 = shortSl ? pnSlH - 10 : pnSlH - 26;
}
static void aviPnDrawSl(int which, int pct) {            // which 0 = cerah, 1 = volume
  LGFX_Sprite& g = aviPnSl;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  const int h = pnSlH;
  g.fillSprite(0x0000);
  nyxAaRR(g, 0, 0, 30, h, 15, AVI_PILL);
  nyxAaRRRing(g, 0, 0, 30, h, 15, AVI_RING);
  if (which) aviIcSpk(g, 14, 16, pct == 0, TFT_WHITE);
  else       aviIcSun(g, 15, 16, TFT_WHITE);
  int t0, t1;
  aviSlSpan(&t0, &t1);
  int th = t1 - t0;
  nyxAaRR(g, 11, t0, 8, th, 4, AVI_GLASS_H);
  int fh = th * pct / 100;
  if (fh > 0) {
    int fh2 = fh < 8 ? 8 : fh;
    nyxAaRR(g, 11, t1 - fh2, 8, fh2, 4, AVI_ACC);
  }
  nyxAaCircle(g, 15, t1 - fh, 8, lerpColor565(AVI_PILL, AVI_ACC, 0.28f));      // kilau
  nyxAaCircle(g, 15, t1 - fh, 5, TFT_WHITE);
  if (h >= 110) {
    char b[8];
    snprintf(b, sizeof(b), "%d", pct);
    aviGText(g, b, 15, h - 17, 1, AVI_TXT2);
  }
}
static int aviSliderPct(int y) {                          // posisi sentuh -> persen
  int t0, t1;
  aviSlSpan(&t0, &t1);
  int p = (pnSlY + t1 - y) * 100 / (t1 - t0);
  return p < 0 ? 0 : (p > 100 ? 100 : p);
}

static void aviPnDrawTop() {
  LGFX_Sprite& g = aviPnTop;
  g.fillSprite(0x0000);
  int leftBtn = (aviZoomCan ? pnZoomX : pnHomeX) - 17;
  int tw = leftBtn - 16;
  if (tw > 60) {
    nyxAaRR(g, 8, 6, tw, 32, 16, AVI_PILL);
    nyxAaRRRing(g, 8, 6, tw, 32, 16, AVI_RING);
    nyxAaCircle(g, 22, 22, 3, AVI_ACC);
    int maxc = (tw - 38) / 6;
    if (maxc < 4) maxc = 4;
    char tt[40];
    snprintf(tt, sizeof(tt), "%.*s", maxc > 39 ? 39 : maxc, aviTitle);
    g.setTextSize(1);
    g.setTextColor(TFT_WHITE);
    g.setCursor(32, 12);
    g.print(tt);
    uint32_t fps10 = aviUsPerFrame ? (uint32_t)(10000000ULL / aviUsPerFrame) : 0;
    char st[48];
    snprintf(st, sizeof(st), "%ux%u | %u.%u fps", (unsigned)aviW, (unsigned)aviH, (unsigned)(fps10 / 10), (unsigned)(fps10 % 10));
    char s2[40];
    snprintf(s2, sizeof(s2), "%.*s", maxc > 39 ? 39 : maxc, st);
    g.setTextColor(AVI_TXT2);
    g.setCursor(32, 23);
    g.print(s2);
  }
  nyxAaCircle(g, pnCloseX, pnBtnY, 15, AVI_PILL);
  nyxAaCircleRing(g, pnCloseX, pnBtnY, 15, AVI_RING);
  aviIcX(g, pnCloseX, pnBtnY, TFT_WHITE);
  nyxAaCircle(g, pnHomeX, pnBtnY, 15, AVI_PILL);
  nyxAaCircleRing(g, pnHomeX, pnBtnY, 15, AVI_RING);
  aviIcHome(g, pnHomeX, pnBtnY, TFT_WHITE);
  if (aviZoomCan) {
    bool on = aviZoomActive;
    nyxAaCircle(g, pnZoomX, pnBtnY, 15, on ? AVI_ACC : AVI_PILL);
    if (!on) nyxAaCircleRing(g, pnZoomX, pnBtnY, 15, AVI_RING);
    g.setTextSize(1);
    g.setTextColor(on ? (uint16_t)TFT_BLACK : (uint16_t)TFT_WHITE);
    g.setCursor(pnZoomX - 2, pnBtnY - 3);
    g.print("Z");
  }
}

static void aviPnDrawBar(uint32_t ms) {                   // tepi lembar + waktu + bar progres
  LGFX_Sprite& g = aviPnBar;
  uint32_t dur = aviDurMs();
  char a[12], b[12];
  aviFmtTime(a, sizeof(a), ms);
  aviFmtTime(b, sizeof(b), dur);
  g.fillSprite(0x0000);
  nyxAaRR(g, 0, 0, pnW, 80, 22, AVI_SHEET);                // lebih tinggi dari sprite -> sudut bawah terpotong
  nyxAaRR(g, pnW / 2 - 14, 7, 28, 4, 2, AVI_RING);         // pegangan
  g.setTextSize(1);
  g.setTextColor(TFT_WHITE);
  g.setCursor(pnBarX, 17);
  g.print(a);
  g.setTextColor(AVI_TXT2);
  g.setCursor(pnBarX + pnBarW - g.textWidth(b), 17);
  g.print(b);
  const int ty = 38;                                       // pusat lintasan (koordinat sprite)
  nyxAaRR(g, pnBarX, ty - 3, pnBarW, 6, 3, AVI_GLASS_H);
  int fw = dur ? (int)(((uint64_t)(ms > dur ? dur : ms) * (uint32_t)pnBarW) / dur) : 0;
  if (fw >= 6) {
    nyxAaRR(g, pnBarX, ty - 3, fw, 6, 3, AVI_ACC);
    if (fw > 10) g.drawFastHLine(pnBarX + 4, ty - 2, fw - 8, AVI_ACC2);   // kilau tipis
  } else if (fw > 0) {
    g.fillRect(pnBarX, ty - 3, fw, 6, AVI_ACC);
  }
  nyxAaCircle(g, pnBarX + fw, ty, 11, lerpColor565(AVI_SHEET, AVI_ACC, 0.22f));
  nyxAaCircle(g, pnBarX + fw, ty, 7, TFT_WHITE);
}

static void aviPnDrawTr() {                               // deret tombol
  LGFX_Sprite& g = aviPnTr;
  const int h = pnSH - 52, cy = h / 2;
  g.fillSprite(AVI_SHEET);
  // kunci layar
  nyxAaCircle(g, pnLockX, cy, 16, AVI_GLASS);
  nyxAaCircleRing(g, pnLockX, cy, 16, AVI_RING);
  aviIcLock(g, pnLockX, cy + 1, false, TFT_WHITE, AVI_GLASS);
  // -10 / +10
  bool sk = aviCkN > 0;
  uint16_t fc = sk ? (uint16_t)TFT_WHITE : (uint16_t)AVI_DARK;
  g.setTextSize(1);
  nyxAaCircle(g, pnBackX, cy, 17, AVI_GLASS);
  nyxAaCircleRing(g, pnBackX, cy, 17, AVI_RING);
  aviIcChev(g, pnBackX - 8, cy, -1, 4, 1.7f, fc);
  g.setTextColor(fc);
  g.setCursor(pnBackX - 2, cy - 3);
  g.print("10");
  nyxAaCircle(g, pnFwdX, cy, 17, AVI_GLASS);
  nyxAaCircleRing(g, pnFwdX, cy, 17, AVI_RING);
  aviIcChev(g, pnFwdX + 8, cy, 1, 4, 1.7f, fc);
  g.setTextColor(fc);
  g.setCursor(pnFwdX - 10, cy - 3);
  g.print("10");
  // PLAY (tombol utama, aksen ember + kilau lembut)
  nyxAaCircle(g, pnPlayX, cy, 24, lerpColor565(AVI_SHEET, AVI_ACC, 0.20f));
  nyxAaCircle(g, pnPlayX, cy, 20, AVI_ACC);
  nyxAaCircleRing(g, pnPlayX, cy, 20, lerpColor565(AVI_ACC, AVI_ACC2, 0.6f));
  aviAaTri(g, (float)(pnPlayX - 6), (float)(cy - 9), (float)(pnPlayX - 6), (float)(cy + 9), (float)(pnPlayX + 10), (float)cy, AVI_PILL);
  // kecepatan (aktif hanya utk video tanpa jam audio)
  bool dis = aviAudioClk;
  nyxAaRR(g, pnMoreX - 22, cy - 13, 44, 26, 13, dis ? (uint16_t)AVI_SHEET : (uint16_t)AVI_GLASS);
  nyxAaRRRing(g, pnMoreX - 22, cy - 13, 44, 26, 13, AVI_RING);
  const char* lb = aviSpdLbl[aviSpdIdx];
  g.setTextColor(dis ? (uint16_t)AVI_DARK : (aviSpdIdx != 2 ? (uint16_t)AVI_ACC : (uint16_t)TFT_WHITE));
  g.setCursor(pnMoreX - g.textWidth(lb) / 2, cy - 3);
  g.print(lb);
}

static void aviPnPushSl(int which) {
  aviPnDrawSl(which, which ? aviVolPct() : aviBriPct());
  aviPnSl.pushSprite(which ? pnSlVX : pnSlBX, pnSlY, (uint16_t)0x0000);
}
static void aviPnPushBar(uint32_t ms) {
  aviPnDrawBar(ms);
  aviPnBar.pushSprite(0, pnBy0, (uint16_t)0x0000);
}
static void aviPnPushTr() {
  aviPnDrawTr();
  aviPnTr.pushSprite(0, pnBy0 + 52);
}
static void aviPnFull(uint32_t ms) {
  aviPnDrawTop();
  aviPnTop.pushSprite(0, 0, (uint16_t)0x0000);
  aviPnPushBar(ms);
  aviPnPushTr();
  aviPnPushSl(0);
  aviPnPushSl(1);
}

static void aviDoSeek(uint32_t ms, bool osd);
static void aviResumeStore(uint32_t ms);

// loncat saat panel terbuka: tetap PAUSE di frame tujuan
static uint32_t aviPanelSeek(uint32_t ms, unsigned long* pauseStart) {
  uint32_t dur = aviDurMs();
  if (dur > 2000 && ms > dur - 2000) ms = dur - 2000;
  aviDoSeek(ms, false);
  if (aviVqCount >= 1) {
    int sl = aviVqHead;
    if (aviVqSize[sl] > 0) aviShowFrame(aviVq + (size_t)sl * aviSlotSize, aviVqSize[sl]);
  }
  if (aviAudioClk) musExtPause(true);
  *pauseStart = millis();
  return ms;
}

// sesi pause: kembali kalau lanjut main atau aviReqStop (Tutup / Home) diset; aviReqLock = kunci layar setelah lanjut
static void aviRunPanel(uint32_t vt) {
  aviPanelLayout();
  if (!aviPnAlloc()) { showToast(RPTR("RAM kurang utk panel")); return; }
  unsigned long pauseStart = millis();
  if (aviAudioClk) musExtPause(true);
  aviReqStop = false; aviReqHome = false; aviReqLock = false;
  uint32_t shown = vt;
  aviPnFull(shown);
  aviResumeStore(vt);                              // simpan posisi saat pause

  lgfx::touch_point_t tp;
  while (getInputPoint(tp)) delay(10);             // tunggu jari ketukan pertama lepas
  bool resume = false;
  while (!resume && !aviReqStop) {
    if (getInputPoint(tp)) {
      int x = (int)tp.x, y = (int)tp.y;
      if (aviNear(x, y, pnCloseX, pnBtnY, 20))        { aviReqStop = true; }
      else if (aviNear(x, y, pnHomeX, pnBtnY, 20))    { aviReqStop = true; aviReqHome = true; }
      else if (aviZoomCan && aviNear(x, y, pnZoomX, pnBtnY, 20)) {
        aviZoomPref = !aviZoomPref;                // zoom nyala/mati; frame tampil ulang sesuai mode baru
        aviZoomPrefSave();
        aviZoomSetup();
        aviScaleReady = false;
        display.fillScreen(TFT_BLACK);
        if (aviVqCount >= 1 && aviVqSize[aviVqHead] > 0) aviShowFrame(aviVq + (size_t)aviVqHead * aviSlotSize, aviVqSize[aviVqHead]);
        aviPnFull(shown);
      }
      else if (aviNear(x, y, pnPlayX, pnCy, 30))      { resume = true; }
      else if (aviNear(x, y, pnLockX, pnCy, 24))      { aviReqLock = true; resume = true; }
      else if (aviCkN > 0 && aviNear(x, y, pnBackX, pnCy, 25)) {
        shown = aviPanelSeek(shown > AVI_SEEK_STEP_MS ? shown - AVI_SEEK_STEP_MS : 0, &pauseStart);
        aviPnFull(shown);
      }
      else if (aviCkN > 0 && aviNear(x, y, pnFwdX, pnCy, 25)) {
        shown = aviPanelSeek(shown + AVI_SEEK_STEP_MS, &pauseStart);
        aviPnFull(shown);
      }
      else if (x >= pnMoreX - 26 && x <= pnMoreX + 26 && y >= pnCy - 20 && y <= pnCy + 20) {
        if (aviAudioClk) {
          showToast(RPTR("Kecepatan hanya utk video tanpa suara"));
        } else {
          aviSpdIdx = (aviSpdIdx + 1) % 6;
          aviSpd100 = aviSpdTab[aviSpdIdx];
          aviPausedAccum = 0;                        // rebase jam dinding: waktu video tetap 'shown' saat lanjut
          aviT0 = pauseStart - (unsigned long)(((uint64_t)shown * 100ULL) / (uint64_t)aviSpd100);
          aviPnPushTr();
        }
      }
      else if (aviCkN > 0 && y >= pnBarY - 16 && y <= pnBarY + 16 && x >= pnBarX - 12 && x <= pnBarX + pnBarW + 12) {
        // geser bar progres, lepas jari = loncat (tetap pause)
        uint32_t dur = aviDurMs(), sel = shown;
        int lastPx = -1;
        while (getInputPoint(tp)) {
          int px = (int)tp.x - pnBarX;
          if (px < 0) px = 0;
          if (px > pnBarW) px = pnBarW;
          if (px != lastPx) {
            lastPx = px;
            sel = (uint32_t)(((uint64_t)dur * (uint32_t)px) / (uint32_t)pnBarW);
            aviPnPushBar(sel);
          }
          delay(8);
        }
        shown = aviPanelSeek(sel, &pauseStart);
        aviPnFull(shown);
      }
      else if (y >= pnSlY && y <= pnSlY + pnSlH && x >= pnSlBX - 4 && x <= pnSlBX + 34) {
        while (getInputPoint(tp)) {                 // slider kecerahan
          int p = aviSliderPct((int)tp.y);
          aviSetBri(p * 255 / 100);
          aviPnPushSl(0);
          delay(8);
        }
      }
      else if (y >= pnSlY && y <= pnSlY + pnSlH && x >= pnSlVX - 4 && x <= pnSlVX + 34) {
        while (getInputPoint(tp)) {                 // slider volume
          int p = aviSliderPct((int)tp.y);
          aviVolApply(p * 127 / 100, false);
          aviPnPushSl(1);
          delay(8);
        }
        aviVolFlush();
      }
      else if (y < pnBy0 && y > pnTopH) { resume = true; }       // ketuk area video = lanjut
      else { while (getInputPoint(tp)) delay(10); }              // sentuh area kosong lembar bawah
      if (!resume) while (getInputPoint(tp)) delay(10);
    }
    if (wifiConnected && webServerRunning) webServer.handleClient();
    delay(5);
  }
  while (getInputPoint(tp)) delay(10);
  aviPnFree();
  if (!aviReqStop) {
    if (aviAudioClk) musExtPause(false);
    if (aviOffX > 0 || aviOffY > 0) display.fillScreen(TFT_BLACK);   // video full-layar: frame berikut menimpa panel, tanpa kedip hitam
    aviBarShow = true; aviBarDirty = true; aviBarUntil = millis() + AVI_BAR_HIDE_MS;
    aviPausedAccum += millis() - pauseStart;
  }
}

static void aviFreeAll() {
  if (aviJpeg) { aviJpeg->~JPEGDEC(); aviJpeg = nullptr; }
  if (aviJpegMem) { heap_caps_free(aviJpegMem); aviJpegMem = nullptr; }
  if (aviVq)  { heap_caps_free(aviVq);  aviVq = nullptr; }
  if (aviTmp) { heap_caps_free(aviTmp); aviTmp = nullptr; }
  if (aviCkOff) { heap_caps_free(aviCkOff); aviCkOff = nullptr; }
  if (aviCkAud) { heap_caps_free(aviCkAud); aviCkAud = nullptr; }
  aviZoomFree();
  aviSlotN = 0; aviVqCount = 0; aviVqHead = 0; aviCkN = 0;
}

static bool aviAllocAll() {
  // objek JPEGDEC: RAM internal dulu (lebih cepat), PSRAM sbg cadangan
  aviJpegMem = heap_caps_malloc(sizeof(JPEGDEC), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!aviJpegMem) aviJpegMem = heap_caps_malloc(sizeof(JPEGDEC), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!aviJpegMem) return false;
  aviJpeg = new (aviJpegMem) JPEGDEC();

  aviTmp = (uint8_t*)heap_caps_malloc(AVI_AUD_CHUNK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!aviTmp) aviTmp = (uint8_t*)heap_caps_malloc(AVI_AUD_CHUNK, MALLOC_CAP_8BIT);
  if (!aviTmp) return false;

  uint32_t slot = (aviW * aviH) / 2;               // 320x240 -> ~38 KB per slot (frame q~7 cuma ~8-15 KB)
  if (slot < 16384) slot = 16384;
  if (slot > 98304) slot = 98304;
  aviSlotSize = slot;
  const int cand[] = { AVI_SLOTS_MAX, 28, 20, 12, 8 };
  for (int i = 0; i < 5; i++) {
    aviVq = (uint8_t*)heap_caps_malloc((size_t)cand[i] * slot, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (aviVq) { aviSlotN = cand[i]; break; }
  }
  if (!aviVq) return false;

  // tabel titik lompat (opsional: gagal alokasi -> seek/resume mati, video tetap jalan)
  aviCkOff = (uint32_t*)heap_caps_malloc(AVI_CK_MAX * sizeof(uint32_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  aviCkAud = (uint32_t*)heap_caps_malloc(AVI_CK_MAX * sizeof(uint32_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!aviCkOff || !aviCkAud) {
    if (aviCkOff) { heap_caps_free(aviCkOff); aviCkOff = nullptr; }
    if (aviCkAud) { heap_caps_free(aviCkAud); aviCkAud = nullptr; }
  }
  return true;
}

// =====================================================================
//  INDEKS SEEK: baca idx1 -> tabel titik lompat tiap ~1 dtk video
// =====================================================================
static void aviBuildIndex() {
  aviCkN = 0; aviIdxFrames = 0;
  if (!aviCkOff || !aviCkAud || !aviTmp) return;

  uint8_t h[8];
  aviSeekTo(aviMoviEnd);
  if (aviRead(h, 8) != 8 || !aviIs(h, "idx1")) return;       // tanpa idx1 -> seek mati
  uint32_t ebase = aviMoviEnd + 8;
  if (ebase >= aviFileSize) return;
  uint32_t n = aviLE32(h + 4) / 16;
  uint32_t avail = (aviFileSize - ebase) / 16;
  if (n > avail) n = avail;
  if (n == 0) return;

  // offset idx1 bisa relatif ke tag 'movi' (standar) atau absolut: cek dgn membaca chunk-nya
  uint32_t base = 0; bool ok = false;
  uint8_t e[16], c[4];
  for (uint32_t i = 0; i < n && i < 8 && !ok; i++) {
    aviSeekTo(ebase + i * 16);
    if (aviRead(e, 16) != 16) return;
    if (e[0] < '0' || e[0] > '9') continue;
    uint32_t off = aviLE32(e + 8);
    uint32_t cand[2] = { aviMoviTag + off, off };
    for (int k = 0; k < 2 && !ok; k++) {
      if (cand[k] + 4 > aviFileSize) continue;
      aviSeekTo(cand[k]);
      if (aviRead(c, 4) == 4 && memcmp(c, e, 4) == 0) { base = (k == 0) ? aviMoviTag : 0; ok = true; }
    }
  }
  if (!ok) return;

  uint32_t fps = 1000000UL / (aviUsPerFrame ? aviUsPerFrame : 66667);
  if (fps < 1) fps = 1;
  uint32_t step = fps;
  if (n / step > AVI_CK_MAX) step = (n + AVI_CK_MAX - 1) / AVI_CK_MAX;
  aviCkStep = step;

  uint32_t vf = 0, done = 0;
  uint64_t ab = 0;
  const uint32_t per = AVI_AUD_CHUNK / 16;
  aviSeekTo(ebase);
  while (done < n) {
    uint32_t cnt = n - done; if (cnt > per) cnt = per;
    if (aviRead(aviTmp, cnt * 16) != (int)(cnt * 16)) break;
    for (uint32_t i = 0; i < cnt; i++) {
      const uint8_t* q = aviTmp + i * 16;
      if (q[0] < '0' || q[0] > '9' || q[1] < '0' || q[1] > '9') continue;
      int sn = (q[0] - '0') * 10 + (q[1] - '0');
      if (sn == aviVidStream && q[2] == 'd') {
        if ((vf % step) == 0) {
          uint32_t ci = vf / step;
          if (ci < AVI_CK_MAX) {
            uint32_t vms = (uint32_t)(((uint64_t)vf * aviUsPerFrame) / 1000ULL);
            uint32_t ams = aviAudBps ? (uint32_t)((ab * 1000ULL) / aviAudBps) : vms;
            if (ams > vms + 3000 || vms > ams + 3000) ams = vms;      // data audio meragukan -> pakai waktu video
            aviCkOff[ci] = base + aviLE32(q + 8);
            aviCkAud[ci] = ams;
            aviCkN = (int)ci + 1;
          }
        }
        vf++;
      } else if (sn == aviAudStream && q[2] == 'w') {
        ab += aviLE32(q + 12);
      }
    }
    done += cnt;
    aviLoaderTick();   // AVI_LOADER_V1
  }
  aviIdxFrames = vf;
  if (vf == 0) aviCkN = 0;
}

static int aviCkFor(uint32_t ms) {
  if (aviCkN <= 0) return -1;
  uint64_t fr = ((uint64_t)ms * 1000ULL) / (aviUsPerFrame ? aviUsPerFrame : 66667);
  uint32_t i = (uint32_t)(fr / aviCkStep);
  if (i >= (uint32_t)aviCkN) i = (uint32_t)aviCkN - 1;
  return (int)i;
}

// arahkan demuxer ke titik lompat terdekat sebelum 'ms' (antrean video dikosongkan)
static void aviSetPos(uint32_t ms) {
  aviVqHead = 0; aviVqCount = 0; aviEof = false; aviFinSig = false;
  int ck = (ms == 0) ? -1 : aviCkFor(ms);
  if (ck <= 0) {
    aviPos = aviMoviFirst; aviFrameNo = 0; aviAudOriginMs = 0; aviWallOriginMs = 0;
  } else {
    aviPos = aviCkOff[ck];
    aviFrameNo = (uint32_t)ck * aviCkStep;
    aviAudOriginMs = aviCkAud[ck];
    aviWallOriginMs = (uint32_t)(((uint64_t)aviFrameNo * aviUsPerFrame) / 1000ULL);
  }
}

// isi antrean (~1 dtk video) + tunggu CAM benar2 mulai memutar. return pesan error audio / nullptr
static const char* aviPrefillSync() {
  const char* audMsg = nullptr;
  int fps = (int)(1000000UL / (aviUsPerFrame ? aviUsPerFrame : 66667));
  int want = fps < 4 ? 4 : fps;
  if (want > aviSlotN - 2) want = aviSlotN - 2;
  unsigned long tp0 = millis();
  while (!aviEof && aviVqCount < want && millis() - tp0 < 4000) {
    if (aviPump() == 0) break;
    aviLoaderTick();   // AVI_LOADER_V1
  }
  aviAudioClk = false;
  if (aviAudioOn) {
    unsigned long tw = millis();
    while (millis() - tw < 4000 && musExtClockMs() == 0) {
      aviPump();
      aviLoaderTick();   // AVI_LOADER_V1
      delay(5);
    }
    if (musExtClockMs() > 0) aviAudioClk = true;
    else { aviAudioOn = false; musExtEnd(); audMsg = RPTR("Audio tdk mulai: tanpa suara"); }
  }
  return audMsg;
}

// VID_MEWAH_V1: gambar 1 frame di titik 'ms' (digelapkan) sbg latar dialog Lanjut / layar loading.
// Antrean dikosongkan lagi sesudahnya (aviPlayFile memanggil aviSetPos sendiri).
static void aviBackdrop(uint32_t ms) {
  aviDimOn = false;
  if (!aviJpeg || aviSlotN < 3) return;
  aviSetPos(ms);
  unsigned long t0 = millis();
  int guard = 0;
  while (!aviEof && aviVqCount < 3 && millis() - t0 < 1200 && guard++ < 400) {
    if (aviPump() == 0) break;
  }
  for (int i = 0; i < aviVqCount; i++) {
    int sl = (aviVqHead + i) % aviSlotN;
    if (aviVqSize[sl] == 0) continue;
    display.fillScreen(TFT_BLACK);
    aviDimOn = true;
    if (!aviShowFrame(aviVq + (size_t)sl * aviSlotSize, aviVqSize[sl])) {
      aviDimOn = false;
      display.fillScreen(TFT_BLACK);
    }
    break;
  }
  aviSetPos(ms);
}

// loncat ke 'ms' saat memutar: restart audio di CAM + isi ulang antrean
static void aviDoSeek(uint32_t ms, bool osd) {
  if (aviCkN <= 0) return;
  uint32_t dur = aviDurMs();
  if (dur > 2000 && ms > dur - 2000) ms = dur - 2000;
  if (osd) aviOsdSet(RPTR("Cari"), ms);

  bool hadAudio = aviAudioOn;
  if (aviAudioOn) {
    musExtEnd();
    unsigned long t0 = millis();
    while (musExtActive() && millis() - t0 < 500) delay(5);   // tunggu musTask benar2 berhenti baca ring
  }
  aviAudioClk = false;
  aviSetPos(ms);
  if (hadAudio) {
    int rc = musExtBegin();
    aviAudioOn = (rc == 0);
    if (rc != 0) showToast(RPTR("Audio gagal lanjut: tanpa suara"));
  }
  const char* m = aviPrefillSync();
  if (m) showToast(m);
  aviT0 = aviWallT0For(aviWallOriginMs);
  aviPausedAccum = 0;
  aviCurMs = aviWallOriginMs;
  if (osd) aviOsdSet(RPTR("Cari"), ms);            // perpanjang tampilnya OSD setelah selesai
  Serial.printf("[AVI] seek -> %lu ms (frame %lu)\n", (unsigned long)ms, (unsigned long)aviFrameNo);
}

// =====================================================================
//  RESUME: posisi terakhir per video (NVS "avires", MRU 8 video)
//  Kunci = hash nama file + ukuran file.
// =====================================================================
static uint32_t aviMakeKey(const String& name, uint32_t size) {
  uint32_t h = 2166136261UL;
  for (size_t i = 0; i < name.length(); i++) { h ^= (uint8_t)name[i]; h *= 16777619UL; }
  h ^= size; h *= 16777619UL;
  return h ? h : 1;
}

static uint32_t aviResumeLookup(uint32_t key) {
  uint32_t t[AVI_RESUME_SLOTS * 2];
  memset(t, 0, sizeof(t));
  Preferences p;
  if (!p.begin("avires", true)) return 0;
  p.getBytes("t", t, sizeof(t));
  p.end();
  for (int i = 0; i < AVI_RESUME_SLOTS; i++)
    if (t[2 * i] == key) return t[2 * i + 1];
  return 0;
}
static uint32_t aviResumeGet() { return aviResumeLookup(aviKey); }

// dipakai daftar video (phone.ino): posisi tersimpan (ms) utk file ini, 0 = belum pernah / sudah tamat
uint32_t aviResumeFor(const String& filename, uint32_t size) {
  return aviResumeLookup(aviMakeKey(filename, size));
}

// ms = 0 -> hapus entri video ini. Posisi < MIN atau hampir tamat otomatis dihapus.
static void aviResumeStore(uint32_t ms) {
  if (aviCkN <= 0) return;
  uint32_t dur = aviDurMs();
  if (ms < AVI_RESUME_MIN_MS || (dur && ms + AVI_RESUME_TAIL_MS > dur)) ms = 0;

  uint32_t t[AVI_RESUME_SLOTS * 2], nw[AVI_RESUME_SLOTS * 2];
  memset(t, 0, sizeof(t)); memset(nw, 0, sizeof(nw));
  Preferences p;
  if (!p.begin("avires", false)) return;
  p.getBytes("t", t, sizeof(t));

  uint32_t old = 0;
  for (int i = 0; i < AVI_RESUME_SLOTS; i++) if (t[2 * i] == aviKey) old = t[2 * i + 1];
  if (ms == 0 && old == 0) { p.end(); return; }                       // tdk ada yg berubah
  if (ms && old && (ms > old ? ms - old : old - ms) < 1000) { p.end(); return; }

  int k = 0;
  if (ms) { nw[0] = aviKey; nw[1] = ms; k = 1; }
  for (int i = 0; i < AVI_RESUME_SLOTS && k < AVI_RESUME_SLOTS; i++) {
    if (t[2 * i] && t[2 * i] != aviKey) { nw[2 * k] = t[2 * i]; nw[2 * k + 1] = t[2 * i + 1]; k++; }
  }
  p.putBytes("t", nw, sizeof(nw));
  p.end();
}

// layar tanya "Lanjutkan menonton?" -> true = lanjut dari posisi tersimpan, false = dari awal
// VID_MEWAH_V1: dialog Lanjut = kartu kaca di atas frame video (titik lanjut) yg digelapkan.
// pressed: 0 normal | 1 "Dari awal" ditekan | 2 "Lanjutkan" ditekan
static void aviAskRender(int cw, int ch, uint32_t ms, uint32_t dur, int pressed) {
  LGFX_Sprite& g = aviCardSpr;
  g.fillSprite(0x0000);
  nyxAaRR(g, 0, 0, cw, ch, 20, AVI_CARD_COL);
  nyxAaRRRing(g, 0, 0, cw, ch, 20, AVI_RING);
  g.drawFastHLine(30, 1, cw - 60, AVI_RGB(44, 44, 54));
  const int cx = cw / 2;
  aviGText(g, RPTR("LANJUT MENONTON"), cx, 16, 1, AVI_ACC);
  aviGText(g, aviTitle, cx, 32, 2, TFT_WHITE);
  char a[12], b[12], bb[16];
  aviFmtTime(a, sizeof(a), ms);
  aviFmtTime(b, sizeof(b), dur);
  snprintf(bb, sizeof(bb), " / %s", b);
  g.setTextSize(2);
  int w1 = g.textWidth(a), w2 = g.textWidth(bb);
  int sx = cx - (w1 + w2) / 2;
  g.setTextColor(TFT_WHITE); g.setCursor(sx, 62); g.print(a);
  g.setTextColor(AVI_TXT2);  g.setCursor(sx + w1, 62); g.print(bb);
  g.setTextSize(1);
  // progres
  const int bx = 22, bw = cw - 44, by = 92;
  nyxAaRR(g, bx, by, bw, 5, 2, AVI_GLASS_H);
  int fw = dur ? (int)(((uint64_t)ms * (uint32_t)bw) / dur) : 0;
  if (fw >= 5) nyxAaRR(g, bx, by, fw, 5, 2, AVI_ACC);
  else if (fw > 0) g.fillRect(bx, by, fw, 5, AVI_ACC);
  nyxAaCircle(g, bx + fw, by + 2, 9, lerpColor565(AVI_CARD_COL, AVI_ACC, 0.25f));
  nyxAaCircle(g, bx + fw, by + 2, 5, TFT_WHITE);
  // tombol
  const int bh = 44, byb = 114, gap = 10, bw2 = (cw - 44 - gap) / 2;
  const int ts = (bw2 >= 112) ? 2 : 1;
  const int ty = byb + (bh - 8 * ts) / 2;
  nyxAaRR(g, 22, byb, bw2, bh, 22, pressed == 1 ? (uint16_t)AVI_GLASS_H : (uint16_t)AVI_GLASS);
  nyxAaRRRing(g, 22, byb, bw2, bh, 22, AVI_RING);
  aviGText(g, RPTR("Dari awal"), 22 + bw2 / 2, ty, ts, TFT_WHITE);
  nyxAaRR(g, 22 + bw2 + gap, byb, bw2, bh, 22, pressed == 2 ? (uint16_t)AVI_ACC2 : (uint16_t)AVI_ACC);
  aviGText(g, RPTR("Lanjutkan"), 22 + bw2 + gap + bw2 / 2, ty, ts, AVI_PILL);
}

static bool aviAskResume(uint32_t ms) {
  aviLoaderEnd(false);   // AVI_LOADER_V1: dialog ini menggambar layar sendiri
  int W = display.width(), H = display.height();
  uint32_t dur = aviDurMs();
  const int cw = (W - 28 > 280) ? 280 : W - 28, ch = 176;
  const int cx0 = (W - cw) / 2, cy0 = (H - ch) / 2;
  const int byb = 114, bh = 44;
  lgfx::touch_point_t tp;
  while (getInputPoint(tp)) delay(10);              // tunggu jari dari menu terangkat

  if (aviCardMake(cw, ch)) {
    if (!aviDimOn) display.fillScreen(TFT_BLACK);
    aviAskRender(cw, ch, ms, dur, 0);
    aviCardSpr.pushSprite(cx0, cy0, (uint16_t)0x0000);
    while (true) {
      if (getInputPoint(tp)) {
        int x = (int)tp.x - cx0, y = (int)tp.y - cy0;
        if (y >= byb - 10 && y <= byb + bh + 10) {
          bool lanjut = (x >= cw / 2);
          aviAskRender(cw, ch, ms, dur, lanjut ? 2 : 1);          // umpan balik tekan
          aviCardSpr.pushSprite(cx0, cy0, (uint16_t)0x0000);
          while (getInputPoint(tp)) delay(10);
          delay(70);
          aviCardFree();
          return lanjut;
        }
      }
      if (wifiConnected && webServerRunning) webServer.handleClient();
      delay(10);
    }
  }

  // cadangan tanpa sprite: dialog polos
  char a[12], b[12], tt[28];
  aviFmtTime(a, sizeof(a), ms);
  aviFmtTime(b, sizeof(b), dur);
  snprintf(tt, sizeof(tt), "%s / %s", a, b);
  display.fillScreen(TFT_BLACK);
  aviTextC(RPTR("Lanjutkan menonton?"), W / 2, H / 2 - 70, 2, TFT_WHITE);
  aviTextC(tt, W / 2, H / 2 - 44, 2, AVI_GRAY);
  int bw = (W - 50) / 2, by = H / 2 + 6;
  display.drawRoundRect(20, by, bw, 50, 12, TFT_WHITE);
  display.fillRoundRect(30 + bw, by, bw, 50, 12, TFT_WHITE);
  aviTextC(RPTR("Dari awal"), 20 + bw / 2, by + 18, 2, TFT_WHITE);
  aviTextC(RPTR("Lanjutkan"), 30 + bw + bw / 2, by + 18, 2, TFT_BLACK);
  while (true) {
    if (getInputPoint(tp)) {
      int x = (int)tp.x, y = (int)tp.y;
      if (y >= by - 8 && y <= by + 58) {
        bool lanjut = (x >= 25 + bw);
        while (getInputPoint(tp)) delay(10);
        return lanjut;
      }
    }
    if (wifiConnected && webServerRunning) webServer.handleClient();
    delay(10);
  }
}

// =====================================================================
//  THUMBNAIL utk daftar video (dipanggil phone.ino)
//   - Frame diambil ~10% dari video (lewat idx1), .mjpeg mentah = frame pertama.
//   - Di-decode skala kecil lalu diperkecil ke 64x48 (fit, dgn bingkai hitam).
//   - Cache di SD: /.thumbs/<hash>.th (12 byte header + 64*48*2 piksel), jadi
//     pembukaan daftar berikutnya instan, juga setelah reboot.
// =====================================================================
#define AVI_TH_W      64
#define AVI_TH_H      48
#define AVI_TH_BYTES  (AVI_TH_W * AVI_TH_H * 2)
static uint16_t* aviThTmp = nullptr;      // hasil decode skala kecil (sebelum diperkecil)
static int       aviThTW = 0, aviThTH = 0;

static int aviThDraw(JPEGDRAW* d) {
  if (!aviThTmp) return 0;
  const uint16_t* src = (const uint16_t*)d->pPixels;
  for (int yy = 0; yy < d->iHeight; yy++) {
    int dy = d->y + yy;
    if (dy < 0 || dy >= aviThTH) continue;
    for (int xx = 0; xx < d->iWidth; xx++) {
      int dx = d->x + xx;
      if (dx >= 0 && dx < aviThTW) aviThTmp[dy * aviThTW + dx] = src[yy * d->iWidth + xx];
    }
  }
  return 1;
}

// stream-number dari ckid ('00dc' -> 0), -1 kalau bukan chunk data
static int aviCkSn(const uint8_t* q) {
  if (q[0] < '0' || q[0] > '9' || q[1] < '0' || q[1] > '9') return -1;
  return (q[0] - '0') * 10 + (q[1] - '0');
}

// cari chunk video utk thumbnail: ~10% ke dalam idx1, cadangan = chunk video pertama di movi
static bool aviThFindChunk(uint32_t* off, uint32_t* sz) {
  uint8_t h8[8];
  aviSeekTo(aviMoviEnd);
  if (aviRead(h8, 8) == 8 && aviIs(h8, "idx1")) {
    uint32_t ebase = aviMoviEnd + 8;
    if (ebase < aviFileSize) {
      uint32_t n = aviLE32(h8 + 4) / 16;
      uint32_t avail = (aviFileSize - ebase) / 16;
      if (n > avail) n = avail;
      uint8_t e[16], c[4];
      uint32_t base = 0; bool ok = false;
      for (uint32_t i = 0; i < n && i < 8 && !ok; i++) {          // offset relatif 'movi' atau absolut?
        aviSeekTo(ebase + i * 16);
        if (aviRead(e, 16) != 16) break;
        if (aviCkSn(e) < 0) continue;
        uint32_t o = aviLE32(e + 8);
        uint32_t cand[2] = { aviMoviTag + o, o };
        for (int k = 0; k < 2 && !ok; k++) {
          if (cand[k] + 4 > aviFileSize) continue;
          aviSeekTo(cand[k]);
          if (aviRead(c, 4) == 4 && memcmp(c, e, 4) == 0) { base = (k == 0) ? aviMoviTag : 0; ok = true; }
        }
      }
      if (ok) {
        uint8_t eb[16 * 32];
        uint32_t i = n / 10, scanned = 0;
        while (i < n && scanned < 640) {
          uint32_t cnt = n - i; if (cnt > 32) cnt = 32;
          aviSeekTo(ebase + i * 16);
          if (aviRead(eb, cnt * 16) != (int)(cnt * 16)) break;
          for (uint32_t j = 0; j < cnt; j++) {
            const uint8_t* q = eb + j * 16;
            if (aviCkSn(q) == aviVidStream && q[2] == 'd' && aviLE32(q + 12) > 0) {
              *off = base + aviLE32(q + 8); *sz = aviLE32(q + 12);
              return true;
            }
          }
          i += cnt; scanned += cnt;
        }
      }
    }
  }
  uint32_t p = aviMoviFirst;                                      // cadangan: chunk video pertama
  for (int i = 0; i < 64 && p + 8 <= aviMoviEnd; i++) {
    aviSeekTo(p);
    if (aviRead(h8, 8) != 8) break;
    uint32_t cs = aviLE32(h8 + 4);
    if (aviCkSn(h8) == aviVidStream && h8[2] == 'd' && cs > 0) { *off = p; *sz = cs; return true; }
    p += 8 + cs + (cs & 1);
  }
  return false;
}

// return 1 = out (64x48 RGB565) terisi, 0 = gagal. durMs = durasi video (0 = tdk diketahui)
int aviThumbGet(const String& filename, uint32_t size, uint16_t* out, uint32_t* durMs) {
  if (!sdReady || !out) return 0;
  if (durMs) *durMs = 0;
  char cp[40];
  snprintf(cp, sizeof(cp), "/.thumbs/%08lx.th", (unsigned long)aviMakeKey(filename, size));

  // 1. cache di SD
  {
    File cf = SD_MMC.open(cp, FILE_READ);
    if (cf && !cf.isDirectory() && cf.size() == 12 + AVI_TH_BYTES) {
      uint8_t hd[12];
      if (cf.read(hd, 12) == 12 && memcmp(hd, "NTH2", 4) == 0 &&
          cf.read((uint8_t*)out, AVI_TH_BYTES) == AVI_TH_BYTES) {
        if (durMs) *durMs = aviLE32(hd + 4);
        cf.close();
        return 1;
      }
    }
    if (cf) cf.close();
  }

  // 2. ambil 1 frame JPEG dari file video
  String lower = filename; lower.toLowerCase();
  bool isAvi = lower.endsWith(".avi");
  if (!isAvi && !lower.endsWith(".mjpeg")) return 0;   // VIDTH_LFX_V1: mp4/mkv/mov hanya dari cache wpprep
  File vf = SD_MMC.open(String("/") + filename, FILE_READ);
  if (!vf || vf.isDirectory()) { if (vf) vf.close(); return 0; }
  uint8_t* jbuf = nullptr; uint32_t jlen = 0, dur = 0;
  if (isAvi) {
    aviFile = vf;                                  // state global dipakai bergantian dgn pemutar (tdk pernah bersamaan)
    aviFileSize = (uint32_t)vf.size();
    if (aviParseFile() == nullptr) {
      dur = (uint32_t)(((uint64_t)aviTotalFrames * aviUsPerFrame) / 1000ULL);
      uint32_t off = 0, csz = 0;
      if (aviThFindChunk(&off, &csz) && csz <= 262144) {
        jbuf = (uint8_t*)heap_caps_malloc(csz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (jbuf) {
          aviSeekTo(off + 8);
          if (aviRead(jbuf, csz) == (int)csz) jlen = csz;
          else { heap_caps_free(jbuf); jbuf = nullptr; }
        }
      }
    }
    aviFile.close();
  } else {                                         // .mjpeg mentah: frame pertama = awal file
    uint32_t fsz = (uint32_t)vf.size();
    uint32_t n = fsz < 131072 ? fsz : 131072;
    jbuf = (uint8_t*)heap_caps_malloc(n ? n : 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (jbuf && n > 0 && vf.read(jbuf, n) == (int)n) jlen = n;
    else if (jbuf) { heap_caps_free(jbuf); jbuf = nullptr; }
    vf.close();
  }
  if (!jbuf || jlen == 0) { if (jbuf) heap_caps_free(jbuf); return 0; }

  // 3. decode skala kecil -> perkecil ke 64x48
  void* jm = heap_caps_malloc(sizeof(JPEGDEC), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!jm) { heap_caps_free(jbuf); return 0; }
  JPEGDEC* jd = new (jm) JPEGDEC();
  int ok = 0;
  if (jd->openRAM(jbuf, (int)jlen, aviThDraw)) {
    jd->setPixelType(RGB565_BIG_ENDIAN);                 // format swap565, sama spt bagian lain
    int iw = jd->getWidth(), ih = jd->getHeight();
    int opt = 0, sh = 0;
    if (iw > 80 || ih > 60) {
      if      ((iw >> 1) <= 80 && (ih >> 1) <= 60) { opt = JPEG_SCALE_HALF;    sh = 1; }
      else if ((iw >> 2) <= 80 && (ih >> 2) <= 60) { opt = JPEG_SCALE_QUARTER; sh = 2; }
      else                                         { opt = JPEG_SCALE_EIGHTH;  sh = 3; }
    }
    aviThTW = iw >> sh; aviThTH = ih >> sh;
    if (aviThTW >= 1 && aviThTH >= 1 && aviThTW <= 160 && aviThTH <= 160) {
      aviThTmp = (uint16_t*)heap_caps_malloc((size_t)aviThTW * aviThTH * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (aviThTmp) {
        memset(aviThTmp, 0, (size_t)aviThTW * aviThTH * 2);
        if (jd->decode(0, 0, opt)) {
          // perkecil (nearest) dgn menjaga rasio, sisanya hitam
          memset(out, 0, AVI_TH_BYTES);
          int dw = AVI_TH_W, dh = (int)((int64_t)AVI_TH_W * aviThTH / aviThTW);
          if (dh > AVI_TH_H) { dh = AVI_TH_H; dw = (int)((int64_t)AVI_TH_H * aviThTW / aviThTH); }
          if (dw < 1) dw = 1;
          if (dh < 1) dh = 1;
          int ox = (AVI_TH_W - dw) / 2, oy = (AVI_TH_H - dh) / 2;
          for (int y = 0; y < dh; y++) {
            int sy = y * aviThTH / dh;
            for (int x = 0; x < dw; x++) {
              int sx = x * aviThTW / dw;
              out[(oy + y) * AVI_TH_W + ox + x] = aviThTmp[sy * aviThTW + sx];
            }
          }
          ok = 1;
        }
        heap_caps_free(aviThTmp); aviThTmp = nullptr;
      }
    }
    jd->close();
  }
  jd->~JPEGDEC();
  heap_caps_free(jm);
  heap_caps_free(jbuf);
  if (!ok) return 0;

  // 4. simpan cache (gagal nulis tdk masalah)
  SD_MMC.mkdir("/.thumbs");
  File wf = SD_MMC.open(cp, FILE_WRITE);
  if (wf) {
    uint8_t hd[12] = { 'N', 'T', 'H', '2', (uint8_t)dur, (uint8_t)(dur >> 8), (uint8_t)(dur >> 16), (uint8_t)(dur >> 24),
                       AVI_TH_W, 0, AVI_TH_H, 0 };
    wf.write(hd, 12);
    wf.write((const uint8_t*)out, AVI_TH_BYTES);
    wf.close();
  }
  if (durMs) *durMs = dur;
  return 1;
}

// =====================================================================
//  PEMUTAR (blocking, pola sama dgn mjpegPlayFile)
//   Ketuk            = panel kontrol (pause, bar progres, -10/+10, cerah, volume)
//   Usap kiri/kanan  = -/+10 dtk
//   Usap atas/bawah  = cerah (separuh kiri) / volume (separuh kanan)
//   Tahan            = berhenti | Usap tepi bawah ke atas = Home
// =====================================================================
void aviPlayFile(const String& filename) {
  if (!sdReady) { showToast(RPTR("SD Card tdk siap")); return; }
  String fullPath = String("/") + filename;      // sama spt mjpeg: nama relatif dari root SD
  aviFile = SD_MMC.open(fullPath, FILE_READ);
  if (!aviFile || aviFile.isDirectory()) {
    if (aviFile) aviFile.close();
    showToast(RPTR("Gagal membuka file AVI"));
    return;
  }
  aviFileSize = (uint32_t)aviFile.size();

  const char* perr = aviParseFile();
  if (perr) { aviFile.close(); showToast(perr); return; }
  if (!aviAllocAll()) {
    aviFreeAll(); aviFile.close();
    showToast(RPTR("RAM tidak cukup utk AVI"));
    return;
  }
  aviKey = aviMakeKey(filename, aviFileSize);
  Serial.printf("[AVI] '%s' video %lux%lu | %lu us/frame | %lu frame | audio fmt 0x%04X %luHz | rotasi %d\n",
                filename.c_str(), (unsigned long)aviW, (unsigned long)aviH, (unsigned long)aviUsPerFrame,
                (unsigned long)aviTotalFrames, (unsigned)aviAudFmt, (unsigned long)aviAudRate, aviW >= aviH ? 1 : 0);

  // judul tampilan = nama file tanpa folder & ekstensi
  {
    String base = filename;
    int sl = base.lastIndexOf('/');
    if (sl >= 0) base = base.substring(sl + 1);
    int dt = base.lastIndexOf('.');
    if (dt > 0) base = base.substring(0, dt);
    snprintf(aviTitle, sizeof(aviTitle), "%s", base.c_str());
    if (strlen(aviTitle) > 30) { aviTitle[28] = '.'; aviTitle[29] = '.'; aviTitle[30] = 0; }
  }

  // Rotasi mengikuti bentuk video (lebar>=tinggi -> landscape), dikembalikan setelah selesai.
  int prevRotation = display.getRotation();
  display.setRotation(aviW >= aviH ? 1 : 0);
  aviScaleReady = false;
  aviZoomPrefLoad();
  aviZoomSetup();                                 // video lebih kecil dari layar -> diperbesar (rasio tetap)
  aviShown = aviDropped = aviBigSkipped = 0;
  aviFrameNo = 0; aviVqHead = 0; aviVqCount = 0;
  aviPausedAccum = 0;
  aviOsdOn = false; aviOsdBar = -1; aviOsdDirty = false;
  aviOsdKind = 0; aviLocked = false; aviReqLock = false; aviSeekDir = 1; aviDimOn = false;   // VID_MEWAH_V1
  aviSpdIdx = 2; aviSpd100 = 100;
  aviBarDirty = true; aviBarFw = -1; aviBarShow = true; aviBarUntil = millis() + AVI_BAR_HIDE_MS + 2000;
  aviOsdSprOk = false;
  aviOsdSpr.setColorDepth(16);
  aviOsdSpr.setPsram(true);        // VID_MEWAH_V1: OSD pil 188x42 -> PSRAM dulu (hemat RAM internal)
  if (aviOsdSpr.createSprite(AVI_OSD_W, AVI_OSD_H)) aviOsdSprOk = true;
  else { aviOsdSpr.setPsram(false); if (aviOsdSpr.createSprite(AVI_OSD_W, AVI_OSD_H)) aviOsdSprOk = true; }
  aviOsdX = (display.width() - AVI_OSD_W) / 2; if (aviOsdX < 0) aviOsdX = 0;
  aviVolCur = musExtGetVol(); aviVolPend = -1; aviVolMs = 0;

  // ---- indeks seek + tanya resume ----
  aviSplash("Membuka video...", false);
  aviBuildIndex();

  uint32_t startMs = 0;
  if (aviCkN > 0) {
    uint32_t saved = aviResumeGet();
    uint32_t dur = aviDurMs();
    if (saved >= AVI_RESUME_MIN_MS && saved + AVI_RESUME_TAIL_MS <= dur) {
      aviBackdrop(saved);                         // VID_MEWAH_V1: frame di titik lanjut jadi latar dialog
      if (aviAskResume(saved)) startMs = saved;
    }
  }
  aviBackdrop(startMs);                           // latar layar loading = frame awal yg akan diputar
  aviSetPos(startMs);
  aviSplash(RPTR("Memuat..."), true);

  // ---- audio -> TWS ----
  const char* audMsg = nullptr;
  aviAudioOn = false;
  if (aviAudStream >= 0) {
    if (aviAudFmt != 0x0055) {
      audMsg = RPTR("Audio bukan MP3: tanpa suara");
    } else {
      aviSplashStatus(RPTR("Menyambung audio ke TWS..."));
      musExtFastLink(true);
      int rc = musExtBegin();
      if (rc == 0) aviAudioOn = true;
      else if (rc == 1) audMsg = RPTR("Bluetooth mati: tanpa suara");
      else if (rc == 2) audMsg = RPTR("Modul BT tdk terdeteksi");
      else if (rc == 3) audMsg = RPTR("TWS belum terhubung");
      else              audMsg = RPTR("RAM audio kurang");
    }
  }
  if (audMsg) aviSplashStatus(audMsg);

  // ---- isi antrean dulu, tunggu jam audio CAM hidup ----
  const char* syncMsg = aviPrefillSync();
  if (syncMsg) audMsg = syncMsg;
  if (audMsg) showToast(audMsg);
  if (aviCkN <= 0) showToast(RPTR("Tanpa indeks: seek/resume mati"));
  aviLoaderEnd(true);   // AVI_LOADER_V1: cincin memudar, sprite dibebaskan
  aviDimOn = false;
  display.fillScreen(TFT_BLACK);
  aviT0 = aviWallT0For(aviWallOriginMs);
  aviCurMs = aviWallOriginMs;
  if (startMs) aviOsdSet(">>", startMs);

  const int W = display.width(), H = display.height();
  bool stopReq = false, goHome = false;
  aviFinSig = false;
  unsigned long lastTouchChk = 0;
  unsigned long lastSave = millis();
  unsigned long playT0 = millis();

  // state sentuhan (non-blocking, supaya video tetap jalan saat usap cerah/volume)
  // tsMode: 0 belum jelas | 1 usap horizontal (seek saat lepas) | 2 cerah | 3 volume | 4 Home | 5 tahan = stop
  bool tsAct = false; int tsMode = 0, tsX0 = 0, tsY0 = 0, tsDx = 0, tsBase = 0;
  unsigned long tsT0 = 0;
  bool tapPend = false; int tapPendZone = 0, chainZone = 0;      // VID_MEWAH_V1: ketuk 2x tepi
  unsigned long tapPendAt = 0, chainUntil = 0;

  while (!stopReq) {
    // 1. demux selama <=6 ms (sisa waktu buat decode)
    unsigned long tb = millis();
    while (millis() - tb < 6) { if (aviPump() <= 0) break; }

    if (aviEof && aviAudioClk && !aviFinSig) { musExtFinishStream(); aviFinSig = true; }

    // 2. jam: audio putus / habis lebih dulu -> lanjut dgn jam dinding dari posisi terakhir
    if (aviAudioClk && !musExtActive()) {
      aviAudioClk = false;
      aviT0 = aviWallT0For(aviCurMs); aviPausedAccum = 0;
      if (!aviFinSig) showToast(RPTR("Audio putus"));
    }
    uint32_t vt = aviNowMs();
    aviCurMs = vt;
    uint32_t target = (uint32_t)(((uint64_t)vt * 1000ULL) / (aviUsPerFrame ? aviUsPerFrame : 66667));

    // 3. pilih frame: lewati yg sudah basi, tampilkan yg jatuh tempo
    while (aviVqCount >= 2 && aviVqIdx[(aviVqHead + 1) % aviSlotN] <= target) {
      aviVqHead = (aviVqHead + 1) % aviSlotN; aviVqCount--; aviDropped++;
    }
    if (aviVqCount >= 1 && aviVqIdx[aviVqHead] <= target) {
      int sl = aviVqHead;
      if (aviVqSize[sl] > 0) {
        if (aviBarShow) display.setClipRect(0, 0, W, H - 3);   // video tdk menimpa garis progres
        if (aviShowFrame(aviVq + (size_t)sl * aviSlotSize, aviVqSize[sl])) aviShown++;
        else aviDropped++;
        if (aviBarShow) display.clearClipRect();
        aviOsdTick();
      }
      aviVqHead = (aviVqHead + 1) % aviSlotN; aviVqCount--;
    } else if (aviEof && aviVqCount == 0) {
      break;                                       // video habis
    } else {
      delay(1);
    }

    // 4. sentuhan  (VID_MEWAH_V1: ketuk 2x tepi = +/-10 dtk beruntun, kunci layar)
    if (tapPend && !tsAct && millis() - tapPendAt > 290) {            // ketukan tunggal di tepi & tak ada ketukan ke-2 -> panel
      tapPend = false;
      aviRunPanel(aviNowMs());
      if (aviReqStop) { stopReq = true; goHome = aviReqHome; }
      if (aviReqLock && !stopReq) { aviReqLock = false; aviLocked = true; aviOsdKind = 5; aviOsdSetTxt(RPTR("Terkunci"), -1); }
      lastSave = millis();
      lastTouchChk = millis();
    }
    if (!stopReq && (tsAct || millis() - lastTouchChk >= 40)) {
      lastTouchChk = millis();
      lgfx::touch_point_t tp;
      bool touching = getInputPoint(tp);
      if (aviLocked) {
        if (touching) {                               // tahan 0,9 dtk utk membuka kunci
          if (!tsAct) { tsAct = true; tsMode = 0; tsT0 = millis(); }
          unsigned long held = millis() - tsT0;
          int pc = (int)(held * 100UL / 900UL); if (pc > 100) pc = 100;
          aviOsdKind = 5; aviOsdSetTxt(RPTR("Tahan buka"), pc);
          if (held >= 900) {
            aviLocked = false; tsAct = false;
            while (getInputPoint(tp)) delay(10);
            aviOsdKind = 6; aviOsdSetTxt(RPTR("Terbuka"), -1);
          }
        } else if (tsAct) {
          tsAct = false;
        }
      } else if (touching) {
        if (!tsAct) {
          tsAct = true; tsMode = 0; tsX0 = (int)tp.x; tsY0 = (int)tp.y; tsT0 = millis(); tsDx = 0;
          aviBarWake();
        } else {
          int dx = (int)tp.x - tsX0, dy = (int)tp.y - tsY0;
          int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
          tsDx = dx;
          if (tsMode == 0) {
            bool nearBottom = tsY0 > H - 40;
            if (nearBottom && -dy > 28)               tsMode = 4;
            else if (adx > 40 && adx > ady * 2)       tsMode = 1;
            else if (ady > 16 && ady > adx * 2) {
              tsMode = (tsX0 < W / 2) ? 2 : 3;
              tsBase = (tsMode == 2) ? brightness : aviVolCur;
              tsY0 = (int)tp.y;                       // titik awal geser = di sini (tdk loncat)
            }
            else if (adx < 12 && ady < 12 && millis() - tsT0 >= 600) tsMode = 5;
          }
          if (tsMode == 2 || tsMode == 3) {
            int span = H * 55 / 100;
            int dv = tsY0 - (int)tp.y;                // geser ke atas = naik
            char b[20];
            if (tsMode == 2) {
              aviSetBri(tsBase + dv * 245 / span);
              snprintf(b, sizeof(b), "%d%%", aviBriPct());
              aviOsdKind = 1; aviOsdSetTxt(b, aviBriPct());
            } else {
              aviVolApply(tsBase + dv * 127 / span, false);
              snprintf(b, sizeof(b), "%d%%", aviVolPct());
              aviOsdKind = 2; aviOsdSetTxt(b, aviVolPct());
            }
          }
          if (tsMode == 4) { stopReq = true; goHome = true; }
          if (tsMode == 5) { stopReq = true; }
        }
      } else if (tsAct) {                             // jari lepas
        tsAct = false;
        if (tsMode == 3) aviVolFlush();
        if (tsMode == 0) {                            // ketuk
          int zone = (tsX0 < W * 38 / 100) ? 1 : ((tsX0 > W * 62 / 100) ? 2 : 0);   // 1 = kiri, 2 = kanan, 0 = tengah
          unsigned long nowT = millis();
          bool chain = (chainUntil != 0 && (long)(chainUntil - nowT) > 0 && zone == chainZone);
          bool dbl = (tapPend && nowT - tapPendAt <= 290 && zone != 0 && zone == tapPendZone);
          if (zone != 0 && aviCkN > 0 && (chain || dbl)) {      // ketuk 2x (dan ketukan beruntun) = loncat 10 dtk
            tapPend = false; chainZone = zone; chainUntil = nowT + 550;
            aviSeekDir = (zone == 2) ? 1 : -1;
            uint32_t cur = aviNowMs();
            uint32_t to = (zone == 2) ? cur + AVI_SEEK_STEP_MS : (cur > AVI_SEEK_STEP_MS ? cur - AVI_SEEK_STEP_MS : 0);
            aviDoSeek(to, true);
            lastSave = millis();
          } else if (zone != 0 && aviCkN > 0) {                 // mungkin awal ketukan ganda: tunggu dulu
            tapPend = true; tapPendAt = nowT; tapPendZone = zone;
          } else {                                              // tengah / tanpa indeks -> panel langsung
            tapPend = false;
            aviRunPanel(vt);
            if (aviReqStop) { stopReq = true; goHome = aviReqHome; }
            if (aviReqLock && !stopReq) { aviReqLock = false; aviLocked = true; aviOsdKind = 5; aviOsdSetTxt(RPTR("Terkunci"), -1); }
            lastSave = millis();
          }
          lastTouchChk = millis();
        } else if (tsMode == 1) {                     // usap kanan/kiri -> loncat +/-10 dtk
          tapPend = false;
          if (aviCkN > 0) {
            aviSeekDir = (tsDx > 0) ? 1 : -1;
            uint32_t to = (tsDx > 0) ? vt + AVI_SEEK_STEP_MS : (vt > AVI_SEEK_STEP_MS ? vt - AVI_SEEK_STEP_MS : 0);
            aviDoSeek(to, true);
            lastSave = millis();
          }
          lastTouchChk = millis();
        } else {
          tapPend = false;
        }
      }
    }

    // 5. simpan posisi berkala (tiap 30 dtk)
    if (aviCkN > 0 && millis() - lastSave >= AVI_RESUME_SAVE_MS) {
      lastSave = millis();
      aviResumeStore(aviCurMs);
    }

    if (wifiConnected && webServerRunning) webServer.handleClient();
    yield();
  }

  aviVolFlush();
  {                                                // jangan sampai sisa sentuhan 'bocor' ke layar berikutnya
    lgfx::touch_point_t tp;
    unsigned long tr = millis();
    while (getInputPoint(tp) && millis() - tr < 1500) delay(10);
  }

  // ---- video habis: tunggu sisa audio yg masih tertahan di buffer CAM ----
  bool finished = !stopReq;                        // tamat sendiri (bukan dihentikan)
  if (!stopReq && aviAudioClk) {
    if (!aviFinSig) musExtFinishStream();
    unsigned long te = millis();
    while (!stopReq && musExtActive() && !musExtEnded() && millis() - te < 12000) {
      lgfx::touch_point_t tp;
      if (getInputPoint(tp)) {
        int g = aviTouchGesture((int)tp.x, (int)tp.y);
        if (g == 2) { stopReq = true; goHome = true; }
        else        { stopReq = true; }
      }
      if (wifiConnected && webServerRunning) webServer.handleClient();
      delay(20);
    }
  }

  // simpan posisi terakhir (tamat -> hapus entri, jadi tontonan berikutnya mulai dari awal)
  aviResumeStore(finished ? 0 : aviCurMs);

  if (aviAudioOn || aviAudioClk) musExtEnd();     // idempotent; juga membersihkan buffer CAM kalau berhenti dini
  musExtFastLink(false);                          // link ke CAM balik ke baud dasar (urutan dgn musExtEnd terjaga di antrean musTask)
  aviAudioOn = false; aviAudioClk = false;
  aviFile.close();
  aviFreeAll();
  aviDimOn = false; aviLocked = false; aviCardFree();     // VID_MEWAH_V1
  if (aviOsdSprOk) { aviOsdSpr.deleteSprite(); aviOsdSprOk = false; }
  display.setRotation(prevRotation);

  unsigned long used = millis() - playT0 - aviPausedAccum;
  Serial.printf("[AVI] Selesai '%s' | tampil=%lu lewat=%lu kebesaran=%lu | waktu=%lums | fps=%.1f\n",
                filename.c_str(), (unsigned long)aviShown, (unsigned long)aviDropped,
                (unsigned long)aviBigSkipped, used, used ? (1000.0f * aviShown / used) : 0.0f);

  if (goHome) navGoHome();
  else        needRedrawNow();
  if (aviBigSkipped > 0) showToast(RPTR("Frame kebesaran: turunkan -q:v"));   // setelah redraw supaya toast kelihatan
}
