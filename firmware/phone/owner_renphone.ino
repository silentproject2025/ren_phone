// =====================================================================
// owner_renphone.ino -- PROFIL PEMILIK (foto + nama) untuk Accretion Phone / NyxOS
// =====================================================================
// Seperti HP modern: kartu pemilik (foto bulat + nama) di paling atas Pengaturan.
// Ketuk kartunya -> layar "Profil" (SCR_OWNER), isinya:
//   * Pilih foto dari SD  -> membuka Galeri dalam MODE PILIH; ketuk satu foto,
//                            selesai (balik otomatis ke Profil).
//   * Ubah nama           -> keyboard layar (ketuk di luar keyboard = simpan).
//   * Hapus foto          -> ketuk 2x.
// Foto juga bisa dijadikan profil dari File Explorer: buka gambarnya (terbuka di
// Galeri), lalu ketuk tombol "Profil" di bar bawah viewer.
// Upload lewat web File Manager tetap bisa (taruh gambar di SD, lalu pilih seperti biasa).
//
// CARA KERJA FOTO:
//   * Gambar (JPG / PNG / BMP) dipotong persegi dari tengah dan diperkecil jadi
//     72x72 memakai generator thumbnail Galeri (galGenerate) -- JPEG didecode
//     berskala 1/8..1/2, jadi cepat dan hemat RAM.
//   * Hasilnya (RGB565, ±10 KB) disimpan di DUA tempat: flash internal FFat
//     (/owner_avatar.bin, tetap ada walau SD dicabut) dan SD (/.owner/avatar.bin).
//   * Tampil sebagai lingkaran lewat ownerDrawAvatar() -- diskala nearest-neighbor
//     per baris, tanpa alokasi heap.
//   * Buffer foto 1x di PSRAM (±10 KB), RAM internal tidak tersentuh.
//   * Nama disimpan di NVS (namespace "nyxowner"), maks 20 karakter.
//
// ATURAN PROYEK YANG DIIKUTI:
//   - Fungsi publik hanya menerima tipe primitif / LGFX_Sprite& (bug prototype arduino-cli).
//   - File ini harus dibangun SETELAH gallery_renphone.ino (urutan alfabetis Arduino
//     sudah menjamin: g < o) karena memakai galGenerate()/galKindOf().
//   - Deklarasi maju fungsi publik ada di phone.ino (dipasang apply_owner_patch.py).
// =====================================================================

#define OWNER_AV           GAL_THUMB          // 72 -- sama dgn thumbnail Galeri
#define OWNER_AV_PX        (OWNER_AV * OWNER_AV)
#define OWNER_AV_BYTES     (OWNER_AV_PX * 2)
#define OWNER_NAME_MAX     20
#define OWNER_DEFAULT_NAME "Pemilik"
#define OWNER_SD_DIR       "/.owner"
#define OWNER_SD_FILE      "/.owner/avatar.bin"
#define OWNER_FF_FILE      "/owner_avatar.bin"
#define OWNER_MAX_R        60

static uint16_t* ownerAv        = nullptr;     // PSRAM, OWNER_AV x OWNER_AV RGB565
static bool      ownerHasAv     = false;
static bool      ownerLoaded    = false;
static char      ownerNameBuf[OWNER_NAME_MAX + 1] = OWNER_DEFAULT_NAME;
static String    ownerNameEdit;                // hanya terisi saat mengetik
static bool      ownerEditing   = false;
static String    ownerUserEdit;                // username publik, hanya terisi saat mengetik
static bool      ownerUserEditing = false;
static bool      ownerPickMode  = false;       // true selagi Galeri dibuka utk memilih foto profil
static bool      ownerPickDone  = false;       // foto sudah dipilih -> tutup Galeri di loop berikutnya
static unsigned long ownerDelArmUntil = 0;

// OWNER-V2 ------------------------------------------------------------------
// Bingkai foto + statistik pemakaian. Semua disimpan di NVS "nyxowner".
#include "esp_timer.h"
#define OWNER_PAL_N     10        // 0 = warna aksen tema, 1..9 = warna tetap
#define OWNER_STYLE_N   5
#define OWNER_STAT_MAX  64        // indeks = nilai enum Screen (enum hanya bertambah di akhir -> stabil)
#define OWN_RGB(r,g,b) ((uint16_t)((((r)&0xF8)<<8)|(((g)&0xFC)<<3)|((b)>>3)))
static const uint16_t ownerPal[OWNER_PAL_N - 1] = {
  OWN_RGB(255,95,87), OWN_RGB(255,159,10), OWN_RGB(255,214,10), OWN_RGB(48,209,88), OWN_RGB(100,210,255),
  OWN_RGB(10,132,255), OWN_RGB(191,90,242), OWN_RGB(255,105,180), OWN_RGB(240,240,240) };
static const char* const ownerStyleName[OWNER_STYLE_N] = { "Tipis", "Solid", "Ganda", "Titik", "Pelangi" };

static uint8_t  ownerFrameStyle = 0;
static uint8_t  ownerFrameCol   = 0;
static int      ownerView       = 0;        // 0 utama, 1 bingkai & warna, 2 statistik
static unsigned long ownerStatArmUntil = 0;

static uint32_t ownerCnt[OWNER_STAT_MAX] EXT_RAM_BSS_ATTR;   // berapa kali tiap app dibuka (per nilai enum Screen)
static uint32_t ownerUpBase = 0;            // total detik aktif sebelum boot ini
static bool     ownerStatLoaded = false;
static bool     ownerStatDirty  = false;
static unsigned long ownerStatLastSave = 0;

static uint32_t ownerSessionSec() { return (uint32_t)(esp_timer_get_time() / 1000000ULL); }
static uint32_t ownerUpTotal()    { return ownerUpBase + ownerSessionSec(); }

static void ownerStatsEnsure() {
  if (ownerStatLoaded) return;
  ownerStatLoaded = true;
  memset(ownerCnt, 0, sizeof(ownerCnt));
  Preferences pr; pr.begin("nyxowner", true);
  ownerUpBase = pr.getUInt("upsec", 0);
  if (pr.getBytesLength("cnt") == sizeof(ownerCnt)) pr.getBytes("cnt", ownerCnt, sizeof(ownerCnt));
  pr.end();
}

static void ownerStatsSave() {
  Preferences pr;
  if (!pr.begin("nyxowner", false)) return;
  pr.putUInt("upsec", ownerUpTotal());
  pr.putBytes("cnt", ownerCnt, sizeof(ownerCnt));
  pr.end();
  ownerStatDirty = false;
  ownerStatLastSave = millis();
}

// Dipanggil dari navPush() tiap app dibuka (hook di phone.ino).
void ownerStatsOpen(int id) {
  if (id <= 0 || id >= OWNER_STAT_MAX || id == (int)SCR_OWNER) return;
  ownerStatsEnsure();
  ownerCnt[id]++;
  ownerStatDirty = true;
}

