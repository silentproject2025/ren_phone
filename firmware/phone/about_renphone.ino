// =====================================================================
// about_renphone.ino -- app ABOUT PHONE (SCR_ABOUT) untuk Accretion Phone / NyxOS
// =====================================================================
// Isi halaman (semua ikut ter-scroll, kecuali judul & tombol Kembali):
//   * Kartu identitas : logo / foto pemilik, "Accretion Phone", NyxOS + versi, papan
//   * Ringkasan cepat : 3 petak -- baterai, RAM bebas, suhu chip
//   * Info per bagian : Perangkat, Perangkat Lunak, Prosesor, Memori, Daya,
//                       Jaringan, Sistem. Pemakaian RAM / PSRAM / SD / firmware /
//                       baterai ditampilkan sebagai bar (oranye >= 75%, merah >= 90%).
//   * Nilai panjang tidak dipotong: kalau tidak muat satu baris, nilainya turun
//     ke baris kedua (maks 2 baris).
//   * Scroll dengan drag jari + momentum (meluncur), ketuk judul = lompat ke atas,
//     tombol Kembali seperti app lain.
//
// ATURAN PROYEK YANG DIIKUTI (lihat komentar panjang di phone.ino):
//   - TIDAK ada String yang dibuat tiap frame (RAM internal cuma ~162KB dan
//     gampang terfragmentasi). Semua teks dibangun SEKALI per detik ke buffer
//     char statis lewat aboutRefresh(), drawAbout() hanya membaca buffer itu.
//   - Semua fungsi hanya menerima tipe primitif / LGFX_Sprite&, supaya
//     tidak kena bug prototype otomatis arduino-cli (kasus MazeGhost dkk).
//     Karena itu tipe baris memakai #define angka, bukan enum.
//   - Layout dihitung dari SCR_W/SCR_H, jadi jalan di landscape & portrait.
//   - Panel digambar dengan warna rata (bukan kaca blur) supaya barisnya sama
//     dari frame ke frame -- cocok dengan hardware scroll (lihat hwscroll).
//   - Tidak ada alokasi heap sama sekali di app ini.
//
// DIPASANG ke phone.ino lewat apply_about_patch.py:
//   enum Screen      <- SCR_ABOUT
//   apps[] + warna   <- { "About Phone", 'i', ... }
//   drawAppIcon()    <- case 'i'
//   loop()           <- aboutLoopPoll()  (refresh tiap 1 detik + momentum scroll)
// =====================================================================

// ---- identitas (ubah di sini kalau ganti nama / versi) ----
#define ABOUT_DEVICE_NAME  "Accretion Phone"
#define ABOUT_OS_NAME      "NyxOS"
#define ABOUT_FW_VERSION   "v119"      // samakan dengan nomor versi terakhir di komentar phone.ino
// Nama papan TIDAK ditulis di sini: diambil dari profil build (RP_BOARD_NAME di display_conf.h),
// jadi build ILI9341 = "Accretion v1", ST7796 = "Accretion v2", Aether = "Aether Board".

#define ABOUT_MAX_ROWS     52   // NYXSCORE_V1: dulu 44; +7 baris hasil Nyx Score
#define ABOUT_KEY_LEN      22
#define ABOUT_VAL_LEN      44

// tipe baris (sengaja #define, bukan enum -- lihat catatan prototype di atas)
#define AB_KV     0      // kunci kiri, nilai kanan
#define AB_HEAD   1      // judul bagian
#define AB_BAR    2      // kunci + nilai + bar pemakaian (makin penuh makin gawat)
#define AB_LEVEL  3      // kunci + nilai + bar level (makin kosong makin gawat), mis. baterai

struct AboutRow { uint8_t t; uint8_t pct; uint8_t ln; char k[ABOUT_KEY_LEN]; char v[ABOUT_VAL_LEN]; };

static AboutRow aboutRows[ABOUT_MAX_ROWS] EXT_RAM_BSS_ATTR;
static int      aboutRowN       = 0;
EXT_RAM_BSS_ATTR static char     aboutTileV[3][8];         // nilai 3 petak ringkasan (diisi aboutRefresh)
static uint16_t aboutTileC[3];            // warna nilai petak
static int      aboutContentH   = 0;      // tinggi seluruh konten yang bisa di-scroll (px)
static float    aboutScroll     = 0;      // px, 0 = paling atas
static int      aboutMaxScroll  = 0;
static int      aboutLastY      = 0;
static bool     aboutDragging   = false;
static float    aboutVel        = 0;      // px per ms, dipakai momentum setelah jari diangkat
static bool     aboutGlide      = false;
static unsigned long aboutLastMs  = 0;    // waktu event drag terakhir
static unsigned long aboutGlideT  = 0;    // waktu langkah momentum terakhir
static unsigned long aboutLastPoll = 0;

// ---------------------------------------------------------------------
// geometri (dipakai bareng drawAbout(), aboutTouch() & aboutRefresh())
// ---------------------------------------------------------------------
#define ABOUT_TITLE_Y   26                  // y judul "About Phone" (tetap di tempat)
#define ABOUT_HERO_H    72                  // kartu identitas
#define ABOUT_TILE_GAP  6
#define ABOUT_TILE_H    42                  // petak ringkasan
#define ABOUT_HEAD_H    26                  // judul bagian (sudah termasuk jarak atas)
#define ABOUT_KV_H      22
#define ABOUT_BAR_H     32
#define ABOUT_PAD       10                  // jarak isi panel dari tepinya
#define ABOUT_C_WARN    0xFCA0              // oranye (peringatan sedang)
#define NSC_CARD_H      92                  // NYXSCORE_V1: tinggi kartu Nyx Score (samakan dgn NSC_CARD_H_INT)

static int aboutViewTop()    { return ABOUT_TITLE_Y + 18; }
static int aboutViewBottom() { return SCR_H - BACK_H - 3 - 6; }                     // di atas tombol Kembali
static int aboutInnerW()     { return SCR_W - 16 - 2 * ABOUT_PAD; }                 // lebar isi panel
static int aboutRowsStart()  { return ABOUT_HERO_H + ABOUT_TILE_GAP + ABOUT_TILE_H + ABOUT_TILE_GAP + NSC_CARD_H + 2; }   // y relatif baris pertama (NYXSCORE_V1: + kartu skor)

// tinggi satu baris. Baris KV yang nilainya tidak muat sejajar kuncinya turun jadi 2 baris teks.
static int aboutRowH(int i) {
  const AboutRow& r = aboutRows[i];
  if (r.t == AB_HEAD) return ABOUT_HEAD_H;
  if (r.t == AB_BAR || r.t == AB_LEVEL) return ABOUT_BAR_H;
  return ABOUT_KV_H + (int)r.ln * 11;
}

// ---------------------------------------------------------------------
// util kecil
// ---------------------------------------------------------------------
static void aboutPush(int t, const char* k, const char* v, int pct) {
  if (aboutRowN >= ABOUT_MAX_ROWS) return;
  AboutRow& r = aboutRows[aboutRowN];
  r.t = (uint8_t)t;
  if (pct < 0) pct = 0; if (pct > 100) pct = 100;
  r.pct = (uint8_t)pct;
  strncpy(r.k, RPTR(k), ABOUT_KEY_LEN - 1);
  r.k[ABOUT_KEY_LEN - 1] = 0;
  strncpy(r.v, v, ABOUT_VAL_LEN - 1);
  r.v[ABOUT_VAL_LEN - 1] = 0;
  r.ln = 0;
  if (t == AB_KV) {                         // font bawaan 6 px per huruf
    int need = ((int)strlen(r.k) + (int)strlen(r.v) + 2) * 6;
    if (need > aboutInnerW()) {
      int cpl = aboutInnerW() / 6; if (cpl < 8) cpl = 8;
      int vl = (int)strlen(r.v);
      r.ln = (vl > cpl) ? 2 : 1;
      if (vl > 2 * cpl) {                   // lebih dari 2 baris: potong, akhiri ".."
        r.v[2 * cpl - 2] = '.'; r.v[2 * cpl - 1] = '.'; r.v[2 * cpl] = 0;
      }
    }
  }
  aboutRowN++;
}

// dipakai juga oleh nyxAboutRows() (nyxextras_renphone.ino)
static void aboutAdd(const char* k, const char* v) { aboutPush(AB_KV, k, v, 0); }
static void aboutHead(const char* k)               { aboutPush(AB_HEAD, k, "", 0); }
static int            aboutVerIdx = -1;            // DEVPINS_V2: indeks baris "Versi firmware" (penanda bagian pemicu Opsi Developer)
static int            aboutVerY   = 0, aboutVerH = 0;   // posisi layar baris itu pada gambar terakhir (0 = tidak terlihat)
static void aboutBar(const char* k, const char* v, int pct)   { aboutPush(AB_BAR, k, v, pct); }
static void aboutLevel(const char* k, const char* v, int pct) { aboutPush(AB_LEVEL, k, v, pct); }

static void aboutFmtBytes(char* out, size_t n, uint64_t b) {
  if (b >= (1ULL << 30))      snprintf(out, n, "%.2f GB", (double)b / (1024.0 * 1024.0 * 1024.0));
  else if (b >= (1ULL << 20)) snprintf(out, n, "%.1f MB", (double)b / (1024.0 * 1024.0));
  else                        snprintf(out, n, "%u KB", (unsigned)(b / 1024ULL));
}

static void aboutFmtUptime(char* out, size_t n, unsigned long ms) {
  unsigned long s = ms / 1000UL;
  unsigned long d = s / 86400UL; s %= 86400UL;
  unsigned long h = s / 3600UL;  s %= 3600UL;
  unsigned long m = s / 60UL;    s %= 60UL;
  if (d > 0) snprintf(out, n, "%lu hr %lu j %lu m", d, h, m);
  else if (h > 0) snprintf(out, n, "%lu j %lu m %lu d", h, m, s);
  else snprintf(out, n, "%lu m %lu d", m, s);
}

// "terpakai / total (xx%)" + persen terpakai, dipakai RAM / PSRAM / SD / firmware
static int aboutUsage(char* out, size_t n, uint64_t used, uint64_t total) {
  char u[16], t[16];
  if (total == 0) { out[0] = 0; return 0; }
  if (used > total) used = total;
  int pct = (int)((used * 100ULL + total / 2ULL) / total);
  aboutFmtBytes(u, sizeof(u), used);
  aboutFmtBytes(t, sizeof(t), total);
  snprintf(out, n, "%s / %s (%d%%)", u, t, pct);
  return pct;
}

// CREATOR_BADGE_V1: lencana kreator -- hanya board yang tag-nya cocok dgn RP_CREATOR_TAG (creator_conf.h).
#include <mbedtls/sha256.h>
#include "creator_conf.h"
const char* devRegId();
static int creatorState = -1;                 // -1 belum dihitung, 0 bukan, 1 ya
static bool creatorTagIsMe() {                // CREATOR_ABOUT_NET_V1: cek tag lokal (cadangan)
  if (creatorState >= 0) return creatorState == 1;
  creatorState = 0;
  uint8_t in[17 + 16], out[32];
  memcpy(in, "ren_phone_creator", 17);
  memcpy(in + 17, devRegId(), 16);
  mbedtls_sha256(in, sizeof(in), out, 0);
  char tag[17];
  for (int i = 0; i < 8; i++) sprintf(tag + i * 2, "%02x", out[i]);
  const char* want = RP_CREATOR_TAG;
  if (!*want) { Serial.printf("[creator] tag perangkat ini: %s\n", tag); return false; }   // salin ke RP_CREATOR_TAG
  if (strlen(want) == 16) {
    int diff = 0;
    for (int i = 0; i < 16; i++) { char a = want[i]; if (a >= 'A' && a <= 'F') a = (char)(a + 32); diff |= (a ^ tag[i]); }
    if (diff == 0) creatorState = 1;
  }
  return creatorState == 1;
}

// CREATOR_ABOUT_NET_V1: kreator = username publik terisi + sudah sinkron ke server + ada di daftar kreator server.
// Murah (<= 8 perbandingan), jadi aman dipanggil tiap refresh / gambar. Tag lokal hanya cadangan.
const char* devRegName();
bool devRegNameSynced();
bool creatorNameIs(const char* nm);
static bool creatorIsMe() {
  const char* u = devRegName();
  if (u && u[0] && devRegNameSynced() && creatorNameIs(u)) return true;
  return creatorTagIsMe();
}

// Bangun ulang seluruh baris info. Dipanggil saat app dibuka & tiap ~1 detik.
// =====================================================================
// NYX SCORE (NYXSCORE_V1): benchmark singkat ~1,5 dtk, dijalankan dengan mengetuk kartu
// "Nyx Score" di About Phone. 5 uji, masing-masing NSC_BUDGET_US:
//   CPU  = integer (xorshift + kali)        -> kilo-iterasi/dtk
//   FPU  = float (perkalian-tambah)         -> kilo-iterasi/dtk
//   RAM  = salin 4 KB di RAM internal       -> KB/dtk
//   PSRAM= salin 64 KB di PSRAM (lewat cache)-> KB/dtk
//   GFX  = bentuk UI (nyxAaRR + nyxAaCircle) -> bentuk/dtk
// Skor tiap uji = nilai mentah * 1000 / NSC_REF_*; total = rata-rata berbobot.
// NSC_REF_* di bawah adalah PERKIRAAN awal (belum dikalibrasi di perangkat): setelah
// run pertama, samakan supaya HP referensi = ~1000 poin. Angka mentah tampil di bagian
// "Nyx Score" About Phone dan di Serial ([NYX-SCORE]).
// Berjalan bertahap dari aboutLoopPoll() (1 uji per putaran, ada jeda 1 frame supaya
// progres tergambar), tanpa String, tanpa alokasi permanen: buffer uji dibuat sebentar
// lalu dibebaskan; RAM internal cuma 8 KB sesaat. Hasil disimpan di NVS "nyxscore".
// =====================================================================
#define NSC_PHASES      5
#if RP_SD_REMOTE
#define NLF_PHASES      6                    // LFX_SCORE_V1: Luckfox Score (Accretion v3), jalan sesudah 5 uji ESP32
#else
#define NLF_PHASES      0
#endif
#define NSC_ALL_PHASES  (NSC_PHASES + NLF_PHASES)
#define NSC_BUDGET_US   280000UL
#define NSC_VER         2
#define NSC_CARD_H_INT  92
#define NSC_REF_CPU     25600UL      // kilo-iterasi/dtk   (perkiraan S3 240 MHz)
#define NSC_REF_FPU     19300UL      // kilo-iterasi/dtk
#define NSC_REF_RAM     360000UL     // KB/dtk
#define NSC_REF_PSRAM   29800UL      // KB/dtk
#define NSC_REF_GFX     2160UL       // bentuk/dtk

