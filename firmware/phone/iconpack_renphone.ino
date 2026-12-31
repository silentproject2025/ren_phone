// ICON_SD_V1: pack & pilihan aktif sekarang di SD card
// iconpack_renphone.ino -- penyimpan + pemuat Icon Pack (ICONPACK_V1)
//
// Pack ikon yg diunduh dari tab "Icons" app Theme (theme_renphone.ino). Logika murni: iconpack_core.h.
//
// ATURAN: TIDAK memakai NVS. Semua disimpan di FFat (flash internal), baik berkas pack maupun pengaturannya:
//   /iconpacks/<id>.icp   berkas pack (~27 KB, mask 32x32 alpha 4-bit, format sama dgn icons_data.h)
//   /iconpack.cfg         satu baris teks: id pack yg aktif (tidak ada berkas = Phosphor bawaan)
//
// ATURAN: SEMUA fungsi di file ini hanya boleh dipanggil dari konteks loop() / draw. Task ber-stack PSRAM
// DILARANG menyentuh flash (FFat) -> assert esp_task_stack_is_sane_cache_disabled (lihat musfs.h / theme_renphone.ino).
// Unduhan jaringan dikerjakan worker Theme; penulisan ke FFat tetap di loop().
//
// Pack hanya MENIMPA mask: simbol yg tidak ada di pack (mis. Feather tak punya "kalkulator") jatuh ke Phosphor
// bawaan lewat nyxIconDraw() di phone.ino, jadi tidak ada ikon yg hilang.
// Tidak ada tipe buatan sendiri di signature fungsi (prototipe otomatis arduino-cli).

#include "iconpack_core.h"
#include <mbedtls/sha256.h>

#define ICP_DIR  "/iconpacks"
#define ICP_CFG  "/iconpack.cfg"

static uint8_t* icpBuf   = nullptr;     // pack aktif (PSRAM), nullptr = Phosphor bawaan
static int      icpCount = 0;
EXT_RAM_BSS_ATTR static char     icpActive[24] = "";
static bool     icpBootDone = false;

static bool icpPathOf(const char* id, char* out, size_t cap){
  if(!iconpack::idOk(id)) return false;
  snprintf(out, cap, ICP_DIR "/%s.icp", id);
  return true;
}
static bool icpInstalled(const char* id){
  char p[56]; if(!sdReady || !icpPathOf(id, p, sizeof(p))) return false;
  return SD_MMC.exists(p);
}
// baca berkas utuh ke PSRAM (maks ICP_MAX_FILE). Pemanggil membebaskan dgn heap_caps_free.
static uint8_t* icpReadAll(const char* path, size_t* outLen){
  if(!sdReady) return nullptr;
  File f = SD_MMC.open(path, FILE_READ);
  if(!f) return nullptr;
  size_t sz = (size_t)f.size();
  if(sz < ICP_HDR || sz > ICP_MAX_FILE){ f.close(); return nullptr; }
  uint8_t* b = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!b){ f.close(); return nullptr; }
  size_t off = 0;
  while(off < sz){
    size_t n = sz - off; if(n > 4096) n = 4096;
    int r = f.read(b + off, n);
    if(r <= 0) break;
    off += (size_t)r;
    vTaskDelay(1);
  }
  f.close();
  if(off != sz){ heap_caps_free(b); return nullptr; }
  *outLen = sz;
  return b;
}
// tulis lewat berkas sementara + potongan 4 KB + rename (listrik putus tidak meninggalkan berkas setengah jadi)
static bool icpWriteAll(const char* dst, const uint8_t* data, size_t len){
  if(!sdReady) return false;
  if(!SD_MMC.exists(ICP_DIR)) SD_MMC.mkdir(ICP_DIR);
  const char* tmp = "/iconpack.tmp";
  File f = SD_MMC.open(tmp, FILE_WRITE);
  if(!f) return false;
  size_t off = 0; bool ok = true;
  while(off < len){
    size_t n = len - off; if(n > 4096) n = 4096;
    if(f.write(data + off, n) != n){ ok = false; break; }
    off += n;
    vTaskDelay(1);
  }
  f.close();
  if(!ok){ SD_MMC.remove(tmp); return false; }
  if(SD_MMC.exists(dst)) SD_MMC.remove(dst);
  if(!SD_MMC.rename(tmp, dst)){ SD_MMC.remove(tmp); return false; }
  return true;
}
static void icpDropCaches(){
  homeCacheValid = false; homeBandReady = false; ccCacheValid = false; ccBgValid = false;   // gambar ulang semua ikon
  needRedraw = true;
}
// pack di FFat -> pack aktif di RAM
static bool icpLoadActive(const char* id){
  char p[56]; if(!icpPathOf(id, p, sizeof(p))) return false;
  size_t len = 0; uint8_t* b = icpReadAll(p, &len);
  if(!b) return false;
  int cnt = 0;
  if(!iconpack::validate(b, len, &cnt)){ heap_caps_free(b); return false; }
  uint8_t* old = icpBuf;
  icpBuf = b; icpCount = cnt;
  strncpy(icpActive, id, sizeof(icpActive) - 1); icpActive[sizeof(icpActive) - 1] = 0;
  if(old) heap_caps_free(old);
  return true;
}
static void icpClearActive(){
  uint8_t* old = icpBuf;
  icpBuf = nullptr; icpCount = 0; icpActive[0] = 0;
  if(old) heap_caps_free(old);
}
// dipanggil sekali setelah FFat siap (dari icpLookup)
static void icpBoot(){
  if(!sdReady) return;                       // coba lagi nanti
  icpBootDone = true;
  if(!SD_MMC.exists(ICP_CFG)) return;
  File f = SD_MMC.open(ICP_CFG, FILE_READ);
  if(!f) return;
  char id[24]; int n = 0;
  while(f.available() && n < (int)sizeof(id) - 1){
    int c = f.read(); if(c < 0 || c == '\n' || c == '\r') break;
    id[n++] = (char)c;
  }
  f.close(); id[n] = 0;
  if(!iconpack::idOk(id)) return;
  if(!icpLoadActive(id)) icpClearActive();     // berkas hilang / rusak -> Phosphor bawaan
}