// Dipanggil tiap putaran loop() lewat ownerLoopPoll() -- hanya cek waktu, menulis NVS paling sering 2x/menit.
static void ownerStatsTick() {
  ownerStatsEnsure();
  Screen sc = curScreen();
  if (sc == SCR_NES || sc == SCR_DOOM) return;               // jangan menulis flash saat emulator/game berat jalan
  unsigned long now = millis();
  if ((ownerStatDirty && now - ownerStatLastSave > 30000UL) || now - ownerStatLastSave > 300000UL) ownerStatsSave();
}

static void ownerFrameSave() {
  Preferences pr;
  if (!pr.begin("nyxowner", false)) return;
  pr.putUChar("fstyle", ownerFrameStyle);
  pr.putUChar("fcol", ownerFrameCol);
  pr.end();
}

static uint16_t ownerFrameColor() {
  if (ownerFrameCol == 0 || ownerFrameCol >= OWNER_PAL_N) return T().accent;
  return ownerPal[ownerFrameCol - 1];
}

static uint16_t ownerHue565(int deg) {
  deg %= 360; if (deg < 0) deg += 360;
  int sec = deg / 60, f = (deg % 60) * 255 / 60, r, g, b;
  switch (sec) {
    case 0: r = 255;     g = f;       b = 0;       break;
    case 1: r = 255 - f; g = 255;     b = 0;       break;
    case 2: r = 0;       g = 255;     b = f;       break;
    case 3: r = 0;       g = 255 - f; b = 255;     break;
    case 4: r = f;       g = 0;       b = 255;     break;
    default: r = 255;    g = 0;       b = 255 - f; break;
  }
  return OWN_RGB(r, g, b);
}