static volatile uint32_t nscSink = 0;
static bool          nscRunning = false;
static uint8_t       nscPhase   = 0;
static unsigned long nscLastEnd = 0;
static bool          nscTapCand = false;
static int           nscDownY   = 0;
static bool          nscHave    = false;
static bool          nscNewBest = false;
static EXT_RAM_BSS_ATTR uint32_t      nscRaw[5];
static EXT_RAM_BSS_ATTR uint32_t      nscSc[5];
static uint32_t      nscTotal = 0, nscBest = 0;
static uint16_t      nscMHz = 0;

static uint32_t nscRefOf(int i) {
  switch (i) {
    case 0: return NSC_REF_CPU;
    case 1: return NSC_REF_FPU;
    case 2: return NSC_REF_RAM;
    case 3: return NSC_REF_PSRAM;
    default: return NSC_REF_GFX;
  }
}
static uint32_t nscScoreOf(uint32_t raw, uint32_t ref) {
  uint64_t v = (uint64_t)raw * 1000ULL / (uint64_t)ref;
  if (v > 9999ULL) v = 9999ULL;
  return (uint32_t)v;
}

static uint32_t nscTestCpu() {
  uint32_t x = 2463534242UL, a = 1, n = 0, t0 = micros(), el;
  do {
    for (int i = 0; i < 1000; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; a += x * 2654435761UL; }
    n += 1000; el = micros() - t0;
  } while (el < NSC_BUDGET_US);
  nscSink = a ^ x;
  return (uint32_t)(((uint64_t)n * 1000ULL) / el);
}

static uint32_t nscTestFpu() {
  float acc = 1.0f, y = 0.5f;
  uint32_t n = 0, t0 = micros(), el;
  do {
    for (int i = 0; i < 1000; i++) { acc = acc * 0.99999f + y; y = y * 0.99999f + 0.5f; }
    n += 1000; el = micros() - t0;
  } while (el < NSC_BUDGET_US);
  uint32_t bits; memcpy(&bits, &acc, sizeof bits);
  nscSink = bits;
  return (uint32_t)(((uint64_t)n * 1000ULL) / el);
}