// ---- API untuk phone.ino / theme_renphone.ino ----
// mask 512 byte milik `sym` dari pack aktif, atau nullptr (-> Phosphor bawaan). Murah: pencarian linear <= 96 entri.
const uint8_t* icpLookup(char sym){
  if(!icpBootDone){ icpBoot(); if(!icpBootDone) return nullptr; }
  if(!icpBuf) return nullptr;
  return iconpack::find(icpBuf, icpCount, sym);
}
bool icpIsActive(const char* id){ return id[0] ? !strcmp(icpActive, id) : icpActive[0] == 0; }
bool icpHasPack(const char* id){ return icpInstalled(id); }

// pilih pack ("" = Phosphor bawaan) dan simpan pilihan di SD_MMC. false = gagal, pilihan lama tetap.
bool icpUse(const char* id){
  if(!sdReady) return false;
  icpBootDone = true;
  if(!id[0]){
    icpClearActive();
    if(SD_MMC.exists(ICP_CFG)) SD_MMC.remove(ICP_CFG);
    icpDropCaches();
    return true;
  }
  if(!icpLoadActive(id)) return false;
  char line[28]; snprintf(line, sizeof(line), "%s\n", id);
  if(!icpWriteAll(ICP_CFG, (const uint8_t*)line, strlen(line))){
    icpClearActive(); return false;            // pilihan tak bisa disimpan -> jangan berpura-pura aktif
  }
  icpDropCaches();
  return true;
}
// hapus berkas pack; bila sedang aktif kembali ke Phosphor
bool icpRemovePack(const char* id){
  char p[56]; if(!sdReady || !icpPathOf(id, p, sizeof(p))) return false;
  bool wasActive = !strcmp(icpActive, id);
  if(wasActive) icpUse("");
  if(SD_MMC.exists(p)) SD_MMC.remove(p);
  return true;
}
// pasang pack dari buffer unduhan: cek SHA-256 + format, lalu tulis ke SD_MMC.
// 0 = ok, 1 = SHA salah, 2 = format salah, 3 = gagal menulis FFat
int icpInstall(const char* id, const uint8_t* data, size_t len, const char* shaHex){
  unsigned char dg[32]; mbedtls_sha256(data, len, dg, 0);
  char hex[65]; nyxstore::toHex(dg, 32, hex);
  if(strcmp(hex, shaHex) != 0) return 1;
  int cnt = 0;
  if(!iconpack::validate(data, len, &cnt)) return 2;
  char p[56]; if(!icpPathOf(id, p, sizeof(p))) return 2;
  if(!icpWriteAll(p, data, len)) return 3;
  if(!strcmp(icpActive, id)) icpLoadActive(id);   // pack aktif diperbarui -> muat ulang
  icpDropCaches();
  return 0;
}
// salin 4 mask pratinjau (simbol 'p' 'm' 'k' '@') dari pack terpasang ke out (4*512 byte). Hasil: bit i = simbol i ada.
int icpPreview(const char* id, uint8_t* out){
  static const char SYMS[4] = { 'p', 'm', 'k', '@' };
  char p[56]; if(!icpPathOf(id, p, sizeof(p))) return 0;
  size_t len = 0; uint8_t* b = icpReadAll(p, &len);
  if(!b) return 0;
  int cnt = 0, got = 0;
  if(iconpack::validate(b, len, &cnt)){
    for(int i = 0; i < 4; i++){
      const uint8_t* m = iconpack::find(b, cnt, SYMS[i]);
      if(m){ memcpy(out + i * ICP_MASK_BYTES, m, ICP_MASK_BYTES); got |= (1 << i); }
    }
  }
  heap_caps_free(b);
  return got;
}