// Bingkai digambar DI DALAM jari-jari r (ukuran total avatar tidak berubah di Pengaturan/About).
static void ownerDrawFrame(LGFX_Sprite& s, int cx, int cy, int r) {
  uint16_t col = ownerFrameColor();
  int t = (r >= 40) ? 3 : (r >= 24 ? 2 : 1);
  switch (ownerFrameStyle) {
    case 1:                                                    // Solid
      for (int i = 0; i < t; i++) nyxAaCircleRing(s, cx, cy, r - i, col);
      break;
    case 2:                                                    // Ganda: cincin tebal + cincin tipis di dalam
      nyxAaCircleRing(s, cx, cy, r, col); nyxAaCircleRing(s, cx, cy, r - 1, col);
      if (r >= 16) nyxAaCircleRing(s, cx, cy, r - t - 3, blend565(T().bg, col, 200));
      break;
    case 3: {                                                  // Titik
      int n = r * 9 / 10; if (n < 14) n = 14; if (n > 40) n = 40;
      int dr = (r >= 30) ? 2 : 1;
      for (int i = 0; i < n; i++) {
        float a = 6.2831853f * (float)i / (float)n;
        nyxAaCircle(s, cx + (int)lroundf(cosf(a) * (r - 2)), cy + (int)lroundf(sinf(a) * (r - 2)), dr, col);
      }
      break;
    }
    case 4: {                                                  // Pelangi (abaikan pilihan warna)
      int n = r * 5; if (n < 48) n = 48; if (n > 130) n = 130;
      for (int i = 0; i < n; i++) {
        float a = 6.2831853f * (float)i / (float)n;
        nyxAaCircle(s, cx + (int)lroundf(cosf(a) * (r - 1)), cy + (int)lroundf(sinf(a) * (r - 1)), 1,
                     ownerHue565(i * 360 / n));
      }
      break;
    }
    default:                                                   // Tipis (gaya lama)
      nyxAaCircleRing(s, cx, cy, r, blend565(T().bg, T().text, 70));
  }
}
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------
// penyimpanan
// ---------------------------------------------------------------------
static bool ownerAllocBuf() {
  if (ownerAv) return true;
  ownerAv = (uint16_t*)heap_caps_malloc(OWNER_AV_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return ownerAv != nullptr;
}

static bool ownerReadFrom(fs::FS& fsys, const char* path) {
  File f = fsys.open(path, FILE_READ);
  if (!f) return false;
  uint8_t h[4];
  bool ok = (f.read(h, 4) == 4) && h[0] == 'N' && h[1] == 'A' && h[2] == 1 && h[3] == (uint8_t)OWNER_AV
            && (size_t)f.size() == (size_t)(4 + OWNER_AV_BYTES);
  if (ok) ok = (f.read((uint8_t*)ownerAv, OWNER_AV_BYTES) == (int)OWNER_AV_BYTES);
  f.close();
  return ok;
}

static void ownerWriteTo(fs::FS& fsys, const char* path) {
  File f = fsys.open(path, FILE_WRITE);
  if (!f) return;
  uint8_t h[4] = { 'N', 'A', 1, (uint8_t)OWNER_AV };
  f.write(h, 4);
  f.write((const uint8_t*)ownerAv, OWNER_AV_BYTES);
  f.close();
}

static void ownerEnsureLoaded() {
  if (ownerLoaded) return;
  ownerLoaded = true;
  Preferences p; p.begin("nyxowner", true);
  String n = p.getString("name", "");
  ownerFrameStyle = p.getUChar("fstyle", 0);
  ownerFrameCol   = p.getUChar("fcol", 0);
  if (ownerFrameStyle >= OWNER_STYLE_N) ownerFrameStyle = 0;
  if (ownerFrameCol >= OWNER_PAL_N) ownerFrameCol = 0;
  p.end();
  if (n.length() > 0) { strncpy(ownerNameBuf, n.c_str(), OWNER_NAME_MAX); ownerNameBuf[OWNER_NAME_MAX] = 0; }
  if (!ownerAllocBuf()) return;
  if (ffatReady && ownerReadFrom(FFat, OWNER_FF_FILE)) ownerHasAv = true;           // flash dulu: cepat & tidak tergantung SD
  else if (sdReady && ownerReadFrom(SD_MMC, OWNER_SD_FILE)) ownerHasAv = true;
}

static void ownerSaveAvatar() {
  if (!ownerAv || !ownerHasAv) return;
  if (ffatReady) ownerWriteTo(FFat, OWNER_FF_FILE);
  if (sdReady) { SD_MMC.mkdir(OWNER_SD_DIR); ownerWriteTo(SD_MMC, OWNER_SD_FILE); }
}

static void ownerClearAvatar() {
  ownerHasAv = false;
  avatarOwnerChanged(false);                               // AVATAR-NET: hapus juga di database (dan jangan dipulihkan lagi)
  if (ffatReady && FFat.exists(OWNER_FF_FILE)) FFat.remove(OWNER_FF_FILE);
  if (sdReady && SD_MMC.exists(OWNER_SD_FILE)) SD_MMC.remove(OWNER_SD_FILE);
}

// ---------------------------------------------------------------------
// API publik (dipakai Pengaturan, About Phone, Galeri)
// ---------------------------------------------------------------------
bool ownerHasAvatar() { ownerEnsureLoaded(); return ownerHasAv; }

const char* ownerName() { ownerEnsureLoaded(); return ownerNameBuf; }

// AVATAR-NET (avatar_renphone.ino): salin / pasang piksel mentah (72x72 RGB565 = OWNER_AV_BYTES). Pasang TIDAK memicu unggah ulang.
bool ownerAvatarCopy(uint8_t* out) {
  ownerEnsureLoaded();
  if (!ownerHasAv || !ownerAv || !out) return false;
  memcpy(out, ownerAv, OWNER_AV_BYTES);
  return true;
}
bool ownerAvatarSetRaw(const uint8_t* px) {
  ownerEnsureLoaded();
  if (!px || !ownerAv) return false;
  memcpy(ownerAv, px, OWNER_AV_BYTES);
  ownerHasAv = true;
  ownerSaveAvatar();
  return true;
}

// Buat foto profil dari file gambar di SD. true = berhasil.
bool ownerSetAvatarFromFile(const char* path) {
  ownerEnsureLoaded();
  if (!sdReady || !ownerAv || !path || path[0] != '/') return false;
  int kind = galKindOf(path);
  if (kind < 0 || kind == 2) return false;                 // bukan gambar / video
  uint16_t* tmp = (uint16_t*)heap_caps_malloc(OWNER_AV_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!tmp) return false;
  bool ok = galGenerate(path, (uint8_t)kind, tmp);         // potong tengah + perkecil 72x72
  if (ok) {
    memcpy(ownerAv, tmp, OWNER_AV_BYTES);
    ownerHasAv = true;
    ownerSaveAvatar();
    avatarOwnerChanged(true);                              // AVATAR-NET: antre unggah ke database
  }
  heap_caps_free(tmp);
  return ok;
}

// AVATAR_FFAT_V1: foto profil dari gambar di flash internal (FFat) -- dipakai saat SD Card tidak ada.
#define OWNER_FF_IMG_MAX (4u * 1024u * 1024u)
bool ownerSetAvatarFromFfat(const char* path) {
  ownerEnsureLoaded();
  if (!ffatReady || !ownerAv || !path || path[0] != '/') return false;
  File f = FFat.open(path, FILE_READ);
  if (!f) return false;
  size_t sz = (size_t)f.size();
  if (sz < 16 || sz > OWNER_FF_IMG_MAX) { f.close(); return false; }
  uint8_t* b = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!b) { f.close(); return false; }
  size_t got = 0;
  while (got < sz) {
    size_t want = sz - got; if (want > 16384) want = 16384;
    int n = f.read(b + got, want);
    if (n <= 0) break;
    got += (size_t)n;
  }
  f.close();
  bool ok = false;
  uint16_t* tmp = (uint16_t*)heap_caps_malloc(OWNER_AV_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (tmp && got == sz) ok = galGenFromBuf(b, sz, tmp);
  heap_caps_free(b);
  if (ok) {
    memcpy(ownerAv, tmp, OWNER_AV_BYTES);
    ownerHasAv = true;
    ownerSaveAvatar();
    avatarOwnerChanged(true);
  }
  if (tmp) heap_caps_free(tmp);
  return ok;
}

// mode pilih dari File Explorer (FFat): ketuk gambar = jadikan foto profil
static bool ownerPickFfat = false;
bool ownerPickFfatActive() { return ownerPickFfat; }
void ownerPickFfatReset()  { ownerPickFfat = false; }
bool ownerPickFfatChosen(const char* path) {
  if (ownerSetAvatarFromFfat(path)) {
    showToast(RPTR("Foto profil diperbarui")); vibSuccess();
    ownerPickFfat = false; needRedraw = true;
    return true;
  }
  showToast(RPTR("Gagal memakai gambar ini")); vibWarn(); needRedraw = true;
  return false;
}

// Versi dengan umpan balik (toast + getar) -- dipanggil dari tombol "Profil" di viewer Galeri.
void ownerSetAvatarUi(const char* path) {
  if (ownerSetAvatarFromFile(path)) { showToast(RPTR("Foto profil diperbarui")); vibSuccess(); }
  else showToast(RPTR("Gagal memakai gambar ini"));
  needRedraw = true;
}

// AVATAR-SMOOTH: sampling halus (data foto = RGB565 big-endian).
static inline uint16_t ownerSwp(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }

static uint16_t ownerSample(const uint16_t* ownerAv, int D, int dx, int dy) {   // AVATAR-NET: buffer bisa foto orang lain
  uint32_t r, g, b;
  if (D >= OWNER_AV) {
    int fx = ((2 * dx + 1) * OWNER_AV * 128) / D - 128; if (fx < 0) fx = 0;
    int fy = ((2 * dy + 1) * OWNER_AV * 128) / D - 128; if (fy < 0) fy = 0;
    int x0 = fx >> 8, y0 = fy >> 8, wx = fx & 255, wy = fy & 255;
    int x1 = (x0 + 1 < OWNER_AV) ? x0 + 1 : OWNER_AV - 1;
    int y1 = (y0 + 1 < OWNER_AV) ? y0 + 1 : OWNER_AV - 1;
    if (x0 >= OWNER_AV) x0 = OWNER_AV - 1;
    if (y0 >= OWNER_AV) y0 = OWNER_AV - 1;
    uint16_t p00 = ownerSwp(ownerAv[y0 * OWNER_AV + x0]), p10 = ownerSwp(ownerAv[y0 * OWNER_AV + x1]);
    uint16_t p01 = ownerSwp(ownerAv[y1 * OWNER_AV + x0]), p11 = ownerSwp(ownerAv[y1 * OWNER_AV + x1]);
    uint32_t w00 = (256 - wx) * (256 - wy), w10 = wx * (256 - wy), w01 = (256 - wx) * wy, w11 = wx * wy;
    r = (((p00 >> 11) & 31) * w00 + ((p10 >> 11) & 31) * w10 + ((p01 >> 11) & 31) * w01 + ((p11 >> 11) & 31) * w11) >> 16;
    g = (((p00 >> 5) & 63) * w00 + ((p10 >> 5) & 63) * w10 + ((p01 >> 5) & 63) * w01 + ((p11 >> 5) & 63) * w11) >> 16;
    b = ((p00 & 31) * w00 + (p10 & 31) * w10 + (p01 & 31) * w01 + (p11 & 31) * w11) >> 16;
  } else {
    int sx0 = dx * OWNER_AV / D, sx1 = ((dx + 1) * OWNER_AV + D - 1) / D;
    int sy0 = dy * OWNER_AV / D, sy1 = ((dy + 1) * OWNER_AV + D - 1) / D;
    if (sx1 > OWNER_AV) sx1 = OWNER_AV;
    if (sx1 <= sx0) sx1 = sx0 + 1;
    if (sy1 > OWNER_AV) sy1 = OWNER_AV;
    if (sy1 <= sy0) sy1 = sy0 + 1;
    uint32_t sr = 0, sg = 0, sb = 0, n = 0;
    for (int yy = sy0; yy < sy1; yy++)
      for (int xx = sx0; xx < sx1; xx++) {
        uint16_t p = ownerSwp(ownerAv[yy * OWNER_AV + xx]);
        sr += (p >> 11) & 31; sg += (p >> 5) & 63; sb += p & 31; n++;
      }
    r = sr / n; g = sg / n; b = sb / n;
  }
  return ownerSwp((uint16_t)((r << 11) | (g << 5) | b));
}

// AVATAR-NET: lingkaran foto dari buffer 72x72 RGB565 mana pun (foto orang lain di Chat / Telepon). Tanpa bingkai.
void ownerDrawAvatarPx(LGFX_Sprite& s, const uint16_t* px, int cx, int cy, int r) {
  if (!px) return;
  if (r > OWNER_MAX_R) r = OWNER_MAX_R;
  if (r < 6) r = 6;
  uint16_t line[OWNER_MAX_R * 2 + 2];
  int D = r * 2;
  for (int dy = 0; dy < D; dy++) {
    float fy = (float)dy + 0.5f - (float)r;
    float hw2 = (float)r * (float)r - fy * fy;
    if (hw2 <= 0) continue;
    int hw = (int)(sqrtf(hw2) + 0.5f);
    int x0 = r - hw, x1 = r + hw;
    if (x1 > D) x1 = D;
    int w = x1 - x0;
    if (w <= 0) continue;
    for (int i = 0; i < w; i++) line[i] = ownerSample(px, D, x0 + i, dy);
    s.pushImage(cx - r + x0, cy - r + dy, w, 1, (lgfx::swap565_t*)line);
  }
}

// Lingkaran foto (atau inisial kalau belum ada foto) berpusat di (cx,cy), jari-jari r.
void ownerDrawAvatar(LGFX_Sprite& s, int cx, int cy, int r) {
  ownerEnsureLoaded();
  if (r > OWNER_MAX_R) r = OWNER_MAX_R;
  if (r < 6) r = 6;
  if (ownerHasAv && ownerAv) {
    ownerDrawAvatarPx(s, ownerAv, cx, cy, r);
    ownerDrawFrame(s, cx, cy, r);                                 // bingkai pilihan (gaya Tipis = cincin tipis lama)
  } else {
    nyxAaCircle(s, cx, cy, r, blend565(T().bg, T().accent, 150));
    char ini[2] = { '?', 0 };
    for (const char* c = ownerNameBuf; *c; c++) {
      if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9')) {
        ini[0] = (*c >= 'a' && *c <= 'z') ? (char)(*c - 32) : *c; break;
      }
    }
    int sz = (r >= 30) ? 4 : (r >= 18) ? 3 : 2;
    s.setTextSize(sz); s.setTextColor(T().text);
    s.setCursor(cx - s.textWidth(ini) / 2, cy - 4 * sz);
    s.print(ini);
    s.setTextSize(1);
    ownerDrawFrame(s, cx, cy, r);
  }
}