static uint32_t nscTestRam() {
  const int SZ = 4096;
  uint8_t* a = (uint8_t*)heap_caps_malloc(SZ, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  uint8_t* b = (uint8_t*)heap_caps_malloc(SZ, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!a || !b) { if (a) heap_caps_free(a); if (b) heap_caps_free(b); return 0; }
  memset(a, 0x5A, SZ); memset(b, 0, SZ);
  uint32_t n = 0, t0 = micros(), el;
  do {
    for (int i = 0; i < 64; i++) { memcpy(b, a, SZ); a[i] ^= b[i + 1]; }
    n += 64; el = micros() - t0;
  } while (el < NSC_BUDGET_US);
  nscSink = (uint32_t)a[0] ^ (uint32_t)b[0];
  heap_caps_free(a); heap_caps_free(b);
  return (uint32_t)(((uint64_t)n * (uint64_t)(SZ / 1024) * 1000000ULL) / el);
}

static uint32_t nscTestPsram() {
  const uint32_t HALF = 65536;
  uint8_t* p = (uint8_t*)heap_caps_malloc(2 * HALF, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) return 0;
  memset(p, 0x3C, 2 * HALF);
  uint32_t n = 0, t0 = micros(), el;
  do {
    memcpy(p + HALF, p, HALF); p[n & 1023] ^= p[HALF + 7];
    n++; el = micros() - t0;
  } while (el < NSC_BUDGET_US);
  nscSink = p[0] ^ p[HALF];
  heap_caps_free(p);
  return (uint32_t)(((uint64_t)n * (uint64_t)(HALF / 1024) * 1000000ULL) / el);
}

static uint32_t nscTestGfx() {
  uint32_t r = 0x9E3779B9UL, n = 0, t0 = micros(), el;
  int W = SCR_W, H = SCR_H;
  if (W < 100) W = 100;
  if (H < 60) H = 60;
  canvas.setClipRect(0, 0, W, H);
  do {
    for (int i = 0; i < 8; i++) {
      r ^= r << 13; r ^= r >> 17; r ^= r << 5;
      int x = (int)(r % (uint32_t)(W - 90)), y = (int)((r >> 8) % (uint32_t)(H - 50));
      uint16_t c = (uint16_t)(r >> 16);
      if (i & 1) nyxAaCircle(canvas, x + 20, y + 20, 18, c);
      else       nyxAaRR(canvas, x, y, 80, 40, 10, c);
    }
    n += 8; el = micros() - t0;
  } while (el < NSC_BUDGET_US);
  canvas.clearClipRect();
  return (uint32_t)(((uint64_t)n * 1000000ULL) / el);
}

// ---- NVS: namespace "nyxscore", blob "r" = {ver,total,sc[5],raw[5],mhz}, uint "bestv2" ----
static void nscLoad() {
  nscHave = false;
  Preferences p;
  if (!p.begin("nyxscore", true)) return;
  uint32_t d[13]; memset(d, 0, sizeof d);
  size_t n = p.getBytes("r", d, sizeof d);
  nscBest = p.getUInt("bestv2", 0);
  p.end();
  if (n == sizeof d && d[0] == NSC_VER) {
    nscTotal = d[1];
    for (int i = 0; i < 5; i++) { nscSc[i] = d[2 + i]; nscRaw[i] = d[7 + i]; }
    nscMHz = (uint16_t)d[12];
    nscHave = true;
  }
}
static void nscSave() {
  uint32_t d[13];
  d[0] = NSC_VER; d[1] = nscTotal;
  for (int i = 0; i < 5; i++) { d[2 + i] = nscSc[i]; d[7 + i] = nscRaw[i]; }
  d[12] = nscMHz;
  Preferences p;
  if (!p.begin("nyxscore", false)) return;
  p.putBytes("r", d, sizeof d);
  p.putUInt("bestv2", nscBest);
  p.end();
}


// =====================================================================
// LFX_SCORE_V1 (Accretion v3): Luckfox Score. Jalan otomatis sesudah 5 uji ESP32 di atas, skornya TERPISAH
// (total Nyx Score tetap hanya ESP32, jadi tetap sebanding antar board). 6 uji:
//   Link SPI  = baca + tulis blok 3,8 KB bergantian lewat FS_BENCH       -> KB/dtk (+ jumlah retry)
//   Ping link = rata-rata 30 bolak-balik FS_PING                         -> mikrodetik (makin kecil makin baik)
//   CPU       = loop integer di Luckfox (daemon splfsd, FB_CPU)          -> kilo-iterasi/dtk
//   RAM       = salin 128 KB bolak-balik di Luckfox (FB_RAM)             -> KB/dtk
//   Storage   = tulis+fsync lalu baca 128 KB di folder layanan (FB_DISK) -> KB/dtk (tulis; baca jadi info)
//   RGA       = menjalankan /userdata/rga_test (resize 1280x960 -> 480x320) lewat FS_EXEC, ambil baris "RGA : x ms"
// Total Luckfox = rata-rata berbobot dari uji yang berhasil. NLF_REF_* di bawah PERKIRAAN awal (belum dikalibrasi di
// perangkat). Uji yang gagal tampil dengan alasannya (daemon lama, storage penuh, rga_test tak terpasang). Hasil disimpan
// di NVS "nyxscore" kunci "lfx"; angka mentah juga ke Serial ([LFX-SCORE]).
// =====================================================================
#if RP_SD_REMOTE
#define NLF_VER       1
#define NLF_REF_LINK  1500UL      // KB/dtk
#define NLF_REF_PING  2500UL      // mikrodetik per bolak-balik (terbalik: makin kecil makin tinggi skornya)
#define NLF_REF_CPU   120000UL    // kilo-iterasi/dtk
#define NLF_REF_RAM   450000UL    // KB/dtk
#define NLF_REF_DISK  2000UL      // KB/dtk (tulis)
#define NLF_REF_RGA   25000UL     // frame/dtk x 100
#define NLF_S_NOBIN   900         // status buatan: rga_test tidak terpasang
#ifndef NLF_RGA_CMD
#define NLF_RGA_CMD   "S=$(cat /userdata/accretion.root)/.bin/rga_test;P=/opt/ren/rga;cmp -s $S $P||{ mkdir -p /opt/ren;cp $S $P;};chmod +x $P;[ -x $P ]||P=/userdata/rga_test;$P 2>&1"   // PROG_SD_V1
#endif
enum { NLF_LINK = 0, NLF_PING, NLF_CPU, NLF_RAM, NLF_DISK, NLF_RGA };
static const uint8_t nlfW[NLF_PHASES] = { 25, 10, 15, 10, 15, 25 };
static const char* const nlfName[NLF_PHASES] = { "Link SPI", "Ping link", "CPU Luckfox", "RAM Luckfox", "Storage", "RGA resize" };

static bool     nlfHave = false, nlfDead = false;
static uint8_t  nlfNote[NLF_PHASES];     // 0 = ok, 1 = gagal, 2 = daemon lama, 3 = storage penuh, 4 = rga_test tak ada
static EXT_RAM_BSS_ATTR uint32_t nlfRaw[NLF_PHASES], nlfAux[NLF_PHASES], nlfSc[NLF_PHASES];
static uint32_t nlfTotal = 0, nlfRetry = 0;
static uint8_t  nlfRgaSt = 0;
static unsigned long nlfRgaT0 = 0;
static uint32_t nlfOff = 0;
static uint16_t nlfOutN = 0;
static char     nlfOut[256] EXT_RAM_BSS_ATTR;

static uint32_t nlfScoreOf(int ph, uint32_t raw) {
  if (!raw) return 0;
  uint64_t v = 0;
  switch (ph) {
    case NLF_LINK: v = (uint64_t)raw * 1000ULL / NLF_REF_LINK; break;
    case NLF_PING: v = (uint64_t)NLF_REF_PING * 1000ULL / raw; break;
    case NLF_CPU:  v = (uint64_t)raw * 1000ULL / NLF_REF_CPU;  break;
    case NLF_RAM:  v = (uint64_t)raw * 1000ULL / NLF_REF_RAM;  break;
    case NLF_DISK: v = (uint64_t)raw * 1000ULL / NLF_REF_DISK; break;
    default:       v = (uint64_t)raw * 1000ULL / NLF_REF_RGA;  break;
  }
  return v > 9999ULL ? 9999U : (uint32_t)v;
}
static uint8_t nlfNoteOf(int s) {
  if (s == FS_EBADOP) return 2;
  if (s == FS_ENOSPC) return 3;
  if (s == NLF_S_NOBIN) return 4;
  return 1;
}

static int nlfTestLink(uint32_t* raw) {
  uint8_t* b = (uint8_t*)ps_malloc(FS_CHUNK);
  if (!b) return FS_EIO;
  for (int i = 0; i < FS_CHUNK; i++) b[i] = (uint8_t)(i * 13 + 5);
  const uint32_t re0 = lfxSD.linkRetries();
  uint64_t bytes = 0; uint32_t t0 = micros(), el = 0; int st = FS_OK;
  do {
    uint16_t n = 0; uint32_t got = 0;
    st = lfxSD.bench(FB_RD, FS_CHUNK, nullptr, 0, nullptr, nullptr, b, FS_CHUNK, &n);
    if (st == FS_OK && n != FS_CHUNK) st = FS_EIO;
    if (st != FS_OK) break;
    st = lfxSD.bench(FB_WR, 0, b, FS_CHUNK, nullptr, &got);
    if (st == FS_OK && got != FS_CHUNK) st = FS_EIO;
    if (st != FS_OK) break;
    bytes += 2ULL * FS_CHUNK; el = micros() - t0;
  } while (el < NSC_BUDGET_US);
  free(b);
  nlfRetry = lfxSD.linkRetries() - re0;
  if (st != FS_OK) return st;
  if (!el) return FS_EIO;
  *raw = (uint32_t)(bytes * 1000000ULL / el / 1024ULL);
  return FS_OK;
}
static int nlfTestPing(uint32_t* raw) {
  const int N = 30; const uint32_t t0 = micros();
  for (int i = 0; i < N; i++) if (!lfxSD.ping()) return FS_ELINK;
  const uint32_t us = (micros() - t0) / N;
  *raw = us ? us : 1;
  return FS_OK;
}
// Uji RGA tanpa memblokir UI: dipanggil berulang dari nscStep sampai true (selesai, hasil di *st/*raw/*aux).
static bool nlfRgaStep(int* st, uint32_t* raw, uint32_t* aux) {
  if (nlfRgaSt == 0) {
    nlfOutN = 0; nlfOut[0] = 0; nlfOff = 0;
    const int s = lfxSD.termStart(NLF_RGA_CMD);
    if (s != FS_OK) { *st = s; return true; }            // mis. terminal Luckfox sedang dipakai
    nlfRgaT0 = millis(); nlfRgaSt = 1;
    return false;
  }
  uint8_t tmp[128]; uint16_t n = 0; uint32_t run = 1, code = 0;
  const int s = lfxSD.termRead(nlfOff, tmp, sizeof tmp, &n, &run, &code);
  if (s != FS_OK) { nlfRgaSt = 0; *st = s; return true; }
  for (uint16_t i = 0; i < n && nlfOutN < sizeof nlfOut - 1; i++) nlfOut[nlfOutN++] = (char)tmp[i];
  nlfOut[nlfOutN] = 0;
  nlfOff += n;
  if (n > 0) return false;                               // masih ada output yang belum terbaca
  if (run) {
    if (millis() - nlfRgaT0 > 25000UL) { lfxSD.termStop(); nlfRgaSt = 0; *st = FS_EIO; return true; }
    return false;
  }
  nlfRgaSt = 0;
  const char* pr = strstr(nlfOut, "RGA : ");
  const char* pc = strstr(nlfOut, "CPU : ");
  const float tr = pr ? (float)atof(pr + 6) : 0.0f, tc = pc ? (float)atof(pc + 6) : 0.0f;
  if (tr <= 0.0f) { *st = (strstr(nlfOut, "not found") || strstr(nlfOut, "No such")) ? NLF_S_NOBIN : FS_EIO; return true; }
  *raw = (uint32_t)(100000.0f / tr);                     // frame/dtk x 100
  *aux = tc > 0.0f ? (uint32_t)(tc * 10.0f) : 0;         // waktu CPU per frame (ms x 10), buat perbandingan
  *st = FS_OK;
  return true;
}
static void nlfAbort() {
  if (nlfRgaSt == 1) lfxSD.termStop();
  nlfRgaSt = 0;
}
static void nlfBegin() {
  memset(nlfNote, 0, sizeof nlfNote); memset(nlfRaw, 0, sizeof nlfRaw);
  memset(nlfAux, 0, sizeof nlfAux);   memset(nlfSc, 0, sizeof nlfSc);
  nlfTotal = 0; nlfRetry = 0; nlfHave = false; nlfRgaSt = 0;
  nlfDead = !lfxSD.ping();
}
// Satu fase Luckfox. true = fase selesai (berhasil atau gagal dicatat); false = belum (RGA masih jalan).
static bool nlfStep(uint8_t ph) {
  uint32_t raw = 0, aux = 0, a = 0, b = 0; int s = FS_OK;
  if (nlfDead) { nlfNote[ph] = 1; return true; }
  switch (ph) {
    case NLF_LINK: s = nlfTestLink(&raw); break;
    case NLF_PING: s = nlfTestPing(&raw); break;
    case NLF_CPU:
      s = lfxSD.bench(FB_CPU, 250, nullptr, 0, &a, &b);
      if (s == FS_OK) { if (b) raw = (uint32_t)((uint64_t)a * 1000000ULL / b); else s = FS_EIO; }
      break;
    case NLF_RAM:
      s = lfxSD.bench(FB_RAM, 250, nullptr, 0, &a, &b);
      if (s == FS_OK) { if (b) raw = (uint32_t)((uint64_t)a * 1000000ULL / b); else s = FS_EIO; }
      break;
    case NLF_DISK:
      s = lfxSD.bench(FB_DISK, 128, nullptr, 0, &a, &b);
      if (s == FS_OK) {
        if (a) { raw = (uint32_t)(128ULL * 1000000ULL / a); aux = b ? (uint32_t)(128ULL * 1000000ULL / b) : 0; } else s = FS_EIO;
      }
      break;
    default:
      if (!nlfRgaStep(&s, &raw, &aux)) return false;
      break;
  }
  if (s == FS_OK) { nlfNote[ph] = 0; nlfRaw[ph] = raw; nlfAux[ph] = aux; nlfSc[ph] = nlfScoreOf(ph, raw); }
  else {
    nlfNote[ph] = nlfNoteOf(s); nlfRaw[ph] = 0; nlfAux[ph] = 0; nlfSc[ph] = 0;
    if (nlfNote[ph] == 1 && !lfxSD.ping()) nlfDead = true;   // link putus: sisa fase langsung gagal
  }
  Serial.printf("[LFX-SCORE] %s status=%d raw=%u aux=%u skor=%u\n", nlfName[ph], s, (unsigned)raw, (unsigned)aux, (unsigned)nlfSc[ph]);
  return true;
}

static void nlfLoad() {
  nlfHave = false;
  Preferences p;
  if (!p.begin("nyxscore", true)) return;
  uint32_t d[22]; memset(d, 0, sizeof d);
  const size_t n = p.getBytes("lfx", d, sizeof d);
  p.end();
  if (n != sizeof d || d[0] != NLF_VER) return;
  nlfTotal = d[1];
  for (int i = 0; i < NLF_PHASES; i++) {
    nlfSc[i] = d[2 + i]; nlfRaw[i] = d[8 + i]; nlfAux[i] = d[14 + i];
    nlfNote[i] = (uint8_t)((d[21] >> (4 * i)) & 15u);
  }
  nlfRetry = d[20];
  nlfHave = true;
}
static void nlfSave() {
  uint32_t d[22]; memset(d, 0, sizeof d);
  d[0] = NLF_VER; d[1] = nlfTotal; d[20] = nlfRetry;
  for (int i = 0; i < NLF_PHASES; i++) {
    d[2 + i] = nlfSc[i]; d[8 + i] = nlfRaw[i]; d[14 + i] = nlfAux[i];
    d[21] |= (uint32_t)(nlfNote[i] & 15u) << (4 * i);
  }
  Preferences p;
  if (!p.begin("nyxscore", false)) return;
  p.putBytes("lfx", d, sizeof d);
  p.end();
}

static void nlfAboutRows() {
  if (!nlfHave) return;
  static const char* const why[5] = { "", "gagal", "perbarui splfsd", "storage penuh", "rga_test tak ada" };
  char a[ABOUT_VAL_LEN];
  bool any = false;
  for (int i = 0; i < NLF_PHASES; i++) if (!nlfNote[i]) any = true;
  aboutHead("Luckfox Score");
  if (any) { snprintf(a, sizeof(a), "%u", (unsigned)nlfTotal); aboutAdd("Total Luckfox", a); }
  else aboutAdd("Total Luckfox", RPTR("tidak terhubung"));
  for (int i = 0; i < NLF_PHASES; i++) {
    if (nlfNote[i]) { aboutAdd(nlfName[i], why[nlfNote[i] > 4 ? 1 : nlfNote[i]]); continue; }
    switch (i) {
      case NLF_LINK: snprintf(a, sizeof(a), "%u  (%.2f MB/s, retry %u)", (unsigned)nlfSc[i], nlfRaw[i] / 1024.0f, (unsigned)nlfRetry); break;
      case NLF_PING: snprintf(a, sizeof(a), "%u  (%.2f ms)", (unsigned)nlfSc[i], nlfRaw[i] / 1000.0f); break;
      case NLF_CPU:  snprintf(a, sizeof(a), "%u  (%.1f M it/s)", (unsigned)nlfSc[i], nlfRaw[i] / 1000.0f); break;
      case NLF_RAM:  snprintf(a, sizeof(a), "%u  (%.0f MB/s)", (unsigned)nlfSc[i], nlfRaw[i] / 1024.0f); break;
      case NLF_DISK: snprintf(a, sizeof(a), RPTR("%u  (tulis %.1f MB/s, baca %.1f)"), (unsigned)nlfSc[i], nlfRaw[i] / 1024.0f, nlfAux[i] / 1024.0f); break;
      default: {
        const float ms = nlfRaw[i] ? 100000.0f / nlfRaw[i] : 0.0f;
        if (nlfAux[i] && ms > 0.0f) snprintf(a, sizeof(a), "%u  (%.0f fps, %.1fx CPU)", (unsigned)nlfSc[i], nlfRaw[i] / 100.0f, (nlfAux[i] / 10.0f) / ms);
        else snprintf(a, sizeof(a), "%u  (%.0f fps)", (unsigned)nlfSc[i], nlfRaw[i] / 100.0f);
      } break;
    }
    aboutAdd(nlfName[i], a);
  }
}
#endif   // RP_SD_REMOTE (LFX_SCORE_V1)

// baris hasil di daftar About Phone (nilai mentah, buat kalibrasi & pamer)
static void nscAboutRows() {
  if (!nscHave) return;
  char a[ABOUT_VAL_LEN];
  aboutHead("Nyx Score");
  snprintf(a, sizeof(a), "%u  (%.1f M it/s)", (unsigned)nscSc[0], nscRaw[0] / 1000.0f); aboutAdd("CPU integer", a);
  snprintf(a, sizeof(a), "%u  (%.1f M it/s)", (unsigned)nscSc[1], nscRaw[1] / 1000.0f); aboutAdd("CPU float", a);
  snprintf(a, sizeof(a), "%u  (%.0f MB/s)",   (unsigned)nscSc[2], nscRaw[2] / 1024.0f); aboutAdd("RAM internal", a);
  snprintf(a, sizeof(a), "%u  (%.1f MB/s)",   (unsigned)nscSc[3], nscRaw[3] / 1024.0f); aboutAdd("PSRAM", a);
  snprintf(a, sizeof(a), "%u  (%u /s)",       (unsigned)nscSc[4], (unsigned)nscRaw[4]); aboutAdd("Render UI", a);
  snprintf(a, sizeof(a), "%u MHz", (unsigned)nscMHz); aboutAdd(RPTR("Clock saat tes"), a);
#if RP_SD_REMOTE
  nlfAboutRows();   // LFX_SCORE_V1
#endif
}

static void aboutRefresh() {
  char a[ABOUT_VAL_LEN];
  aboutRowN = 0;

  // ---- Perangkat ----
  aboutHead(RPTR("Perangkat"));
  { const char* on = ownerName(); const char* nm = (on && *on) ? on : "-";          // CREATOR_BADGE_V1
    if (creatorIsMe()) aboutAdd("Kreator", nm); else aboutAdd(RPTR("Pemilik"), nm); }
  aboutAdd(RPTR("Papan"), RP_BOARD_NAME);
  aboutAdd(RPTR("Layar"), RP_DISP_NAME);

  // ---- Perangkat Lunak ----
  aboutHead(RPTR("Perangkat Lunak"));
  { char vl[16]; otaVersionLabel(vl, sizeof(vl)); int bn = otaBuildNum();
    if (bn > 0) snprintf(a, sizeof(a), "%s (build %d)", vl, bn); else snprintf(a, sizeof(a), "%s", vl); }
  aboutAdd(RPTR("Versi firmware"), a); aboutVerIdx = aboutRowN - 1;   // DEVPINS_V2
  snprintf(a, sizeof(a), "%s %s", __DATE__, __TIME__);
  aboutAdd(RPTR("Waktu build"), a);
#if RP_LIBS_PROFILE != 0   // LIBS_PERF_UI_V1
  aboutAdd(RPTR("Profil library"), rpLibsProfileName());
#endif
  {
    uint64_t sk = ESP.getSketchSize(), fr = ESP.getFreeSketchSpace();
    int pct = aboutUsage(a, sizeof(a), sk, sk + fr);
    aboutBar("Firmware", a, pct);
  }

  // ---- Prosesor ----
  aboutHead(RPTR("Prosesor"));
  snprintf(a, sizeof(a), "%s rev %d, %d core", ESP.getChipModel(), (int)ESP.getChipRevision(), (int)ESP.getChipCores());
  aboutAdd("Chip", a);
  snprintf(a, sizeof(a), "%u MHz", (unsigned)ESP.getCpuFreqMHz());
  aboutAdd("CPU", a);
  float tC = temperatureRead();
  snprintf(a, sizeof(a), "%.1f C", tC);
  aboutAdd(RPTR("Suhu chip"), a);
  nscAboutRows();   // NYXSCORE_V1

  // ---- Memori ----
  aboutHead(RPTR("Memori"));
  aboutFmtBytes(a, sizeof(a), ESP.getFlashChipSize());
  aboutAdd(RPTR("Flash"), a);
  {
    uint64_t tot = ESP.getHeapSize(), fr = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    int pct = aboutUsage(a, sizeof(a), (fr <= tot) ? (tot - fr) : 0, tot);
    aboutBar("RAM internal", a, pct);
  }
  {
    uint64_t tot = ESP.getPsramSize();
    if (tot > 0) {
      uint64_t fr = ESP.getFreePsram();
      int pct = aboutUsage(a, sizeof(a), (fr <= tot) ? (tot - fr) : 0, tot);
      aboutBar("PSRAM", a, pct);
    } else {
      aboutAdd("PSRAM", RPTR("Tidak terdeteksi"));
    }
  }
  if (sdReady) {
    uint64_t tot = SD_MMC.totalBytes();
    int pct = aboutUsage(a, sizeof(a), SD_MMC.usedBytes(), tot);
    aboutBar("SD Card", a, pct);
  } else {
    aboutAdd("SD Card", RPTR("Tidak terdeteksi"));
  }

  // ---- Daya ----
  aboutHead(RPTR("Daya"));
  if (battCharging) snprintf(a, sizeof(a), "%d%% (%.2f V) %s", battPercent, battVoltage, RPTR("mengisi"));
  else              snprintf(a, sizeof(a), "%d%% (%.2f V)", battPercent, battVoltage);
  aboutLevel(RPTR("Baterai"), a, battPercent);

  // ---- Jaringan ----
  aboutHead(RPTR("Jaringan"));
  if (WiFi.status() == WL_CONNECTED) {
    String ssid = WiFi.SSID();
    snprintf(a, sizeof(a), "%s", ssid.c_str());
    aboutAdd("WiFi", a);
    IPAddress ip = WiFi.localIP();
    snprintf(a, sizeof(a), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    aboutAdd(RPTR("Alamat IP"), a);
  } else {
    aboutAdd("WiFi", RPTR("Tidak tersambung"));
  }
  uint64_t mac = ESP.getEfuseMac();
  snprintf(a, sizeof(a), "%02X:%02X:%02X:%02X:%02X:%02X",
           (unsigned)(mac >> 0) & 0xFF, (unsigned)(mac >> 8) & 0xFF, (unsigned)(mac >> 16) & 0xFF,
           (unsigned)(mac >> 24) & 0xFF, (unsigned)(mac >> 32) & 0xFF, (unsigned)(mac >> 40) & 0xFF);
  aboutAdd("MAC", a);

  // ---- Sistem ----
  aboutHead(RPTR("Sistem"));
  nyxAboutRows();   // NYX-EXTRAS-V1: reset terakhir, layar & RAM saat crash, backtrace
  aboutFmtUptime(a, sizeof(a), millis());
  aboutAdd(RPTR("Waktu aktif"), a);

  // ---- tiga petak ringkasan ----
  snprintf(aboutTileV[0], sizeof(aboutTileV[0]), "%d%%", battPercent);
  aboutTileC[0] = battCharging ? T().good : (battPercent <= 15 ? T().danger : (battPercent <= 30 ? ABOUT_C_WARN : T().text));
  { uint32_t fr = (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024ULL);
    snprintf(aboutTileV[1], sizeof(aboutTileV[1]), "%uK", (unsigned)fr);
    aboutTileC[1] = (fr < 24) ? T().danger : (fr < 48 ? ABOUT_C_WARN : T().text); }
  snprintf(aboutTileV[2], sizeof(aboutTileV[2]), "%dC", (int)(tC + 0.5f));
  aboutTileC[2] = (tC >= 80.0f) ? T().danger : (tC >= 65.0f ? ABOUT_C_WARN : T().text);

  // ---- tinggi total konten ----
  int h = aboutRowsStart();
  for (int i = 0; i < aboutRowN; i++) h += aboutRowH(i);
  aboutContentH = h + 10;
}

static void aboutClampScroll() {
  int viewH = aboutViewBottom() - aboutViewTop();
  aboutMaxScroll = aboutContentH - viewH;
  if (aboutMaxScroll < 0) aboutMaxScroll = 0;
  if (aboutScroll < 0) aboutScroll = 0;
  if (aboutScroll > aboutMaxScroll) aboutScroll = (float)aboutMaxScroll;
}

// =====================================================================
// EASTER EGG (EGG_ABOUT_V1): ketuk kartu identitas "Accretion Phone" 7x
// berturut-turut (jeda < 1,5 dtk antar ketukan) -> halaman cerita tersembunyi.
//   * tampilan TERMINAL: latar hitam, prompt hijau, perintah diketik lalu teks keluar
//     pelan-pelan, kursor berkedip; ketuk layar untuk melewati animasi
//   * bisa di-scroll; tombol Kembali menutup cerita (bukan keluar dari About)
//   * TIDAK ada alokasi heap, semua teks ASCII (font bawaan tidak punya tanda
//     pisah panjang / emoji). Teks disimpan TERACAK (XOR) di EGG_BLOB[] -- ubah
//     lewat egg_encode.py (lihat file itu), jangan diedit manual.
// =====================================================================
#define EGG_MAX_LINES  140
#define EGG_LINE_H     11
#define EGG_MAX_PARA   720
#define EGG_CPS        140          // kecepatan ketik isi cerita (karakter per detik)
#define EGG_CMD_CPS    30           // kecepatan ketik perintah di baris pertama
#define EGG_PAUSE_MS   400          // jeda setelah perintah, sebelum teks keluar
#define EGG_PROMPT     "nyx:~$ "
#define EGG_CMD        "cat fase_berkesan.log"
#define EGG_C_BG       0x0000       // hitam
#define EGG_C_BAR      0x2104       // abu gelap (bar judul)
#define EGG_C_BARTXT   0xBDF7
#define EGG_C_PROMPT   0x07E0       // hijau terminal
#define EGG_C_TEXT     0xBFF7       // hijau-putih lembut
#define EGG_C_WARN     0xFD20       // amber

// EGG_DATA_BEGIN
#define EGG_PN 5
static const uint16_t EGG_PO[] = {0, 424, 948, 1470, 1647};
static const uint16_t EGG_PL[] = {424, 524, 522, 177, 432};
static const uint8_t EGG_BLOB[] = {
  0x1B, 0xB5, 0x37, 0xCB, 0x69, 0xF0, 0x92, 0x42, 0x59, 0xE5, 0x3D, 0x1A, 0x84, 0xF5, 0x48, 0x2A,
  0xE3, 0xCF, 0x69, 0x27, 0xA2, 0x0F, 0x3E, 0x9F, 0xC8, 0xA7, 0xB4, 0xA7, 0x6F, 0xD2, 0x0B, 0xFC,
  0xF0, 0x77, 0x34, 0x29, 0x8D, 0x59, 0x60, 0x53, 0x04, 0xC9, 0x9A, 0xB1, 0xF9, 0x88, 0xF6, 0xD9,
  0x69, 0xEE, 0xF3, 0x95, 0x87, 0x3B, 0x64, 0xDF, 0xB7, 0x3B, 0xAA, 0xA1, 0xAE, 0xCC, 0xA6, 0xA9,
  0x1A, 0x08, 0xA9, 0x5A, 0xA8, 0xEA, 0x94, 0x9D, 0x56, 0x2F, 0x92, 0x16, 0x9D, 0xE4, 0xE1, 0xFB,
  0xA1, 0xD2, 0xB3, 0x89, 0xE2, 0xA4, 0x29, 0xC6, 0x17, 0x04, 0x24, 0xAC, 0xE5, 0x24, 0xCE, 0x44,
  0x59, 0xF9, 0xF3, 0x3B, 0xBF, 0x11, 0x96, 0x7E, 0x50, 0xD9, 0x23, 0xA9, 0xA8, 0x21, 0x85, 0x49,
  0x88, 0xC4, 0x5E, 0xD9, 0xF1, 0x8B, 0x31, 0x23, 0x2D, 0xAB, 0xB2, 0xC3, 0x9A, 0x07, 0x13, 0x29,
  0x38, 0xAC, 0x7A, 0x2F, 0x14, 0xEE, 0x99, 0x56, 0x8B, 0x55, 0x6A, 0xD3, 0xDE, 0x11, 0x17, 0x35,
  0xE1, 0xC3, 0x70, 0xF7, 0xDE, 0x0E, 0xEA, 0xC4, 0x9A, 0x6B, 0x2B, 0x21, 0xAB, 0x1F, 0x9E, 0xC3,
  0x0E, 0x47, 0xE5, 0x41, 0x7B, 0xF3, 0x4D, 0x71, 0xD0, 0x33, 0x24, 0xDD, 0x1A, 0xBC, 0x5D, 0x9D,
  0x70, 0x6E, 0x55, 0x8E, 0xC3, 0xAB, 0xC6, 0xEA, 0xCE, 0xD4, 0x3D, 0x71, 0xDE, 0x11, 0x7D, 0x25,
  0xD6, 0xBD, 0xC0, 0xFB, 0x7F, 0xA4, 0x37, 0x8E, 0xCE, 0x4F, 0x2E, 0x30, 0x27, 0x4E, 0xC8, 0x25,
  0x17, 0x26, 0x4A, 0x1A, 0xEA, 0x39, 0x11, 0x6F, 0x1D, 0x33, 0xB9, 0x29, 0xB3, 0x0C, 0x25, 0xD5,
  0xD1, 0xF9, 0x78, 0x8E, 0xB1, 0x35, 0xF4, 0xCD, 0x44, 0xBC, 0x5E, 0xBE, 0x63, 0x16, 0xA6, 0x87,
  0x7F, 0x64, 0xBF, 0xC4, 0xEC, 0xDC, 0x72, 0xF2, 0xCA, 0x3C, 0xC0, 0xA2, 0x9C, 0xB7, 0xEA, 0xAC,
  0xDA, 0xDD, 0xCA, 0xCD, 0x65, 0xBD, 0xFB, 0x1F, 0xCA, 0xE2, 0x12, 0x6B, 0x09, 0xD7, 0xE1, 0x7B,
  0x05, 0xB8, 0x5C, 0x3C, 0x12, 0x3C, 0xD5, 0xA2, 0x42, 0xD8, 0x66, 0x17, 0xF2, 0xF7, 0x98, 0xB7,
  0x6D, 0x1E, 0x5B, 0x06, 0xCB, 0x64, 0xF2, 0xE2, 0xE4, 0xC2, 0x64, 0x9C, 0xA2, 0x8D, 0x48, 0x4C,
  0x3D, 0x29, 0xDF, 0xA0, 0x14, 0xD1, 0x65, 0x1A, 0x17, 0x94, 0x7F, 0x14, 0x89, 0xFA, 0x86, 0xCC,
  0x81, 0x04, 0x7F, 0x0B, 0x91, 0xF6, 0xA3, 0x3E, 0x1D, 0x4E, 0xAB, 0x5B, 0xC5, 0x74, 0x18, 0x46,
  0x76, 0x21, 0xC1, 0x19, 0x3D, 0x19, 0xA0, 0xF0, 0x4D, 0x72, 0x6C, 0xED, 0x9C, 0x79, 0x47, 0xF2,
  0x11, 0x90, 0xBB, 0x65, 0xDD, 0xB1, 0x27, 0x46, 0xA0, 0xB4, 0xD4, 0x41, 0x5A, 0x94, 0xF5, 0x95,
  0x58, 0xB1, 0xF6, 0x3A, 0xEF, 0xC7, 0xA9, 0x20, 0x66, 0x12, 0x8C, 0x15, 0xFC, 0xD2, 0x31, 0x1F,
  0x0E, 0x3B, 0x22, 0x5D, 0x98, 0xF4, 0x91, 0x2D, 0x82, 0xD5, 0xC4, 0xA0, 0x3B, 0x12, 0xB4, 0x3B,
  0x28, 0x73, 0xF1, 0x4C, 0xFD, 0xC1, 0x08, 0x9C, 0xA2, 0xF9, 0x67, 0x5F, 0xB4, 0x12, 0x24, 0x7E,
  0x2B, 0x4E, 0xFE, 0x1B, 0x38, 0xEF, 0xA5, 0xC9, 0xDC, 0x73, 0x9D, 0xCE, 0xFE, 0x10, 0x55, 0x78,
  0x7A, 0x28, 0x71, 0x6C, 0xDD, 0x73, 0x09, 0x0D, 0xB8, 0xD9, 0x23, 0x14, 0x16, 0x64, 0x56, 0x6D,
  0x1A, 0x30, 0x26, 0xBB, 0x94, 0xB6, 0x56, 0xD7, 0x31, 0xF1, 0x00, 0x2F, 0x1C, 0x86, 0x28, 0x63,
  0xDA, 0x14, 0x04, 0x7F, 0xB2, 0xD1, 0x2A, 0xD1, 0x0D, 0x05, 0x68, 0x10, 0x1C, 0xA0, 0x8E, 0xD2,
  0x3E, 0xC4, 0x67, 0xA6, 0xFA, 0x28, 0xD8, 0x09, 0xF2, 0x30, 0xB0, 0x63, 0xFF, 0x65, 0x1D, 0xBF,
  0xF2, 0x99, 0x3F, 0xAB, 0x15, 0x44, 0xF2, 0x7D, 0xF4, 0x46, 0x8E, 0x38, 0xE2, 0x3D, 0x6C, 0x91,
  0xE2, 0x41, 0xCE, 0x74, 0xFA, 0x4C, 0x4D, 0x51, 0x1E, 0x09, 0x3F, 0xDB, 0xFB, 0x50, 0x1E, 0x19,
  0xCC, 0x58, 0x40, 0xE9, 0x69, 0x4E, 0x16, 0x3E, 0x51, 0x5C, 0xCC, 0x12, 0xAC, 0x37, 0x40, 0x48,
  0xC7, 0x95, 0xE7, 0x48, 0xB5, 0x15, 0xDD, 0x16, 0x26, 0xE3, 0xFB, 0xB8, 0x27, 0xC1, 0x0D, 0xF1,
  0xC5, 0x37, 0x77, 0xEA, 0x95, 0xE2, 0x05, 0xA5, 0xE7, 0xFB, 0x09, 0x71, 0x01, 0xA5, 0x8C, 0x6E,
  0x43, 0x9C, 0x9D, 0x7F, 0x54, 0x0B, 0xEE, 0x05, 0xF6, 0xE2, 0xF7, 0xF7, 0xA0, 0x4E, 0x8B, 0x6A,
  0x7D, 0xF1, 0x27, 0x16, 0xA9, 0x0A, 0xCC, 0xFF, 0x2B, 0x84, 0xD1, 0xC9, 0x71, 0x63, 0x84, 0x36,
  0x9B, 0xF5, 0xEF, 0x30, 0xBB, 0x8A, 0xDE, 0xEB, 0x21, 0x75, 0x24, 0xF1, 0xDB, 0x1F, 0x9E, 0x33,
  0x17, 0xD6, 0x59, 0x39, 0x73, 0x4C, 0xA5, 0xD7, 0x40, 0x97, 0x12, 0xEE, 0xAF, 0x0E, 0xB7, 0x8C,
  0xE8, 0xCF, 0x63, 0xC7, 0xD8, 0xAD, 0x3B, 0xB7, 0x36, 0xF7, 0x46, 0x52, 0x74, 0x03, 0xB6, 0xED,
  0xDD, 0xCE, 0xCD, 0x44, 0xFF, 0xB5, 0x8E, 0x71, 0x45, 0x3B, 0xAA, 0x0C, 0x44, 0x43, 0xC1, 0xFB,
  0x0C, 0xF2, 0x47, 0xB0, 0x72, 0xAA, 0xB4, 0x68, 0xB4, 0x24, 0x8F, 0xAA, 0x5F, 0x56, 0xFD, 0xBC,
  0xB3, 0xA5, 0x14, 0xD6, 0x4B, 0x70, 0x6A, 0xDE, 0x4A, 0xD3, 0xEC, 0x4B, 0xFE, 0x80, 0x00, 0xAB,
  0xFA, 0xCC, 0x60, 0x23, 0x5A, 0x49, 0x24, 0x52, 0xD7, 0x10, 0xAC, 0x56, 0x51, 0x59, 0x64, 0xD7,
  0x9B, 0x09, 0x37, 0xAC, 0x5D, 0x88, 0xDD, 0x9E, 0x57, 0x6D, 0x2F, 0x06, 0xAB, 0xDA, 0x40, 0x17,
  0x30, 0xEF, 0xEC, 0xDC, 0xAE, 0xE2, 0xE3, 0xBC, 0x54, 0xC7, 0x95, 0x20, 0x9E, 0xDE, 0x1D, 0x5D,
  0x03, 0x2F, 0x80, 0x88, 0xAB, 0x36, 0x76, 0xA4, 0xD8, 0x44, 0xC1, 0xBE, 0x30, 0x7B, 0xA3, 0x25,
  0x5F, 0x77, 0x91, 0x98, 0x64, 0xAB, 0xFC, 0x2B, 0x13, 0x5C, 0x2C, 0x40, 0x76, 0x91, 0x60, 0xBB,
  0x61, 0xDE, 0x44, 0x76, 0x0A, 0x35, 0x0C, 0x73, 0xDA, 0x11, 0x61, 0x58, 0xD8, 0x33, 0x9F, 0x0C,
  0x1A, 0x50, 0x7D, 0x10, 0xB8, 0xB2, 0xBC, 0x43, 0x59, 0xED, 0xC6, 0x3F, 0x4F, 0xC8, 0x3C, 0xE5,
  0xD5, 0x0A, 0x4F, 0xFA, 0x3A, 0xF7, 0x59, 0xEC, 0x47, 0xF5, 0x28, 0x55, 0xDB, 0x3A, 0x77, 0xA4,
  0x3D, 0x26, 0xB9, 0x7F, 0xB6, 0x3E, 0x5E, 0x4E, 0xDE, 0xB0, 0x87, 0xE5, 0xD6, 0xCC, 0x41, 0x26,
  0xB4, 0xB0, 0xDB, 0xF8, 0x4C, 0x22, 0xE7, 0x7B, 0xD5, 0x77, 0x23, 0x0E, 0x36, 0x46, 0x46, 0x16,
  0xBD, 0x91, 0xE6, 0x45, 0x65, 0xB3, 0x89, 0x6D, 0xED, 0x27, 0xAB, 0x95, 0x05, 0x35, 0x70, 0xEE,
  0xF3, 0xCC, 0xCB, 0x60, 0x16, 0xFC, 0xB1, 0x10, 0x64, 0x0B, 0x94, 0xCF, 0x5A, 0x13, 0xBA, 0x0C,
  0x23, 0xE0, 0x92, 0xF1, 0xB8, 0x61, 0xA4, 0xAA, 0x48, 0xC0, 0xCE, 0x80, 0x54, 0x00, 0x58, 0xFF,
  0x6E, 0x0B, 0xB5, 0x2A, 0x55, 0xE3, 0x6D, 0xD2, 0x6D, 0x60, 0xAB, 0x70, 0x6E, 0x07, 0x95, 0x67,
  0x04, 0xBD, 0x75, 0x39, 0x63, 0x08, 0x84, 0x0C, 0x44, 0x86, 0x73, 0xE5, 0x69, 0x8F, 0x10, 0xCF,
  0x4A, 0xF0, 0xA7, 0x88, 0xA7, 0xD2, 0xBA, 0x6D, 0x5D, 0x45, 0xD1, 0x2D, 0x45, 0xEA, 0xFC, 0x21,
  0xB6, 0x91, 0x51, 0x50, 0x28, 0x47, 0x82, 0x49, 0xF8, 0x9E, 0x9E, 0xDB, 0xAC, 0xE7, 0xA6, 0x87,
  0xB7, 0x36, 0x7B, 0x39, 0xE0, 0xC1, 0x79, 0x7F, 0x45, 0xB9, 0xF7, 0x78, 0x7A, 0x0D, 0xCA, 0x39,
  0x59, 0xC5, 0x94, 0x80, 0xD4, 0x53, 0x08, 0xA1, 0x27, 0x3E, 0x65, 0x81, 0x23, 0x21, 0x0F, 0xEF,
  0xA0, 0x77, 0xFD, 0x99, 0xB7, 0x13, 0x6E, 0x49, 0x3F, 0x80, 0x05, 0xAC, 0x76, 0xA5, 0x15, 0x0E,
  0x07, 0xBF, 0x1C, 0xE3, 0xAB, 0x49, 0x11, 0x97, 0xBA, 0x18, 0xDA, 0x5C, 0xDF, 0x94, 0xD2, 0xC6,
  0xFB, 0xCA, 0xE1, 0xF9, 0xCE, 0x7F, 0xD5, 0x25, 0xCF, 0xA5, 0x7D, 0xB7, 0x34, 0x9E, 0x17, 0x4F,
  0xED, 0x2B, 0x11, 0x54, 0x03, 0x7A, 0x7A, 0xE0, 0x57, 0x36, 0xAA, 0xDB, 0x51, 0x7E, 0xD9, 0xA1,
  0x7F, 0xCE, 0xF9, 0xB7, 0x73, 0x40, 0x57, 0x3A, 0x45, 0x04, 0x71, 0xD3, 0xF6, 0x2F, 0x9E, 0xD4,
  0xCD, 0x5A, 0xD4, 0x89, 0x90, 0x85, 0xC6, 0xF8, 0x54, 0x1C, 0x5F, 0xB0, 0x70, 0xBD, 0xFB, 0x54,
  0x96, 0x16, 0xF5, 0x88, 0xE0, 0x06, 0x13, 0x81, 0xD5, 0xC5, 0xF6, 0xB5, 0x2B, 0xC7, 0xBD, 0x42,
  0xE6, 0x68, 0x74, 0x45, 0xE3, 0x89, 0x46, 0x2E, 0xE4, 0xE3, 0x05, 0x82, 0x9C, 0xF2, 0x6F, 0xEA,
  0x99, 0x98, 0xC1, 0x0F, 0x46, 0xBA, 0x9B, 0x8E, 0xD0, 0xBB, 0x6C, 0xF3, 0x89, 0x24, 0xEC, 0x4C,
  0x79, 0xFB, 0xB4, 0xCC, 0x76, 0x90, 0xCA, 0xED, 0xE2, 0x0D, 0x48, 0xD3, 0x63, 0x59, 0xD6, 0xFB,
  0xAD, 0xFE, 0x64, 0x95, 0xBF, 0x36, 0xD7, 0x24, 0x13, 0x4D, 0xD0, 0x6F, 0xAF, 0xD8, 0x17, 0xAF,
  0xBC, 0x3F, 0xB8, 0x4E, 0xB7, 0x67, 0x1F, 0x53, 0x43, 0x6D, 0x07, 0xCC, 0x84, 0x25, 0xAC, 0x16,
  0xA7, 0x0E, 0xC7, 0x4C, 0xE1, 0xF0, 0x1B, 0xEA, 0xBD, 0x07, 0xFC, 0x9D, 0x0B, 0xA2, 0x6F, 0xE7,
  0xC8, 0xFF, 0x13, 0x27, 0xF6, 0xCD, 0x34, 0xFF, 0xBC, 0x6B, 0x15, 0x67, 0x15, 0xCE, 0x4F, 0xE6,
  0x25, 0xAD, 0x01, 0xF2, 0x24, 0x13, 0x1D, 0x2B, 0xBB, 0xF2, 0xF8, 0x2C, 0xE1, 0x23, 0x7F, 0xD9,
  0xCA, 0xF2, 0xF3, 0xB5, 0x22, 0x31, 0xFF, 0x4C, 0x21, 0x2B, 0x04, 0xB8, 0xD4, 0xAF, 0xAC, 0x32,
  0x1B, 0xAE, 0x5D, 0xEB, 0xCE, 0x29, 0xF6, 0x8E, 0xBB, 0x4C, 0xF3, 0x64, 0xE0, 0x16, 0xDB, 0xA3,
  0x29, 0xF7, 0xCC, 0xCE, 0x7A, 0xA8, 0xE7, 0x76, 0x3E, 0x3D, 0xE9, 0x17, 0x6A, 0x55, 0x5B, 0xBF,
  0xA5, 0xA3, 0x89, 0x75, 0x9B, 0x43, 0x9D, 0x3A, 0x89, 0x0D, 0x33, 0x56, 0xFF, 0x4C, 0xE5, 0xCB,
  0x21, 0xAE, 0x3B, 0x06, 0xB7, 0x3A, 0x81, 0xCF, 0x45, 0xC8, 0xC9, 0x2C, 0xC7, 0xD0, 0x06, 0xF0,
  0xC3, 0xBE, 0x9D, 0x13, 0xA9, 0x69, 0xF5, 0x70, 0x4D, 0xC7, 0xD3, 0x72, 0xC7, 0xDA, 0xB6, 0x61,
  0x65, 0x6E, 0x84, 0xA3, 0xE0, 0xDC, 0x32, 0x8E, 0xB7, 0x1B, 0x9F, 0xDF, 0xAD, 0xD5, 0x2B, 0x3C,
  0x24, 0x00, 0xE2, 0xAE, 0x1A, 0x3C, 0x0A, 0x78, 0x85, 0x6D, 0x66, 0x5E, 0x15, 0xAE, 0x9E, 0x73,
  0x02, 0xE5, 0x6B, 0x17, 0x19, 0xF6, 0xEC, 0x81, 0x1F, 0x5D, 0x21, 0xB6, 0xF0, 0x06, 0x77, 0x65,
  0xD8, 0x3D, 0x4E, 0x9D, 0x28, 0xD8, 0xC5, 0x82, 0x77, 0x89, 0x7E, 0x9B, 0x07, 0xA2, 0x88, 0x59,
  0xE6, 0xDD, 0x85, 0x13, 0x80, 0x73, 0xE3, 0x0D, 0x87, 0xC5, 0x48, 0x49, 0x8F, 0xAF, 0xE2, 0xB7,
  0x36, 0x55, 0x2B, 0x08, 0xFA, 0xB4, 0x30, 0x5F, 0xC3, 0x53, 0x5A, 0xC3, 0xE5, 0x98, 0x59, 0xD3,
  0xEA, 0x5B, 0x7A, 0x97, 0x3B, 0xD9, 0xEF, 0x8C, 0xF9, 0x6C, 0x50, 0x9A, 0x43, 0xC7, 0xE0, 0xAC,
  0x17, 0x80, 0xB1, 0x84, 0x18, 0x4B, 0x14, 0x58, 0x13, 0x97, 0x5B, 0x6D, 0x60, 0xD6, 0x53, 0x65,
  0x15, 0xB1, 0x30, 0xFF, 0x72, 0xE0, 0x72, 0x43, 0x0A, 0xE0, 0xF3, 0xBB, 0xE7, 0xF3, 0x51, 0x46,
  0x8F, 0xA2, 0x9D, 0xE4, 0x56, 0x15, 0xD5, 0xA9, 0x28, 0x92, 0x08, 0xBA, 0x08, 0x48, 0x93, 0x67,
  0x9B, 0x68, 0x9A, 0x89, 0x22, 0xB3, 0x56, 0x0E, 0xA2, 0x3B, 0x49, 0xDD, 0x21, 0x62, 0x8A, 0x24,
  0x45, 0xCB, 0xD6, 0x60, 0x7A, 0xE3, 0x29, 0xB7, 0x23, 0xCB, 0x9F, 0xF2, 0x3A, 0xCE, 0x06, 0xC5,
  0xCA, 0x43, 0xAE, 0xE2, 0x03, 0x3C, 0x8E, 0xFE, 0x1D, 0x12, 0x53, 0x50, 0x19, 0xBF, 0x3E, 0xD5,
  0x2F, 0xAF, 0x62, 0x64, 0x7A, 0xC1, 0xC7, 0x4E, 0xEF, 0x23, 0xAC, 0xA1, 0xC1, 0xD4, 0xDB, 0x91,
  0x62, 0x1C, 0xE1, 0x36, 0x1E, 0xC0, 0x2D, 0x14, 0x4A, 0x80, 0x8A, 0xA6, 0x56, 0x2F, 0x1D, 0x03,
  0x66, 0x84, 0x40, 0xEE, 0x9A, 0xFD, 0xF3, 0x03, 0x5E, 0x08, 0x4A, 0x7B, 0xE7, 0x4D, 0x16, 0x90,
  0x04, 0x76, 0xF7, 0x4C, 0x06, 0xCC, 0x47, 0xD4, 0xC6, 0x9F, 0xD1, 0x5A, 0xBF, 0x21, 0xC6, 0x6F,
  0xF2, 0x25, 0x36, 0xE4, 0xB8, 0xDD, 0x33, 0xB1, 0x46, 0xEA, 0xB1, 0x1E, 0x85, 0x26, 0x4B, 0x33,
  0x17, 0xF1, 0x9F, 0x4E, 0x6B, 0x09, 0x55, 0xEA, 0x06, 0xF4, 0x15, 0x56, 0xD3, 0x27, 0x72, 0xDC,
  0xC2, 0xA3, 0xC0, 0xCD, 0x87, 0x85, 0xB3, 0x8D, 0x1F, 0x02, 0x3C, 0xC6, 0x1D, 0x4D, 0xC9, 0xAB,
  0xB5, 0xD1, 0xE6, 0xCB, 0xD9, 0x0E, 0xA6, 0x0B, 0x03, 0x4F, 0x97, 0x68, 0x25, 0x8F, 0x50, 0x9F,
  0x29, 0x34, 0xF8, 0xA8, 0x4E, 0xD2, 0xE0, 0x1D, 0x99, 0x6A, 0xE5, 0xC8, 0x25, 0x96, 0x2F, 0xDD,
  0x25, 0xEB, 0x97, 0x9C, 0xEA, 0x53, 0xF6, 0x8D, 0x5A, 0x35, 0xAB, 0xEE, 0x8F, 0x43, 0x87, 0xC5,
  0xAA, 0x84, 0x15, 0x44, 0xAE, 0x27, 0xE3, 0xCD, 0xFD, 0xB8, 0x3D, 0xAA, 0xE8, 0xE7, 0x04, 0x41,
  0x5A, 0x39, 0xDB, 0x8B, 0x8F, 0xD5, 0xA2, 0x80, 0x92, 0xF3, 0x2D, 0xBE, 0xBC, 0xAC, 0x54, 0xCB,
  0xB7, 0xBE, 0xEC, 0xA5, 0xA3, 0x22, 0x1D, 0xEF, 0x25, 0x76, 0xD3, 0xBE, 0xAD, 0x2F, 0x5F, 0xCF,
  0x71, 0x4A, 0x31, 0x1A, 0x75, 0x3D, 0x78, 0x2C, 0x6A, 0xB8, 0x9F, 0x7C, 0x80, 0xE6, 0xFC, 0xCA,
  0x04, 0x70, 0x5F, 0xF2, 0x2F, 0x87, 0x50, 0x9F, 0xDB, 0xEE, 0x5A, 0x84, 0x68, 0x7D, 0x48, 0x81,
  0x49, 0x65, 0xD1, 0x8C, 0xBA, 0x16, 0x0C, 0xFC, 0xFA, 0xA0, 0x1C, 0x8D, 0x83, 0x8C, 0x00, 0x4E,
  0x75, 0x0A, 0x4A, 0x60, 0x3E, 0x25, 0xEB, 0x3A, 0xBA, 0x69, 0x10, 0x74, 0x77, 0x3B, 0x82, 0x83,
  0xDD, 0xE5, 0x49, 0xB9, 0x1B, 0xBA, 0x8A, 0x2E, 0x35, 0xFA, 0x7C, 0xAA, 0x27, 0xE6, 0xB2, 0x7B,
  0xAA, 0x97, 0x39, 0x9F, 0x0B, 0x29, 0x73, 0x0C, 0x80, 0x84, 0x3B, 0xC3, 0x7A, 0x04, 0x6F, 0x03,
  0xCB, 0x80, 0x9A, 0xA9, 0x5D, 0xE6, 0x3C, 0xAF, 0x90, 0x2E, 0xB7, 0xEB, 0x55, 0xE6, 0xF9, 0x10,
  0x66, 0xA2, 0x35, 0xF5, 0xB8, 0x24, 0x43, 0xA0, 0xBC, 0x74, 0xD3, 0xBA, 0x5D, 0x3C, 0x54, 0xE0,
  0xFB, 0xA7, 0xBF, 0xE6, 0xB8, 0xA4, 0xC2, 0xFB, 0xD9, 0xC0, 0x97, 0xB3, 0x1B, 0x3A, 0x6C, 0x25,
  0xDB, 0xBD, 0x77, 0x38, 0x3C, 0xB1, 0xBC, 0xC1, 0xAD, 0xA6, 0x76, 0x09, 0x3D, 0xBF, 0xC5, 0x78,
  0x3F, 0xCE, 0x77, 0x77, 0x74, 0x5D, 0xCB, 0xD8, 0x31, 0x6C, 0xC6, 0x48, 0x5A, 0xD5, 0x6D, 0x3C,
  0x3B, 0x9F, 0xC1, 0x64, 0x21, 0x34, 0xFF, 0x08, 0x7E, 0xE5, 0xE4, 0x30, 0xCB, 0x2B, 0x92, 0x8A,
  0xC9, 0xA2, 0x3C, 0xDE, 0x3A, 0xEB, 0x9D, 0x5F, 0x80, 0x04, 0x4A, 0xB6, 0xEF, 0x29, 0x1E, 0x1C,
  0x4D, 0xA7, 0x7F, 0xC1, 0x92, 0x5B, 0xDB, 0xF3, 0x1C, 0xF4, 0x7A, 0x09, 0x39, 0x11, 0x12, 0x4F,
  0xEF, 0x41, 0x2D, 0xDC, 0xEE, 0x7B, 0xF6, 0x20, 0x4A, 0x34, 0x31, 0x99, 0xFC, 0xEE, 0xA5, 0xB1,
  0xB8, 0x87, 0xA1, 0xB2, 0x7D, 0x3C, 0x1A, 0x55, 0xE4, 0x26, 0x03, 0x3C, 0x28, 0xB6, 0x51, 0x9A,
  0x6A, 0x8D, 0x72, 0x83, 0x94, 0x51, 0x87, 0x89, 0x3D, 0x63, 0xDF, 0x6C, 0xFB, 0x40, 0xC4, 0x2F,
  0xE7, 0x46, 0x90, 0xA4, 0xDD, 0x62, 0x83, 0x7D, 0x54, 0xED, 0x06, 0xC9, 0xA3, 0xCE, 0x42, 0x6E,
  0xF5, 0xAB, 0x2B, 0xC3, 0x60, 0xD4, 0xF1, 0x21, 0x0F, 0x73, 0x72, 0xB4, 0x9B, 0x03, 0x71, 0xFF,
  0xCE, 0x86, 0xA6, 0xB7, 0x71, 0xA4, 0x7C, 0xCC, 0x9B, 0xA0, 0x06, 0xD1, 0xD6, 0x1B, 0x98
};
// EGG_DATA_END

// kunci aliran: tanpa state, tergantung posisi byte (obfuscation, BUKAN enkripsi kuat)
static uint8_t eggKey(uint16_t i) {
  uint32_t x = (uint32_t)i * 2654435761u; x ^= x >> 15;
  x *= 2246822519u; x ^= x >> 13;
  return (uint8_t)(x >> 8) ^ 0x5A;
}

static bool           aboutEggOpen  = false;
static uint8_t        eggTaps       = 0;
static uint8_t        devTitleTaps  = 0;           // DEVPINS_V1: ketuk judul 7x = buka Opsi Developer (ala "nomor build" di Android)
static unsigned long  devTitleLast  = 0;
static unsigned long  eggLastTap    = 0;
static uint16_t       eggLnOff[EGG_MAX_LINES] EXT_RAM_BSS_ATTR;   // offset awal baris di EGG_BLOB
static uint8_t        eggLnLen[EGG_MAX_LINES] EXT_RAM_BSS_ATTR;
static uint16_t       eggLnCum[EGG_MAX_LINES] EXT_RAM_BSS_ATTR;   // total karakter sampai akhir baris i
static int            eggLnN        = 0;
static int            eggTotal      = 0;
static int            eggChars      = 0;         // karakter isi cerita yang sudah "diketik"
static int            eggCmdChars   = 0;         // karakter perintah yang sudah diketik
static unsigned long  eggT0         = 0;
static float          eggScroll     = 0;
static int            eggMaxScroll  = 0;
static int            eggLastY      = 0;
static bool           eggDragging   = false;
static bool           eggAuto       = true;
static uint8_t        eggBlink      = 0;

static int eggViewTop()    { return 20; }
static int eggViewBottom() { return SCR_H - BACK_H - 3 - 6; }

// pecah paragraf jadi baris sesuai lebar layar (sekali saat dibuka)
static void eggBuildLines() {
  int maxCh = (SCR_W - 16) / 6; if (maxCh < 16) maxCh = 16; if (maxCh > 120) maxCh = 120;
  eggLnN = 0; eggTotal = 0;
  for (int p = 0; p < EGG_PN && eggLnN < EGG_MAX_LINES - 1; p++) {
    char t[EGG_MAX_PARA];                                // paragraf didekode sementara (stack)
    int tl = (int)EGG_PL[p], pos = 0;
    if (tl > EGG_MAX_PARA - 1) tl = EGG_MAX_PARA - 1;
    for (int k = 0; k < tl; k++) t[k] = (char)(EGG_BLOB[EGG_PO[p] + k] ^ eggKey((uint16_t)(EGG_PO[p] + k)));
    while (pos < tl && eggLnN < EGG_MAX_LINES - 1) {
      int len = tl - pos;
      if (len > maxCh) {
        len = maxCh;
        int b = len;
        while (b > 0 && t[pos + b] != ' ') b--;      // mundur ke spasi terakhir
        if (b > 0) len = b;
      }
      eggLnOff[eggLnN] = (uint16_t)(EGG_PO[p] + pos); eggLnLen[eggLnN] = (uint8_t)len;
      eggTotal += len; eggLnCum[eggLnN] = (uint16_t)eggTotal; eggLnN++;
      pos += len;
      while (pos < tl && t[pos] == ' ') pos++;
    }
    memset(t, 0, sizeof(t));                             // hapus teks polos dari stack
    if (eggLnN < EGG_MAX_LINES) {                        // baris kosong antar paragraf
      eggLnOff[eggLnN] = 0; eggLnLen[eggLnN] = 0; eggLnCum[eggLnN] = (uint16_t)eggTotal; eggLnN++;
    }
  }
  // isi: 1 baris perintah + baris cerita + baris "exit" + baris prompt akhir
  int contentH = (eggLnN + 3) * EGG_LINE_H, viewH = eggViewBottom() - eggViewTop();
  eggMaxScroll = contentH - viewH; if (eggMaxScroll < 0) eggMaxScroll = 0;
}

static void eggOpen() {
  eggBuildLines();
  eggChars = 0; eggCmdChars = 0; eggT0 = millis(); eggScroll = 0; eggAuto = true; eggDragging = false; eggBlink = 0;
  aboutEggOpen = true; eggTaps = 0;
  needRedraw = true;
}

// hitung kemajuan ketikan dari waktu (tidak bergantung kecepatan frame)
static void eggUpdateProgress() {
  unsigned long el = millis() - eggT0;
  int cl = (int)strlen(EGG_CMD);
  unsigned long cmdMs = (unsigned long)cl * 1000UL / EGG_CMD_CPS;
  if (el < cmdMs) { eggCmdChars = (int)(el * EGG_CMD_CPS / 1000UL); eggChars = 0; return; }
  eggCmdChars = cl;
  unsigned long b = el - cmdMs;
  if (b < (unsigned long)EGG_PAUSE_MS) { eggChars = 0; return; }
  b -= EGG_PAUSE_MS;
  unsigned long n = b * EGG_CPS / 1000UL;
  eggChars = (n > (unsigned long)eggTotal) ? eggTotal : (int)n;
}

static bool eggDone() { return eggCmdChars >= (int)strlen(EGG_CMD) && eggChars >= eggTotal; }

// dipanggil tiap iterasi loop saat About terbuka (lewat aboutLoopPoll)
static void eggTick() {
  int pc = eggChars, pm = eggCmdChars;
  eggUpdateProgress();
  bool changed = (eggChars != pc) || (eggCmdChars != pm);
  if (changed && eggAuto) {                              // ikuti baris yang sedang diketik
    int bottomY;
    if (eggDone()) bottomY = (eggLnN + 3) * EGG_LINE_H;
    else { int li = 0; while (li < eggLnN - 1 && eggLnCum[li] < eggChars) li++; bottomY = (li + 2) * EGG_LINE_H; }
    int viewH = eggViewBottom() - eggViewTop();
    float want = (float)(bottomY - viewH); if (want < 0) want = 0; if (want > eggMaxScroll) want = (float)eggMaxScroll;
    eggScroll = want;
  }
  uint8_t bl = (uint8_t)((millis() / 500UL) & 1);        // kursor berkedip 2x per detik
  if (changed || bl != eggBlink) { eggBlink = bl; needRedraw = true; }
}

static void eggDraw(LGFX_Sprite& s) {
  s.fillRect(0, 0, SCR_W, SCR_H, EGG_C_BG);
  s.fillRect(0, 0, SCR_W, 16, EGG_C_BAR);                // bar judul terminal
  s.setTextSize(1); s.setTextColor(EGG_C_BARTXT);
  s.setCursor(6, 4); s.print("nyx@accretion: ~");

  int top = eggViewTop(), bot = eggViewBottom();
  s.setClipRect(0, top, SCR_W, bot - top);
  s.setTextSize(1);
  int y0 = top - (int)eggScroll;
  const int LH = EGG_LINE_H, X0 = 8;
  const int pl = (int)strlen(EGG_PROMPT), cl = (int)strlen(EGG_CMD);
  int curX = X0, curY = y0;                              // posisi kursor

  // baris 0: prompt + perintah yang sedang diketik
  s.setTextColor(EGG_C_PROMPT); s.setCursor(X0, y0 + 1); s.print(EGG_PROMPT);
  { char cb[40]; int n = eggCmdChars; if (n > cl) n = cl; if (n > (int)sizeof(cb) - 1) n = (int)sizeof(cb) - 1;
    memcpy(cb, EGG_CMD, n); cb[n] = 0;
    s.setTextColor(EGG_C_TEXT); s.print(cb);
    curX = X0 + (pl + n) * 6; curY = y0; }

  // baris cerita
  char buf[130];
  for (int i = 0; i < eggLnN; i++) {
    int ry = y0 + (i + 1) * LH;
    int len = eggLnLen[i]; if (len == 0) continue;
    int startCum = (int)eggLnCum[i] - len;
    int show = eggChars - startCum;
    if (show <= 0) continue;
    if (show > len) show = len;
    if (show > (int)sizeof(buf) - 1) show = (int)sizeof(buf) - 1;
    curX = X0 + show * 6; curY = ry;
    if (ry + LH < top || ry > bot) continue;
    for (int k = 0; k < show; k++) buf[k] = (char)(EGG_BLOB[eggLnOff[i] + k] ^ eggKey((uint16_t)(eggLnOff[i] + k)));
    buf[show] = 0;
    s.setTextColor(i >= eggLnN - 3 ? EGG_C_WARN : EGG_C_TEXT);   // paragraf penutup beraksen
    s.setCursor(X0, ry + 1); s.print(buf);
  }

  // setelah selesai: baris exit + prompt akhir
  if (eggDone()) {
    int ey = y0 + (eggLnN + 1) * LH, py = y0 + (eggLnN + 2) * LH;
    s.setTextColor(EGG_C_WARN); s.setCursor(X0, ey + 1); s.print("[process exited with code 1]");
    s.setTextColor(EGG_C_PROMPT); s.setCursor(X0, py + 1); s.print(EGG_PROMPT);
    curX = X0 + pl * 6; curY = py;
  }
  if (eggBlink || !eggDone()) s.fillRect(curX, curY + 1, 5, 8, EGG_C_PROMPT);   // kursor blok

  s.clearClipRect();
  if (eggMaxScroll > 0) {
    int trackH = bot - top;
    int thumbH = trackH * trackH / (trackH + eggMaxScroll); if (thumbH < 12) thumbH = 12;
    int thumbY = top + (int)((trackH - thumbH) * (eggScroll / (float)eggMaxScroll));
    s.fillRect(SCR_W - 3, thumbY, 2, thumbH, 0x03E0);
  }
  drawBack(s);
  drawToast(s);
}

static void eggTouch(int x, int y, bool held, bool isNew) {
  if (isNew) {
    if (isBack(x, y)) { aboutEggOpen = false; eggDragging = false; needRedraw = true; return; }
    if (!eggDone()) { eggT0 = millis() - 60000UL; eggUpdateProgress(); needRedraw = true; }   // ketuk = lewati animasi ketik
    eggAuto = false;
    eggDragging = (y >= eggViewTop() && y <= eggViewBottom());
    eggLastY = y;
    return;
  }
  if (!held) { eggDragging = false; return; }
  if (!eggDragging) return;
  int dy = eggLastY - y; eggLastY = y;
  if (dy == 0) return;
  eggScroll += (float)dy;
  if (eggScroll < 0) eggScroll = 0;
  if (eggScroll > eggMaxScroll) eggScroll = (float)eggMaxScroll;
  needRedraw = true;
}


// ---------------------------------------------------------------------
// siklus app
// ---------------------------------------------------------------------
// ---- NYXSCORE_V1: jalannya benchmark (bertahap dari aboutLoopPoll) ----
void nscCloudQueue(uint32_t, const uint32_t*, const uint32_t*, uint16_t, const char*);   // NYXSCORE_CLOUD_V1 (nyxscore_cloud_renphone.ino)
#if RP_SD_REMOTE
// LFX_SCORE_V1: semua fase Luckfox selesai.
static void nlfFinish() {
  uint32_t sw = 0, w = 0;
  for (int i = 0; i < NLF_PHASES; i++) if (!nlfNote[i]) { sw += (uint32_t)nlfW[i] * nlfSc[i]; w += nlfW[i]; }
  nlfTotal = w ? sw / w : 0;
  nlfHave = true; nscRunning = false;
  nlfSave();
  Serial.printf("[LFX-SCORE] total=%u retry=%u\n", (unsigned)nlfTotal, (unsigned)nlfRetry);
  char b[40];
  if (w) snprintf(b, sizeof b, "Luckfox Score: %u", (unsigned)nlfTotal); else snprintf(b, sizeof b, RPTR("Luckfox tidak terhubung"));
  showToast(b, 1600);
  aboutRefresh(); aboutClampScroll();
  needRedraw = true;
}
#endif
static void nscFinish() {
  uint32_t t = (30UL * nscSc[0] + 15UL * nscSc[1] + 15UL * nscSc[2] + 20UL * nscSc[3] + 20UL * nscSc[4]) / 100UL;
  nscTotal = t;
  nscNewBest = (t > nscBest);
  if (nscNewBest) nscBest = t;
  nscHave = true;
#if RP_SD_REMOTE
  nscRunning = true; nlfBegin();                // LFX_SCORE_V1: lanjut ke fase Luckfox, kartu tetap "berjalan"
#else
  nscRunning = false;
#endif
  nscSave();
  Serial.printf("[NYX-SCORE] total=%u cpu=%u(%u) fpu=%u(%u) ram=%u(%u) psram=%u(%u) gfx=%u(%u) mhz=%u profil=%s\n",
    (unsigned)t, (unsigned)nscSc[0], (unsigned)nscRaw[0], (unsigned)nscSc[1], (unsigned)nscRaw[1],
    (unsigned)nscSc[2], (unsigned)nscRaw[2], (unsigned)nscSc[3], (unsigned)nscRaw[3],
    (unsigned)nscSc[4], (unsigned)nscRaw[4], (unsigned)nscMHz, rpLibsProfileName());
  nscCloudQueue(t, nscSc, nscRaw, nscMHz, rpLibsProfileName());   // NYXSCORE_CLOUD_V1: kirim ke Supabase (no-op kalau tak dikonfigurasi)
  char b[40]; snprintf(b, sizeof b, "Nyx Score: %u", (unsigned)t);
  showToast(b, 1600);
  aboutRefresh(); aboutClampScroll();
  needRedraw = true;
}
static void nscStart() {
  if (nscRunning) return;
  nscRunning = true; nscPhase = 0; nscNewBest = false; nscHave = false;
  memset(nscRaw, 0, sizeof nscRaw); memset(nscSc, 0, sizeof nscSc);
  nscMHz = (uint16_t)ESP.getCpuFreqMHz();
  nscLastEnd = millis();
  uiBoostKick();
  needRedraw = true;
}
static void nscCancel() {
  nscRunning = false;
  nscLoad();                                   // kembalikan hasil lama dari NVS
#if RP_SD_REMOTE
  nlfAbort(); nlfLoad();                       // LFX_SCORE_V1
#endif
  needRedraw = true;
}
static void nscStep() {
  if ((long)(millis() - nscLastEnd) < 90L) return;   // beri 1 frame untuk menggambar progres
  uiBoostKick();
  int ph = nscPhase;
#if RP_SD_REMOTE
  if (ph >= NSC_PHASES) {                      // LFX_SCORE_V1: fase Luckfox
    if (nlfStep((uint8_t)(ph - NSC_PHASES))) nscPhase = (uint8_t)(ph + 1);
    nscLastEnd = millis(); needRedraw = true;
    if (nscPhase >= NSC_ALL_PHASES) nlfFinish();
    return;
  }
#endif
  uint32_t v = 0;
  switch (ph) {
    case 0: v = nscTestCpu(); break;
    case 1: v = nscTestFpu(); break;
    case 2: v = nscTestRam(); break;
    case 3: v = nscTestPsram(); break;
    default: v = nscTestGfx(); break;
  }
  nscRaw[ph] = v;
  nscSc[ph] = nscScoreOf(v, nscRefOf(ph));
  nscPhase = (uint8_t)(ph + 1);
  nscLastEnd = millis();
  needRedraw = true;
  if (nscPhase >= NSC_PHASES) nscFinish();
}

static bool aboutOld = false;   // LVABT_V1
bool aboutLvOn() { return !aboutOld; }
void aboutEnter() {
  aboutOld = false;
  nscLoad(); nscRunning = false; nscNewBest = false; nscTapCand = false;   // NYXSCORE_V1
#if RP_SD_REMOTE
  nlfLoad();                                                                // LFX_SCORE_V1
#endif
  aboutEggOpen = false; eggTaps = 0; eggDragging = false;   // EGG_ABOUT_V1
  aboutScroll = 0;
  aboutDragging = false; aboutGlide = false; aboutVel = 0;
  aboutRefresh();
  aboutClampScroll();
  aboutLastPoll = millis();
}

void aboutExit() {
  nscRunning = false; nscTapCand = false;   // NYXSCORE_V1
#if RP_SD_REMOTE
  nlfAbort();                               // LFX_SCORE_V1
#endif
  aboutDragging = false; aboutGlide = false; aboutVel = 0;
}

// dipanggil dari loop() phone.ino -- momentum scroll + refresh angka live tiap 1 detik
void aboutLoopPoll() {
  if (aboutEggOpen) { eggTick(); return; }                 // EGG_ABOUT_V1
  if (nscRunning) { nscStep(); return; }                   // NYXSCORE_V1
  unsigned long now = millis();

  if (aboutGlide) {                                        // scroll meluncur setelah jari diangkat
    unsigned long dt = now - aboutGlideT;
    if (dt > 0) {
      if (dt > 50) dt = 50;                                // loop lambat jangan bikin lompatan besar
      aboutGlideT = now;
      float before = aboutScroll + aboutVel * (float)dt;
      aboutScroll = before;
      aboutClampScroll();
      if (aboutScroll != before) aboutVel = 0;             // mentok di ujung
      float f = 1.0f - 0.0045f * (float)dt; if (f < 0) f = 0;
      aboutVel *= f;
      if (fabsf(aboutVel) < 0.02f) { aboutGlide = false; aboutVel = 0; }
      needRedraw = true;
    }
  }

  if (now - aboutLastPoll < 1000UL) return;
  aboutLastPoll = now;
  if (aboutDragging || aboutGlide) return;                 // jangan ganggu scroll yang sedang berjalan
  aboutRefresh();
  aboutClampScroll();
  needRedraw = true;
}

// ---------------------------------------------------------------------
// gambar
// ---------------------------------------------------------------------
static uint16_t aboutPanelCol() { return blend565(T().bg, T().surface2, 200); }

// satu baris di dalam panel; yy = y layar atas baris, px/pw = panel
static void aboutDrawRow(LGFX_Sprite& s, int k, int yy, int px, int pw) {
  const AboutRow& r = aboutRows[k];
  int xl = px + ABOUT_PAD, xr = px + pw - ABOUT_PAD;
  s.setTextSize(1);
  if (r.t == AB_KV) {
    s.setTextColor(T().subtext);
    s.setCursor(xl, yy + 7); s.print(r.k);
    s.setTextColor(T().text);
    if (r.ln == 0) {
      int w = (int)strlen(r.v) * 6;
      s.setCursor(xr - w, yy + 7); s.print(r.v);
    } else {                                               // nilai panjang: turun ke baris di bawah kunci
      int cpl = aboutInnerW() / 6; if (cpl < 8) cpl = 8;
      int vl = (int)strlen(r.v);
      char t[ABOUT_VAL_LEN + 1];
      for (int l = 0; l < (int)r.ln; l++) {
        int st = l * cpl, n = vl - st;
        if (n <= 0) break;
        if (n > cpl) n = cpl;
        memcpy(t, r.v + st, n); t[n] = 0;
        s.setCursor(xl, yy + 18 + l * 11); s.print(t);
      }
    }
  } else {                                                 // AB_BAR / AB_LEVEL
    s.setTextColor(T().subtext);
    s.setCursor(xl, yy + 6); s.print(r.k);
    s.setTextColor(T().text);
    int w = (int)strlen(r.v) * 6;
    s.setCursor(xr - w, yy + 6); s.print(r.v);

    uint16_t col;
    if (r.t == AB_BAR) col = (r.pct >= 90) ? T().danger : (r.pct >= 75 ? ABOUT_C_WARN : T().accent);
    else               col = battCharging ? T().good : (r.pct <= 15 ? T().danger : (r.pct <= 30 ? ABOUT_C_WARN : T().good));
    int bw = xr - xl, by = yy + 20;
    nyxAaRR(s, xl, by, bw, 6, 3, blend565(aboutPanelCol(), T().text, 36));
    int fw = bw * (int)r.pct / 100;
    if (r.pct > 0 && fw < 6) fw = 6;
    if (fw > 0) nyxAaRR(s, xl, by, fw, 6, 3, col);
  }
}

// ---- NYXSCORE_V1: kartu skor (ketuk = mulai / berhenti) ----
static void nscDrawCard(LGFX_Sprite& s, int px, int cy, int pw, int top, int bot) {
  if (cy + NSC_CARD_H_INT <= top || cy >= bot) return;
  const uint16_t panel = aboutPanelCol();
  const uint16_t ac  = (uint16_t)(RP_PERF ? (uint16_t)RP_PERF_COL  : (uint16_t)T().accent);
  const uint16_t ac2 = (uint16_t)(RP_PERF ? (uint16_t)RP_PERF_COL2 : (uint16_t)T().accent2);
  const int x0 = px + ABOUT_PAD, iw = pw - 2 * ABOUT_PAD;
  char t[40];
  glassRR(s, px, cy, pw, NSC_CARD_H_INT, 10, blend565(panel, ac, 22));

  s.setTextSize(1); s.setTextColor(ac);
  s.setCursor(x0, cy + 10); s.print("NYX SCORE");

  const char* bl = nscRunning ? RPTR("Henti") : (nscHave ? RPTR("Ulangi") : RPTR("Mulai"));
  int bw = (int)strlen(bl) * 6 + 22;
  int bx = px + pw - ABOUT_PAD - bw, by = cy + 6;
  nyxAaRR(s, bx, by, bw, 16, 8, blend565(panel, ac, nscRunning ? 110 : 70));
  s.setTextColor(ac); s.setCursor(bx + 11, by + 4); s.print(bl);

  if (nscRunning) {
    snprintf(t, sizeof t, "%d/%d", (int)nscPhase + 1 > NSC_ALL_PHASES ? NSC_ALL_PHASES : (int)nscPhase + 1, NSC_ALL_PHASES);
    s.setTextSize(NSC_ALL_PHASES > 9 ? 2 : 3); s.setTextColor(ac2);   // LFX_SCORE_V1: "11/11" tidak muat di ukuran 3
    s.setCursor(x0, cy + (NSC_ALL_PHASES > 9 ? 30 : 26)); s.print(t);
  } else if (nscHave) {
    snprintf(t, sizeof t, "%u", (unsigned)nscTotal);
    s.setTextSize(3); s.setTextColor(T().text);
    s.setCursor(x0, cy + 26); s.print(t);
  } else {
    s.setTextSize(3); s.setTextColor(T().subtext);
    s.setCursor(x0, cy + 26); s.print("----");
  }
  int x1 = x0 + 4 * 18 + 16;
  s.setTextSize(1);
  s.setTextColor(T().subtext);
  snprintf(t, sizeof t, "%s %u", RPTR("Terbaik"), (unsigned)nscBest);
  s.setCursor(x1, cy + 32); s.print(t);
  if (nscNewBest && nscHave && !nscRunning) { s.setTextColor(T().good); s.setCursor(x1, cy + 46); s.print(RPTR("Rekor baru!")); }
  else if (nscHave && !nscRunning) { snprintf(t, sizeof t, "%u MHz", (unsigned)nscMHz); s.setCursor(x1, cy + 46); s.print(t); }
  else if (nscRunning && (int)nscPhase >= NSC_PHASES) { s.setTextColor(ac2); s.setCursor(x1, cy + 46); s.print("Luckfox"); }   // LFX_SCORE_V1

  static const char* const lab[5] = { "CPU", "FPU", "RAM", "PSRAM", "GFX" };
  const int gap = 6, cw = (iw - 4 * gap) / 5;
  for (int i = 0; i < 5; i++) {
    int cx0 = x0 + i * (cw + gap);
    bool done = nscHave || (nscRunning && i < (int)nscPhase);
    bool cur  = nscRunning && i == (int)nscPhase;
    s.setTextColor(cur ? ac2 : T().subtext);
    int lw = (int)strlen(lab[i]) * 6;
    s.setCursor(cx0 + (cw - lw) / 2, cy + 58); s.print(lab[i]);
    nyxAaRR(s, cx0, cy + 69, cw, 6, 3, blend565(panel, T().text, 36));
    if (done) {
      int fw = cw * (int)(nscSc[i] > 2000 ? 2000 : nscSc[i]) / 2000;
      if (fw < 6) fw = 6;
      nyxAaRR(s, cx0, cy + 69, fw, 6, 3, ac);
      snprintf(t, sizeof t, "%u", (unsigned)nscSc[i]);
      s.setTextColor(T().text);
      s.setCursor(cx0 + (cw - (int)strlen(t) * 6) / 2, cy + 79); s.print(t);
    } else if (cur) {
      nyxAaRR(s, cx0, cy + 69, cw / 3 < 6 ? 6 : cw / 3, 6, 3, ac2);
    }
  }
}

void drawAbout(LGFX_Sprite& s) {
  if (aboutLvOn() && lvtCompose(s, SCR_ABOUT)) return;   // LVABT_V1
  if (aboutEggOpen) { eggDraw(s); return; }                // EGG_ABOUT_V1
  glassBackdrop(s);
  drawStatusBar(s); UiSmooth _f(s);
  iosTitle(s, 8, ABOUT_TITLE_Y, RPTR("About Phone"));

  const int top = aboutViewTop(), bot = aboutViewBottom();
  const int px = 8, pw = SCR_W - 16;
  const int y0 = top - (int)aboutScroll;                   // y layar untuk konten relatif 0
  const uint16_t panel = aboutPanelCol();

  s.setClipRect(0, top, SCR_W, bot - top);                 // supaya tidak menimpa judul / tombol Kembali
  _f.size(1);

  // ---- kartu identitas (ketuk 7x = cerita tersembunyi) ----
  if (y0 + ABOUT_HERO_H > top && y0 < bot) {
    int hx = px, hy = y0, hw = pw, hh = ABOUT_HERO_H;
    glassRR(s, hx, hy, hw, hh, 12, blend565(panel, (RP_PERF ? (uint16_t)RP_PERF_COL : (uint16_t)T().accent), 30));   // LIBS_PERF_UI_V1

    // logo kecil: cakram accretion (lingkaran gelap + cincin aksen)
    int lr = 20, lx = hx + 12 + lr, ly = hy + hh / 2;
    if (ownerHasAvatar()) {
      ownerDrawAvatar(s, lx, ly, lr + 4);                  // foto pemilik menggantikan logo
    } else {
      nyxAaCircle(s, lx, ly, lr, T().bg);
      nyxAaCircleRing(s, lx, ly, lr, T().accent);
      nyxAaCircleRing(s, lx, ly, lr - 4, T().accent2);
      nyxAaCircle(s, lx, ly, 7, T().bg);
      s.fillEllipse(lx, ly, lr + 5, 4, T().accent);        // cincin miring
      nyxAaCircle(s, lx, ly, 5, T().bg);
    }
    if (creatorIsMe()) {                                   // CREATOR_BADGE_V1: ikon dari icon pack aktif
      int bx = lx + lr - 3, by = ly + lr - 3, br = 10;
      nyxAaCircle(s, bx, by, br + 2, blend565(panel, T().accent, 30));   // cincin pemisah dari kartu
      nyxAaCircle(s, bx, by, br, T().accent);
      nyxIconDraw(s, RP_CREATOR_SYM, bx, by, 7, T().bg);
    }

    int tx = lx + lr + 14;
    bool big = (tx + (int)strlen(ABOUT_DEVICE_NAME) * 12 <= hx + hw - 8);   // portrait sempit: pakai huruf kecil tebal
    int l2;
    if (big) {
      _f.size(2); s.setTextColor(T().text);
      s.setCursor(tx, hy + 12); s.print(ABOUT_DEVICE_NAME);
      _f.size(1);
      l2 = hy + 36;
    } else {
      uiText(s, tx, hy + 14, ABOUT_DEVICE_NAME, T().text, false, true);
      l2 = hy + 32;
    }
    s.setTextColor(T().accent);
    s.setCursor(tx, l2); s.print(ABOUT_OS_NAME);
    s.setTextColor(T().subtext);
    s.print("  ");
    { char vl[16]; otaVersionLabel(vl, sizeof(vl)); s.print(vl); }
    s.setCursor(tx, l2 + 14); s.print(RP_BOARD_NAME);
#if RP_LIBS_PROFILE == 2   // LIBS_PERF_UI_V1: pil "HI-PERF" di kartu identitas
    { const char* pt = "HI-PERF"; int pwid = (int)strlen(pt) * 6 + 26; int pxx = hx + hw - 8 - pwid, pyy = hy + hh - 20;
      nyxAaRR(s, pxx, pyy, pwid, 14, 7, blend565(panel, RP_PERF_COL, 70));
      nyxIconDraw(s, RP_PERF_SYM, pxx + 9, pyy + 7, 5, RP_PERF_COL2);
      s.setTextColor(RP_PERF_COL); s.setCursor(pxx + 19, pyy + 3); s.print(pt); }
#endif
  }

  // ---- tiga petak ringkasan ----
  {
    int ty = y0 + ABOUT_HERO_H + ABOUT_TILE_GAP;
    if (ty + ABOUT_TILE_H > top && ty < bot) {
      int tw = (pw - 2 * ABOUT_TILE_GAP) / 3;
      const char* lab[3] = { RPTR("Baterai"), RPTR("RAM bebas"), RPTR("Suhu") };
      for (int i = 0; i < 3; i++) {
        int tx0 = px + i * (tw + ABOUT_TILE_GAP);
        nyxAaRR(s, tx0, ty, tw, ABOUT_TILE_H, 10, panel);
        int vw = (int)strlen(aboutTileV[i]) * 12;
        _f.size(2); s.setTextColor(aboutTileC[i]);
        s.setCursor(tx0 + (tw - vw) / 2, ty + 6); s.print(aboutTileV[i]);
        int lw = (int)strlen(lab[i]) * 6;
        _f.size(1); s.setTextColor(T().subtext);
        s.setCursor(tx0 + (tw - lw) / 2, ty + 28); s.print(lab[i]);
      }
    }
  }

  nscDrawCard(s, px, y0 + ABOUT_HERO_H + ABOUT_TILE_GAP + ABOUT_TILE_H + ABOUT_TILE_GAP, pw, top, bot);   // NYXSCORE_V1

  // ---- bagian info: judul kecil + satu panel per bagian ----
  {
    int ry = y0 + aboutRowsStart();
    int i = 0;
    aboutVerH = 0;                                          // DEVPINS_V2
    while (i < aboutRowN) {
      if (aboutRows[i].t != AB_HEAD) { i++; continue; }    // pengaman; baris pertama selalu judul
      int j = i + 1, gh = 0;
      while (j < aboutRowN && aboutRows[j].t != AB_HEAD) { gh += aboutRowH(j); j++; }

      if (ry + ABOUT_HEAD_H > top && ry < bot) {           // judul bagian (huruf besar, warna aksen)
        char up[ABOUT_KEY_LEN];
        int n = 0;
        for (; aboutRows[i].k[n] && n < ABOUT_KEY_LEN - 1; n++) {
          char ch = aboutRows[i].k[n];
          up[n] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 32) : ch;
        }
        up[n] = 0;
        _f.size(1); s.setTextColor(T().accent);
        s.setCursor(px + 6, ry + 12); s.print(up);
      }
      int gy = ry + ABOUT_HEAD_H;
      // DEVPINS_V3: area ketuk = seluruh bagian "Perangkat Lunak" (judul + baris) +6 px atas/bawah, bukan satu baris tipis
      if (aboutVerIdx > i && aboutVerIdx < j) { aboutVerY = ry - 6; aboutVerH = ABOUT_HEAD_H + gh + 12; }
      if (gh > 0 && gy + gh > top && gy < bot) {
        glassRR(s, px, gy, pw, gh, 10, panel);
        int yy = gy;
        for (int k = i + 1; k < j; k++) {
          int rh = aboutRowH(k);
          if (yy + rh > top && yy < bot) {
            aboutDrawRow(s, k, yy, px, pw);
            if (k < j - 1) s.drawFastHLine(px + ABOUT_PAD, yy + rh - 1, pw - 2 * ABOUT_PAD, T().divider);
          }
          yy += rh;
        }
      }
      ry = gy + gh;
      i = j;
    }
  }
  s.clearClipRect();

  // scrollbar tipis kalau konten lebih panjang dari area tampil
  if (aboutMaxScroll > 0) {
    int trackH = bot - top;
    int thumbH = trackH * trackH / (trackH + aboutMaxScroll); if (thumbH < 12) thumbH = 12;
    int thumbY = top + (int)((trackH - thumbH) * (aboutScroll / (float)aboutMaxScroll));
    nyxAaRR(s, SCR_W - 4, thumbY, 2, thumbH, 1, blend565(T().bg, T().text, 90));
  }

  _f.done(), drawBack(s);
  drawToast(s);
}

// ---------------------------------------------------------------------
// sentuh: Kembali + drag-scroll dengan momentum + ketuk judul = ke atas
// ---------------------------------------------------------------------
void aboutTouch(int x, int y, bool held, bool isNew) {
  if (lvtUse() && aboutLvOn()) return;   // LVABT_V1
  if (aboutEggOpen) { eggTouch(x, y, held, isNew); return; }   // EGG_ABOUT_V1
  unsigned long now = millis();
  int top = aboutViewTop(), bot = aboutViewBottom();

  if (isNew) {
    aboutGlide = false; aboutVel = 0;                      // sentuhan baru menghentikan luncuran
    if (isBack(x, y)) { navBack(); return; }
    if (y >= 8 && y < top) {                               // ketuk area judul -> kembali ke atas (DEVPINS_V2: dilebarkan dari y>=20)
      if (now - devTitleLast > 1500UL) devTitleTaps = 0;   // DEVPINS_V1
      devTitleLast = now;
      if (++devTitleTaps >= 7) { devTitleTaps = 0; devoptUnlock(); return; }
      if (devTitleTaps >= 3) {                             // DEVPINS_V2: umpan balik hitung mundur ala "Build number"
        char b[32]; snprintf(b, sizeof b, RPTR("Opsi Developer: %d lagi"), 7 - devTitleTaps);
        showToast(b, 900);
      }
      aboutScroll = 0; aboutDragging = false; needRedraw = true;
      return;
    }
    // EGG_ABOUT_V1: 7x ketuk kartu identitas -> cerita tersembunyi
    int hy = top - (int)aboutScroll;
    if (y >= top && y <= bot && y >= hy && y <= hy + ABOUT_HERO_H) {
      if (now - eggLastTap > 1500UL) eggTaps = 0;
      eggLastTap = now;
      if (++eggTaps >= 7) { eggOpen(); return; }
    }
    { int cy0 = top - (int)aboutScroll + ABOUT_HERO_H + ABOUT_TILE_GAP + ABOUT_TILE_H + ABOUT_TILE_GAP;   // NYXSCORE_V1: ketuk kartu = mulai/henti
      nscTapCand = (y >= top && y <= bot && y >= cy0 && y < cy0 + NSC_CARD_H); nscDownY = y; }
    aboutDragging = (y >= top && y <= bot);
    aboutLastY = y;
    aboutLastMs = now;
    return;
  }

  if (!held) {                                             // jari diangkat
    if (nscTapCand) {                                      // NYXSCORE_V1
      nscTapCand = false;
      if (abs(aboutLastY - nscDownY) < 8) { if (nscRunning) nscCancel(); else nscStart(); needRedraw = true; }
    }
    if (aboutDragging) {
      aboutDragging = false;
      if (now - aboutLastMs < 90UL && fabsf(aboutVel) > 0.05f && aboutMaxScroll > 0) {
        if (aboutVel > 3.0f) aboutVel = 3.0f;
        if (aboutVel < -3.0f) aboutVel = -3.0f;
        aboutGlide = true; aboutGlideT = now;
      } else {
        aboutVel = 0;
      }
    }
    return;
  }
  if (!aboutDragging) return;

  int dy = aboutLastY - y;
  aboutLastY = y;
  if (dy == 0) return;
  unsigned long dt = now - aboutLastMs; if (dt < 1) dt = 1;
  aboutLastMs = now;
  aboutVel = aboutVel * 0.5f + ((float)dy / (float)dt) * 0.5f;   // kecepatan dirata-rata, px per ms
  aboutScroll += (float)dy;
  aboutClampScroll();
  needRedraw = true;
}