// ---- mode pilih (Galeri) ----
bool ownerPickActive() { return ownerPickMode; }
void ownerPickReset()  { ownerPickMode = false; }

void ownerPickChosen(const char* path) {
  if (ownerSetAvatarFromFile(path)) {
    showToast(RPTR("Foto profil diperbarui")); vibSuccess();
    ownerPickMode = false;
    ownerPickDone = true;                    // tutup Galeri di putaran loop berikutnya (bukan di tengah pemrosesan sentuhan Galeri)
  } else {
    showToast(RPTR("Gagal memakai gambar ini"));
  }
  needRedraw = true;
}

// dipanggil tiap putaran loop() -- murah (hanya cek flag)
void ownerLoopPoll() {
  ownerStatsTick();
  switch (devRegNameTake()) {                   // hasil sinkron username dari task devreg (0 = tak ada kabar)
    case DRN_OK:       showToast(RPTR("Username aktif di dashboard"));          needRedraw = true; break;
    case DRN_CLEARED:  showToast(RPTR("Username dihapus dari dashboard"));      needRedraw = true; break;
    case DRN_TAKEN:    showToast(RPTR("Username sudah dipakai orang lain"));    needRedraw = true; break;
    case DRN_INVALID:  showToast(RPTR("Username ditolak server"));              needRedraw = true; break;
    case DRN_RESERVED: showToast(RPTR("Username ini dicadangkan"));             needRedraw = true; break;
    case DRN_NETFAIL:  showToast(RPTR("Gagal sinkron, coba lagi nanti"));       needRedraw = true; break;
    default: break;
  }
  if (!ownerPickDone) return;
  ownerPickDone = false;
  if (curScreen() == SCR_GALLERY) navBack();
}

// ---------------------------------------------------------------------
// ubah nama
// ---------------------------------------------------------------------
static void ownerCommitName() {
  String n = ownerNameEdit;
  n.replace("\n", " "); n.replace("\r", " ");
  n.trim();
  if (n.length() == 0) n = OWNER_DEFAULT_NAME;
  strncpy(ownerNameBuf, n.c_str(), OWNER_NAME_MAX); ownerNameBuf[OWNER_NAME_MAX] = 0;
  Preferences p; p.begin("nyxowner", false); p.putString("name", ownerNameBuf); p.end();
  ownerEditing = false;
  kbVisible = false; kbTarget = nullptr;
  ownerNameEdit = "";
  showToast(RPTR("Nama disimpan"));
  needRedraw = true;
}

// ---------------------------------------------------------------------
// username publik: tampil di dashboard web, disinkronkan oleh devreg_renphone.ino
// ---------------------------------------------------------------------
// Buang karakter yg tak boleh dipakai server (huruf, angka, . - _) dan batasi 16 karakter.
static void ownerUserClean(String& s) {
  String o;
  for (unsigned i = 0; i < s.length(); i++) {
    char c = s[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
    if (ok && o.length() < 16) o += c;
  }
  s = o;
}

// true = editor ditutup. false = format salah, editor tetap terbuka supaya bisa dibetulkan.
static bool ownerUserCommit() {
  String n = ownerUserEdit; n.trim();
  if (n.length() > 0 && !devRegNameValid(n.c_str())) {
    showToast(RPTR("Username: 3-16 karakter, huruf/angka/._-"));
    needRedraw = true;
    return false;
  }
  ownerUserEditing = false;
  kbVisible = false; kbTarget = nullptr;
  ownerUserEdit = "";
  if (strcmp(n.c_str(), devRegName()) != 0) {
    if (devRegSetName(n.c_str())) showToast(n.length() ? RPTR("Menyimpan username...") : RPTR("Menghapus username..."));
    else                          showToast(RPTR("Dashboard dimatikan di build ini"));
  }
  needRedraw = true;
  return true;
}

// ---------------------------------------------------------------------
// layar Profil
// ---------------------------------------------------------------------
// Layout: semua statis tanpa struct/parameter (aman dari bug prototype arduino-cli).
static int og_acx, og_acy, og_ar, og_nameY, og_nameMaxW, og_bx, og_by0, og_bw, og_bw2, og_bh, og_gap;

// UI-REVAMP: layar Profil = avatar besar + daftar aksi ala iOS (kartu kaca, ikon berwarna, bisa digulir).
// Baris: 0 Ganti foto | 1 Nama | 2 Username || 3 Bingkai & warna | 4 Statistik || 5 Hapus foto
EXT_RAM_BSS_ATTR static int   ol_rowY[6], ol_rowH, ol_cx, ol_cw, ol_hdrH, ol_totalH, ol_tx;   // posisi relatif ke asal konten (sebelum digulir)
static const uint8_t ol_grp[6] = { 0, 0, 0, 1, 1, 2 };
static const uint8_t ol_act[6] = { 0, 1, 4, 2, 3, 5 };                       // baris -> nomor aksi di ownerDoAction()
static float ownerScroll = 0;
static int   ownerTX0 = 0, ownerTY0 = 0, ownerTLastY = 0;
static int   ownerPressRow = -2;                                             // -2 tak ada, -1 avatar, 0..5 baris
static bool  ownerDrag = false;
static unsigned long ownerTT0 = 0;
#define OL_TOP 42

static int ownerListBot() { return backY() - 4; }

static void ownerListLayout() {
  bool land = SCR_W > SCR_H;
  ol_cx = 10; ol_cw = SCR_W - 20; ol_rowH = 38;
  og_ar = land ? 28 : (SCR_H >= 400 ? 44 : 36);
  if (land) {                                   // landscape: avatar di kiri, nama di kanannya (hemat tinggi)
    og_acx = ol_cx + 6 + og_ar; og_acy = 6 + og_ar;
    ol_tx = og_acx + og_ar + 14; og_nameMaxW = SCR_W - ol_tx - 10;
    og_nameY = og_acy - 14;
    ol_hdrH = og_ar * 2 + 18;
  } else {                                      // portrait: avatar di tengah, nama di bawahnya
    og_acx = SCR_W / 2; og_acy = 8 + og_ar;
    og_nameY = og_acy + og_ar + 8; og_nameMaxW = SCR_W - 20;
    ol_tx = 0;
    ol_hdrH = og_nameY + 44;
  }
  int y = ol_hdrH;
  for (int i = 0; i < 6; i++) {
    if (i > 0 && ol_grp[i] != ol_grp[i - 1]) y += 12;
    ol_rowY[i] = y; y += ol_rowH;
  }
  ol_totalH = y + 14;
}

static float ownerMaxScroll() { int vis = ownerListBot() - OL_TOP; int m = ol_totalH - vis; return m > 0 ? (float)m : 0.0f; }

// ikon berwarna 22x22 (gaya sama dgn chip Pengaturan)
static void ownerChip(LGFX_Sprite& s, int kind, int x, int y) {
  static const uint16_t cols[5] = { CHIP_BLUE, CHIP_GREEN, CHIP_TEAL, CHIP_PURPLE, CHIP_ORANGE };
  uint16_t col = cols[kind]; const uint16_t W = 0xFFFF; int cx = x + 11, cy = y + 11;
  nyxAaRR(s, x, y + 1, 22, 22, 6, blend565(col, 0x0000, 70));
  nyxAaRR(s, x, y, 22, 22, 6, col);
  s.drawFastHLine(x + 6, y + 1, 10, blend565(col, 0xFFFF, 70));
  switch (kind) {
    case 0:   // foto: bingkai + gunung + matahari
      s.drawRect(cx - 8, cy - 6, 16, 12, W); nyxAaCircle(s, cx + 3, cy - 2, 1, W);
      nyxAaTri(s, cx - 7, cy + 5, cx - 2, cy - 1, cx + 3, cy + 5, W);
      break;
    case 1:   // orang
      nyxAaCircle(s, cx, cy - 3, 3, W); nyxAaRR(s, cx - 6, cy + 2, 12, 7, 3, W);
      break;
    case 2:   // @
      s.setTextSize(1); s.setTextColor(W); s.setCursor(cx - 3, cy - 3); s.print("@");
      break;
    case 3:   // bingkai bulat
      nyxAaCircleRing(s, cx, cy, 8, W); nyxAaCircleRing(s, cx, cy, 4, W);
      break;
    case 4:   // grafik batang
      s.fillRect(cx - 6, cy + 1, 3, 6, W); s.fillRect(cx - 1, cy - 3, 3, 10, W); s.fillRect(cx + 4, cy - 7, 3, 14, W);
      break;
  }
}

static void ownerDrawMain(LGFX_Sprite& s) {
  iosTitle(s, 8, 26, RPTR("Profil"));
  ownerListLayout();
  float mx = ownerMaxScroll(); if (ownerScroll > mx) ownerScroll = mx; if (ownerScroll < 0) ownerScroll = 0;
  const int bot = ownerListBot();
  const int oy = OL_TOP - (int)lroundf(ownerScroll);
  const bool land = SCR_W > SCR_H;
  s.setClipRect(0, OL_TOP - 2, SCR_W, bot - OL_TOP + 2);

  // ---- kepala: avatar + lencana kamera + nama + username ----
  ownerDrawAvatar(s, og_acx, oy + og_acy, og_ar);
  int bx = og_acx + og_ar * 7 / 10, by = oy + og_acy + og_ar * 7 / 10;
  nyxAaCircle(s, bx, by, 10, T().bg); nyxAaCircle(s, bx, by, 8, T().accent);
  s.drawFastHLine(bx - 4, by, 9, 0xFFFF); s.drawFastVLine(bx, by - 4, 9, 0xFFFF);

  char nm[OWNER_NAME_MAX + 1];
  strncpy(nm, ownerNameBuf, OWNER_NAME_MAX); nm[OWNER_NAME_MAX] = 0;
  s.setTextSize(2);
  int n = (int)strlen(nm);
  while (n > 1 && s.textWidth(nm) > og_nameMaxW) nm[--n] = 0;
  s.setTextColor(T().text);
  s.setCursor(land ? ol_tx : og_acx - s.textWidth(nm) / 2, oy + og_nameY);
  s.print(nm);
  s.setTextSize(1);
  const char* un = devRegName();
  char subBuf[DR_NAME_MAX + 8];
  const char* sub = RPTR("Pemilik perangkat");
  s.setTextColor(T().subtext);
  if (un[0]) { snprintf(subBuf, sizeof(subBuf), "@%s%s", un, devRegNameSynced() ? "" : " ..."); sub = subBuf; s.setTextColor(T().accent); }
  s.setCursor(land ? ol_tx : og_acx - s.textWidth(sub) / 2, oy + og_nameY + 22);
  s.print(sub);

  // ---- kartu kaca per grup + pemisah ----
  for (int i = 0; i < 6;) {
    int g = ol_grp[i], j = i; while (j + 1 < 6 && ol_grp[j + 1] == g) j++;
    int gy = oy + ol_rowY[i], gh = ol_rowY[j] + ol_rowH - ol_rowY[i];
    if (gy + gh > OL_TOP && gy < bot) {
      drawGlassCard(s, ol_cx, gy, ol_cw, gh, 14, T().surface, 215);
      for (int k = i; k < j; k++) {
        int ly = oy + ol_rowY[k] + ol_rowH;
        if (ly > OL_TOP && ly < bot) { int lx = ol_cx + 44; s.drawFastHLine(lx, ly, ol_cx + ol_cw - lx, T().divider); }
      }
    }
    i = j + 1;
  }

  // ---- isi baris ----
  bool armed = millis() < ownerDelArmUntil;
  const char* lbl[5] = { RPTR("Ganti foto"), RPTR("Nama"), "Username", RPTR("Bingkai & warna"), RPTR("Statistik") };
  for (int i = 0; i < 6; i++) {
    int ry = oy + ol_rowY[i];
    if (ry + ol_rowH <= OL_TOP || ry >= bot) continue;
    int ty = ry + ol_rowH / 2 - 4, xl = ol_cx + 14, xr = ol_cx + ol_cw - 14;
    if (ownerPressRow == i && !ownerDrag) nyxAaRR(s, ol_cx + 3, ry + 1, ol_cw - 6, ol_rowH - 2, 9, blend565(T().surface, T().text, 34));
    s.setTextSize(1);
    if (i < 5) {
      xl = ol_cx + 44; ownerChip(s, i, ol_cx + 12, ry + (ol_rowH - 22) / 2);
      s.setTextColor(T().text); s.setCursor(xl, ty); s.print(lbl[i]);
      settChevron(s, xr - 4, ty + 4, T().subtext);
      String v = ""; uint16_t vc = T().subtext;
      if (i == 0) { if (!ownerHasAv) v = RPTR("Belum ada foto"); }
      else if (i == 1) v = String(ownerNameBuf);
      else if (i == 2) { if (un[0]) { v = String("@") + un; vc = T().accent; } else v = RPTR("Belum diatur"); }
      else if (i == 3) v = String(RPTR(ownerStyleName[ownerFrameStyle]));
      else { uint32_t tot = 0; for (int k = 0; k < OWNER_STAT_MAX; k++) tot += ownerCnt[k]; v = String((unsigned)tot) + " " + RPTR("kali"); }
      if (v.length()) {
        int vr = xr - 12;
        v = settFit(s, v, vr - xl - s.textWidth(lbl[i]) - (i == 3 ? 26 : 12));
        settTextR(s, vr, ty, v.c_str(), vc);
        if (i == 3) nyxAaCircle(s, vr - s.textWidth(v.c_str()) - 9, ty + 4, 4, ownerFrameColor());
      }
    } else {   // Hapus foto (merah, di tengah; ketuk 2x)
      const char* dl = armed ? RPTR("Yakin? Ketuk lagi") : RPTR("Hapus foto");
      s.setTextColor(ownerHasAv ? T().danger : T().subtext);
      s.setCursor(ol_cx + ol_cw / 2 - s.textWidth(dl) / 2, ty); s.print(dl);
    }
  }
  s.clearClipRect();
  if (armed) needRedraw = true;                 // supaya label kembali sendiri saat waktu habis

  // indikator gulir
  if (mx > 0) {
    int railTop = OL_TOP + 4, railH = (bot - OL_TOP) - 8;
    if (railH > 20) {
      nyxAaRR(s, SCR_W - 5, railTop, 3, railH, 1, blend565(T().surface, 0xFFFF, 50));
      int thumbH = max(16, (int)(railH * (float)(bot - OL_TOP) / (float)ol_totalH));
      int thumbY = railTop + (int)((railH - thumbH) * (ownerScroll / mx));
      nyxAaRR(s, SCR_W - 5, thumbY, 3, thumbH, 1, T().accent);
    }
  }
  drawBack(s);
  drawToast(s);
}

// -1 avatar, 0..5 baris, -2 kosong
static int ownerRowAt(int x, int y) {
  ownerListLayout();
  int oy = OL_TOP - (int)lroundf(ownerScroll);
  if (y < OL_TOP || y >= ownerListBot()) return -2;
  int dx = x - og_acx, dy = y - (oy + og_acy), rr = og_ar + 6;
  if (dx * dx + dy * dy <= rr * rr) return -1;
  for (int i = 0; i < 6; i++) {
    int ry = oy + ol_rowY[i];
    if (y >= ry && y < ry + ol_rowH && x >= ol_cx && x <= ol_cx + ol_cw) return i;
  }
  return -2;
}

static void ownerBtn(LGFX_Sprite& s, int x, int y, int w, int h, const char* lb, uint16_t tint, uint16_t txt) {
  drawGlassPanel(s, x, y, w, h, 10, tint, 170);
  s.setTextSize(1); s.setTextColor(txt);
  s.setCursor(x + w / 2 - s.textWidth(lb) / 2, y + h / 2 - 4);
  s.print(lb);
}

// ---- layar bingkai & warna ----
static int op_pcx, op_pcy, op_pr, op_rx, op_rw, op_cw, op_ch, op_cy0, op_cstride, op_lblY1, op_lblY2, op_sw, op_sy0, op_sstride;

static void ownerPickLayout() {
  if (SCR_W > SCR_H) {
    op_pcx = 70; op_pcy = 100; op_pr = 40;
    op_rx = 150; op_rw = SCR_W - op_rx - 8;
    op_lblY1 = 50;  op_cy0 = 62;  op_ch = 24; op_cstride = 30;
    op_lblY2 = 124; op_sy0 = 136; op_sw = 26; op_sstride = 32;
  } else {
    op_pcx = SCR_W / 2; op_pcy = 80; op_pr = 36;
    op_rx = 8; op_rw = SCR_W - 16;
    op_lblY1 = 122; op_cy0 = 134; op_ch = 26; op_cstride = 32;
    op_lblY2 = 198; op_sy0 = 210; op_sw = 34; op_sstride = 40;
  }
  op_cw = (op_rw - 12) / 3;
}

static void ownerDrawPick(LGFX_Sprite& s) {
  iosTitle(s, 8, 26, RPTR("Bingkai & warna"));
  ownerPickLayout();
  ownerDrawAvatar(s, op_pcx, op_pcy, op_pr);
  s.setTextSize(1); s.setTextColor(T().subtext);
  s.setCursor(op_rx, op_lblY1); s.print(RPTR("Gaya"));
  for (int i = 0; i < OWNER_STYLE_N; i++) {
    int x = op_rx + (i % 3) * (op_cw + 6), y = op_cy0 + (i / 3) * op_cstride;
    bool sel = (i == ownerFrameStyle);
    ownerBtn(s, x, y, op_cw, op_ch, RPTR(ownerStyleName[i]), sel ? T().accent : T().surface2, T().text);
  }
  s.setTextSize(1); s.setTextColor(T().subtext);
  s.setCursor(op_rx, op_lblY2); s.print(ownerFrameStyle == 4 ? RPTR("Warna (tidak dipakai di Pelangi)") : RPTR("Warna"));
  for (int j = 0; j < OWNER_PAL_N; j++) {
    int x = op_rx + (j % 5) * (op_sw + 6), y = op_sy0 + (j / 5) * op_sstride;
    uint16_t c = (j == 0) ? T().accent : ownerPal[j - 1];
    nyxAaRR(s, x, y, op_sw, op_sw, 8, c);
    if (j == ownerFrameCol) nyxAaRRRing(s, x - 2, y - 2, op_sw + 4, op_sw + 4, 10, T().text);
  }
}

static void ownerTouchPick(int x, int y) {
  ownerPickLayout();
  for (int i = 0; i < OWNER_STYLE_N; i++) {
    int bx = op_rx + (i % 3) * (op_cw + 6), by = op_cy0 + (i / 3) * op_cstride;
    if (x >= bx && x <= bx + op_cw && y >= by && y <= by + op_ch) {
      ownerFrameStyle = (uint8_t)i; ownerFrameSave(); needRedraw = true; return;
    }
  }
  for (int j = 0; j < OWNER_PAL_N; j++) {
    int bx = op_rx + (j % 5) * (op_sw + 6), by = op_sy0 + (j / 5) * op_sstride;
    if (x >= bx - 2 && x <= bx + op_sw + 2 && y >= by - 2 && y <= by + op_sw + 2) {
      ownerFrameCol = (uint8_t)j; ownerFrameSave(); needRedraw = true; return;
    }
  }
}

// ---- layar statistik ----
static void ownerFmtDur(char* out, size_t n, uint32_t sec) {
  uint32_t d = sec / 86400UL; sec %= 86400UL;
  uint32_t h = sec / 3600UL;  sec %= 3600UL;
  uint32_t m = sec / 60UL, sd = sec % 60UL;
  if (d > 0)      snprintf(out, n, "%u hr %u j", (unsigned)d, (unsigned)h);
  else if (h > 0) snprintf(out, n, "%u j %u m", (unsigned)h, (unsigned)m);
  else            snprintf(out, n, "%u m %u d", (unsigned)m, (unsigned)sd);
}

static void ownerStatRow(LGFX_Sprite& s, int y, const char* k, const char* v) {
  s.setTextSize(1);
  s.setTextColor(T().subtext); s.setCursor(14, y); s.print(k);
  s.setTextColor(T().text);    s.setCursor(SCR_W - 14 - s.textWidth(v), y); s.print(v);
}

static void ownerStatResetRect(int& x, int& y, int& w, int& h) { w = 68; h = 20; x = SCR_W - w - 8; y = 27; }

static void ownerDrawStats(LGFX_Sprite& s) {
  ownerStatsEnsure();
  iosTitle(s, 8, 26, RPTR("Statistik"));
  int rx, ry, rw, rh; ownerStatResetRect(rx, ry, rw, rh);
  bool armed = millis() < ownerStatArmUntil;
  ownerBtn(s, rx, ry, rw, rh, armed ? RPTR("Yakin?") : "Reset", armed ? T().danger : T().surface2, armed ? 0xFFFF : T().danger);
  if (armed) needRedraw = true;

  int top = 48, bot = backY() - 6;
  drawGlassPanel(s, 8, top, SCR_W - 16, bot - top, 12, T().surface2, 150);

  char a[24]; uint32_t total = 0;
  for (int i = 0; i < OWNER_STAT_MAX; i++) total += ownerCnt[i];
  ownerFmtDur(a, sizeof(a), ownerSessionSec());  ownerStatRow(s, top + 8,  RPTR("Aktif sesi ini"), a);
  ownerFmtDur(a, sizeof(a), ownerUpTotal());     ownerStatRow(s, top + 24, RPTR("Total waktu aktif"), a);
  snprintf(a, sizeof(a), RPTR("%u kali"), (unsigned)total); ownerStatRow(s, top + 40, RPTR("Total app dibuka"), a);
  s.drawFastHLine(14, top + 54, SCR_W - 28, T().divider);

  s.setTextSize(1); s.setTextColor(T().accent);
  s.setCursor(14, top + 60); s.print(RPTR("Paling sering dibuka"));

  int stride = (SCR_H > SCR_W) ? 24 : 18;
  int y0 = top + 74, nameW = 84, bx0 = 14 + nameW + 4, maxW = SCR_W - 14 - 40 - bx0;
  bool used[APP_COUNT];
  for (int i = 0; i < APP_COUNT; i++) used[i] = false;
  uint32_t best0 = 0;
  int rows = 0;
  for (int rk = 0; rk < 5; rk++) {
    int bi = -1; uint32_t bc = 0;
    for (int i = 0; i < APP_COUNT; i++) {
      int id = (int)apps[i].screen;
      if (used[i] || id <= 0 || id >= OWNER_STAT_MAX) continue;
      if (ownerCnt[id] > bc) { bc = ownerCnt[id]; bi = i; }
    }
    if (bi < 0) break;
    used[bi] = true;
    if (rk == 0) best0 = bc;
    int y = y0 + rk * stride;
    if (y + 12 > bot) break;
    char nm[24]; strncpy(nm, RPTR(apps[bi].name), sizeof(nm) - 1); nm[sizeof(nm) - 1] = 0;
    int n = (int)strlen(nm);
    s.setTextSize(1);
    while (n > 1 && s.textWidth(nm) > nameW) nm[--n] = 0;
    s.setTextColor(T().text); s.setCursor(14, y + 2); s.print(nm);
    int w = (int)((uint64_t)bc * (uint64_t)maxW / (uint64_t)best0); if (w < 4) w = 4;
    nyxAaRR(s, bx0, y, w, 10, 4, ownerFrameColor());
    char c[12]; snprintf(c, sizeof(c), "%u", (unsigned)bc);
    s.setTextColor(T().subtext); s.setCursor(SCR_W - 14 - s.textWidth(c), y + 2); s.print(c);
    rows++;
  }
  if (rows == 0) {
    const char* e = RPTR("Belum ada data -- buka beberapa app dulu");
    s.setTextColor(T().subtext);
    s.setCursor(SCR_W / 2 - s.textWidth(e) / 2, y0 + 12); s.print(e);
  }
}

static void ownerTouchStats(int x, int y) {
  int rx, ry, rw, rh; ownerStatResetRect(rx, ry, rw, rh);
  if (x >= rx && x <= rx + rw && y >= ry && y <= ry + rh) {
    if (millis() < ownerStatArmUntil) {
      ownerStatArmUntil = 0;
      memset(ownerCnt, 0, sizeof(ownerCnt));
      ownerStatsSave();
      showToast(RPTR("Hitungan app direset"));
    } else {
      ownerStatArmUntil = millis() + 2500;
      showToast(RPTR("Ketuk lagi untuk reset"));
    }
    needRedraw = true;
  }
}

void ownerEnter() {
  ownerEnsureLoaded();
  ownerStatsEnsure();
  ownerEditing = false;
  ownerNameEdit = "";
  ownerUserEditing = false;
  ownerUserEdit = "";
  ownerDelArmUntil = 0;
  ownerStatArmUntil = 0;
  ownerView = 0;
  ownerScroll = 0; ownerPressRow = -2; ownerDrag = false;   // UI-REVAMP
}

void ownerExit() {
  if (ownerEditing) ownerCommitName();
  if (ownerUserEditing) {                       // keluar saat mengetik: simpan kalau valid, kalau tidak buang saja
    String n = ownerUserEdit; n.trim();
    ownerUserEditing = false; kbVisible = false; kbTarget = nullptr; ownerUserEdit = "";
    if (devRegNameValid(n.c_str()) && strcmp(n.c_str(), devRegName()) != 0) devRegSetName(n.c_str());
  }
  ownerDelArmUntil = 0;
  ownerStatArmUntil = 0;
  if (ownerStatDirty) ownerStatsSave();
}

void drawOwner(LGFX_Sprite& s) {
  glassBackdrop(s); drawStatusBar(s);   // GLASS_PANEL_V1

  if (ownerEditing) {
    iosTitle(s, 8, 26, RPTR("Ubah nama"));
    int fx = 8, fy = 50, fw = SCR_W - 16, fh = 36;
    drawGlassPanel(s, fx, fy, fw, fh, 10, T().surface2, 190);
    String t = ownerNameEdit + "|";
    int tsz = 2;
    s.setTextSize(2);
    if (s.textWidth(t.c_str()) > fw - 20) { tsz = 1; s.setTextSize(1); }
    s.setTextColor(T().text);
    s.setCursor(fx + 10, fy + fh / 2 - 4 * tsz);
    s.print(t.c_str());
    s.setTextSize(1);
    s.setTextColor(T().subtext);
    const char* hint = RPTR("Ketuk di luar keyboard = simpan");
    s.setCursor(SCR_W / 2 - s.textWidth(hint) / 2, fy + fh + 8);
    s.print(hint);
    drawKb(s);
    drawToast(s);
    return;
  }

  if (ownerUserEditing) {
    iosTitle(s, 8, 26, RPTR("Username publik"));
    int fx = 8, fy = 50, fw = SCR_W - 16, fh = 36;
    drawGlassPanel(s, fx, fy, fw, fh, 10, T().surface2, 190);
    String t = ownerUserEdit + "|";
    s.setTextSize(2);
    s.setTextColor(T().text);
    s.setCursor(fx + 10, fy + fh / 2 - 8);
    s.print(t.c_str());
    s.setTextSize(1);
    s.setTextColor(T().subtext);
    const char* hint = RPTR("3-16 karakter, kosong = hapus");
    s.setCursor(SCR_W / 2 - s.textWidth(hint) / 2, fy + fh + 8);
    s.print(hint);
    drawKb(s);
    drawToast(s);
    return;
  }

  if (ownerView == 1) { ownerDrawPick(s);  drawBack(s); drawToast(s); return; }
  if (ownerView == 2) { ownerDrawStats(s); drawBack(s); drawToast(s); return; }

  ownerDrawMain(s);                             // UI-REVAMP: avatar + daftar aksi ala iOS
}

// back / swipe-back: dari sub-layar (Bingkai, Statistik) balik ke Profil dulu
bool ownerSubBack() {
  if (ownerEditing || ownerUserEditing) return false;
  if (ownerView != 0) { ownerView = 0; ownerStatArmUntil = 0; return true; }
  return false;
}

// aksi (nomor lama): 0 pilih foto | 1 ubah nama | 2 bingkai | 3 statistik | 4 username | 5 hapus foto
static void ownerDoAction(int idx) {
  if (idx == 0) {                                // Pilih foto dari SD (via Galeri mode pilih)
    if (!sdReady && ffatReady) {                 // AVATAR_FFAT_V1: tanpa SD -> pilih gambar dari FFat lewat File Explorer
      ownerPickFfat = true; expUseFfat = true;
      navPush(SCR_FILEEXPLORER);
      showToast(RPTR("Ketuk gambar di FFat untuk profil"));
      return;
    }
    if (!sdReady) { showToast(RPTR("SD Card & FFat tidak tersedia")); needRedraw = true; return; }
    ownerPickMode = true;
    navPush(SCR_GALLERY);
    showToast(RPTR("Pilih satu foto untuk profil"));
  } else if (idx == 1) {                         // Ubah nama
    ownerNameEdit = String(ownerNameBuf);
    ownerEditing = true;
    kbTarget = &ownerNameEdit; kbVisible = true; kbMode = KB_UPPER;
    needRedraw = true;
  } else if (idx == 2) {                         // Bingkai & warna
    ownerView = 1; needRedraw = true;
  } else if (idx == 3) {                         // Statistik
    ownerView = 2; ownerStatArmUntil = 0; needRedraw = true;
  } else if (idx == 4) {                         // Username publik (dashboard web)
    ownerUserEdit = String(devRegName());
    ownerUserEditing = true;
    kbTarget = &ownerUserEdit; kbVisible = true; kbMode = KB_LOWER;
    needRedraw = true;
  } else {                                       // Hapus foto (ketuk 2x)
    if (!ownerHasAv) { showToast(RPTR("Belum ada foto profil")); needRedraw = true; return; }
    if (millis() < ownerDelArmUntil) {
      ownerDelArmUntil = 0;
      ownerClearAvatar();
      showToast(RPTR("Foto profil dihapus"));
    } else {
      ownerDelArmUntil = millis() + 2500;
      showToast(RPTR("Ketuk lagi untuk hapus foto"));
    }
    needRedraw = true;
  }
}

// Event dari dispatcher: isNew = jari turun, held = jari bergerak, (!held && !isNew) = jari dilepas.
// Layar utama: ketukan dieksekusi saat DILEPAS (supaya geser-gulir tidak memicu tombol). Sisanya tetap saat turun.
void ownerTouch(int x, int y, bool held, bool isNew) {
  bool rel = (!held && !isNew);

  if (ownerEditing) {
    if (!isNew) return;
    if (y < kbY() - 2) {
      ownerCommitName();
    } else {
      kbTouch(x, y);
      if ((int)ownerNameEdit.length() > OWNER_NAME_MAX) ownerNameEdit.remove(OWNER_NAME_MAX);
    }
    needRedraw = true;
    return;
  }

  if (ownerUserEditing) {
    if (!isNew) return;
    if (y < kbY() - 2) {
      ownerUserCommit();
    } else {
      kbTouch(x, y);
      ownerUserClean(ownerUserEdit);
    }
    needRedraw = true;
    return;
  }

  if (ownerView != 0) {                          // sub-layar: Bingkai & warna / Statistik
    if (!isNew) return;
    if (isBack(x, y)) { ownerView = 0; ownerStatArmUntil = 0; needRedraw = true; return; }
    if (ownerView == 1) ownerTouchPick(x, y); else ownerTouchStats(x, y);
    return;
  }

  if (isNew) {
    if (isBack(x, y)) { navBack(); return; }
    ownerTX0 = x; ownerTY0 = y; ownerTLastY = y; ownerTT0 = millis(); ownerDrag = false;
    ownerPressRow = ownerRowAt(x, y);
    if (ownerPressRow != -2) needRedraw = true;  // sorot baris yang ditekan
    return;
  }
  if (held) {
    if (!ownerDrag && abs(y - ownerTY0) > 8) { ownerDrag = true; ownerPressRow = -2; needRedraw = true; }
    if (ownerDrag) {
      ownerScroll += (float)(ownerTLastY - y);
      float mx = ownerMaxScroll(); if (ownerScroll > mx) ownerScroll = mx; if (ownerScroll < 0) ownerScroll = 0;
      needRedraw = true;
    }
    ownerTLastY = y;
    return;
  }
  if (rel) {
    int r = ownerPressRow; ownerPressRow = -2; needRedraw = true;
    if (!ownerDrag && r != -2 && millis() - ownerTT0 < 700) ownerDoAction(r == -1 ? 0 : (int)ol_act[r]);
    ownerDrag = false;
  }
}
