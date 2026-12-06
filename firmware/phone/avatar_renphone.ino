// =====================================================================
// avatar_renphone.ino -- AVATAR_NET_V1: foto profil di database + foto orang lain di Chat / Telepon.
//
//   1. UNGGAH   Foto profil (owner_renphone.ino) dikirim ke Supabase (put_avatar). Syarat: foto baru dipilih
//               (antre sekali), ATAU foto lama + perangkat punya username dan isinya beda dgn yg terakhir terunggah.
//   2. PULIH    Foto lokal kosong (HP baru di-erase / flash ulang) -> unduh foto sendiri dgn kode perangkat + token
//               rahasia chip (get_my_avatar). Sekali per boot. Berhasil -> dipasang & disimpan seperti biasa.
//   3. HAPUS    Hapus foto di Profil -> hapus juga di database (delete_avatar), tertunda sampai ada WiFi.
//   4. ORANG LAIN  Chat memakai nama pengirim, Telepon memakai header SIP "X-Ren-User" (username). Foto diambil dari
//               get_avatar(username), disimpan di RAM (12 slot PSRAM) + LittleFS (/avc/<nama>.bin, maks 48 berkas).
//               Pengecekan ulang tiap 10 menit (balasan "same" sangat kecil). Tak ada foto -> kembali ke avatar huruf.
//
// KEAMANAN : foto TIDAK dienkripsi (memang utk dilihat orang). Publik hanya bila perangkat punya username.
//            Mengubah/menghapus foto butuh token turunan rahasia chip (sama dgn Backup). Lihat supabase/avatar.sql.
//            Pulih setelah erase hanya bisa kalau rahasia chip bertahan (eFuse unique ID). Tanpa itu token berubah
//            dan server menolak (sama seperti Backup cloud).
// Satu tugas jaringan pada satu waktu. Mati total bila RP_REG_URL kosong (devreg_conf.h).
// Logika murni: avatar_core.h (diuji di PC: tests/avatar/test_avatar.cpp).
//
// ATURAN PROYEK: fungsi publik hanya tipe primitif / LGFX_Sprite& ; deklarasi maju ada di phone.ino.
// Semua nama static berawalan av/Av supaya tak bentrok (semua .ino digabung jadi satu unit kompilasi).
// =====================================================================
#ifndef BK_YIELD
#define BK_YIELD() yield()              // backup_crypto.h (ikut ter-include lewat avatar_core.h) -> sama dgn backup_renphone.ino
#endif
#include "avatar_core.h"
#include "devreg_conf.h"
#include <Preferences.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <esp_heap_caps.h>

#define AV_MIN_UPTIME_MS  60000UL      // setelah devreg mendaftarkan perangkat (45 dtk)
#define AV_MIN_INT_BLOCK  12000        // blok RAM internal utk TLS (sama dgn Chat)
#define AV_CACHE_N        12
#define AV_Q_N            8
#define AV_TTL_MS         600000UL     // cek ulang foto orang tiap 10 menit
#define AV_NONE_TTL_MS    1800000UL    // "tak punya foto": tanya lagi 30 menit
#define AV_FILES_MAX      48
#define AV_NS             "avatar"
#define AV_DIR            "/avc"

#define AVJ_NONE    0
#define AVJ_PUT     1
#define AVJ_DEL     2
#define AVJ_RESTORE 3
#define AVJ_PEER    4

#define AVO_OK    0                    // selesai
#define AVO_RETRY 1                    // gagal sementara (jaringan / server sibuk)
#define AVO_PERM  2                    // ditolak permanen utk boot ini

static AvEntry   avC[AV_CACHE_N] EXT_RAM_BSS_ATTR;
static uint16_t* avPx[AV_CACHE_N];
static bool      avInit = false;
static char      avQ[AV_Q_N][AV_USER_MAX + 1] EXT_RAM_BSS_ATTR;
static int       avQn = 0;
static uint32_t  avTickN = 0;
static portMUX_TYPE avMux = portMUX_INITIALIZER_UNLOCKED;

static volatile bool avBusy = false, avDirty = false, avToastRestore = false;
static bool          avStateLoaded = false, avDelPending = false, avPend = false, avRestoreDone = false;
static bool          avCrcValid = false, avOwnBlocked = false;
static uint32_t      avUp = 0, avCrcLocal = 0;
static unsigned long avOwnNext = 0, avPeerNext = 0;
static uint8_t       avOwnFails = 0;
static uint32_t      avRetryMs = 0;        // jeda yg diminta task utk percobaan berikut

// ---- dari modul lain (deklarasi ulang aman; yg publik juga ada di phone.ino)
const char* devRegId();
const char* devRegName();
bool bkCloudToken(char* token65);
bool smEnsureContig(uint32_t need);
bool ownerHasAvatar();
bool ownerAvatarCopy(uint8_t* out);
bool ownerAvatarSetRaw(const uint8_t* px);
bool callKeyActive();

// ---------------------------------------------------------------- status sinkron (NVS)
static void avStateLoad() {
  if (avStateLoaded) return;
  avStateLoaded = true;
  Preferences p;
  if (p.begin(AV_NS, true)) { avUp = p.getUInt("up", 0); avDelPending = p.getBool("del", false); avPend = p.getBool("pend", false); p.end(); }
}
static void avStateSave() {
  Preferences p;
  if (p.begin(AV_NS, false)) { p.putUInt("up", avUp); p.putBool("del", avDelPending); p.putBool("pend", avPend); p.end(); }
}

// Dipanggil owner_renphone.ino saat foto diganti (has=true) atau dihapus (has=false).
void avatarOwnerChanged(bool has) {
  avStateLoad();
  avCrcValid = false; avRestoreDone = true; avOwnFails = 0; avOwnBlocked = false; avOwnNext = 0;
  if (has) { avPend = true;  avDelPending = false; }
  else     { avPend = false; avDelPending = true; avUp = 0; }
  avStateSave();
}

static uint8_t* avAlloc(size_t n) { return (uint8_t*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

// CRC32 berkas foto sendiri (header + piksel) -- sama persis dgn yg dihitung server/klien lain.
static bool avCrcOfOwner(uint32_t* out) {
  uint8_t* f = avAlloc(AV_FILE_BYTES);
  if (!f) return false;
  bool ok = ownerAvatarCopy(f + 4);
  if (ok) { avHeader(f); *out = avCrc32(f, AV_FILE_BYTES); }
  free(f);
  return ok;
}

// ---------------------------------------------------------------- HTTP
struct AvSink : public Stream {
  uint8_t* b; size_t cap, n; bool over;
  size_t write(uint8_t c) override { if (n < cap) b[n++] = c; else over = true; return 1; }
  size_t write(const uint8_t* p, size_t l) override {
    size_t k = (n + l <= cap) ? l : (cap - n); if (k) { memcpy(b + n, p, k); n += k; }
    if (k < l) over = true;
    return l;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

// POST JSON ke RPC. Kode HTTP (<0 = gagal). *resp = buffer PSRAM (bebaskan pemanggil) atau NULL.
static int avRpc(const char* fn, const char* body, size_t blen, char** resp, size_t* rn, size_t maxResp) {
  *resp = NULL; *rn = 0;
  WiFiClientSecure net;
#ifdef RP_REG_CA
  if (sizeof(RP_REG_CA) > 1) net.setCACert(RP_REG_CA); else net.setInsecure();
#else
  net.setInsecure();
#endif
  net.setTimeout(15);
  HTTPClient http; http.setTimeout(20000); http.setConnectTimeout(10000);
  String url = String(RP_REG_URL) + "/rest/v1/rpc/" + fn;
  if (!http.begin(net, url)) return -1;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("apikey", RP_REG_KEY);
  if (strncmp(RP_REG_KEY, "sb_", 3) != 0) http.addHeader("Authorization", String("Bearer ") + RP_REG_KEY);
  int code = http.POST((uint8_t*)body, blen);
  if (code >= 200 && code < 300) {
    uint8_t* rb = avAlloc(maxResp + 1);
    if (rb) {
      AvSink sk; sk.b = rb; sk.cap = maxResp; sk.n = 0; sk.over = false;
      http.writeToStream(&sk);
      if (sk.over) { free(rb); code = -2; }
      else { rb[sk.n] = 0; *resp = (char*)rb; *rn = sk.n; }
    } else code = -3;
  }
  Serial.printf("[avatar] %s -> %d\n", fn, code);
  http.end();
  return code;
}
static inline bool avHttpOk(int code) { return code >= 200 && code < 300; }

// ---------------------------------------------------------------- cache orang lain
static bool avCacheAlloc() {
  if (avInit) return true;
  for (int i = 0; i < AV_CACHE_N; i++) {
    avPx[i] = (uint16_t*)avAlloc(AV_PX_BYTES);
    if (!avPx[i]) { for (int k = 0; k < i; k++) { free(avPx[k]); avPx[k] = nullptr; } return false; }
  }
  memset(avC, 0, sizeof(avC));
  avInit = true;
  return true;
}

static void avPath(const char* key, char* out, size_t n) { snprintf(out, n, AV_DIR "/%s.bin", key); }

// Baca berkas cache ke px; rev9 diisi CRC-nya. false = tidak ada / rusak.
static bool avLoadFile(const char* key, uint16_t* px, char* rev9) {
  if (!ffatReady) return false;
  char path[48]; avPath(key, path, sizeof(path));
  File f = LittleFS.open(path, FILE_READ);
  if (!f) return false;
  uint8_t h[4];
  bool ok = ((size_t)f.size() == (size_t)AV_FILE_BYTES) && f.read(h, 4) == 4 && avHeaderOk(h)
            && f.read((uint8_t*)px, AV_PX_BYTES) == (int)AV_PX_BYTES;
  f.close();
  if (!ok) { LittleFS.remove(path); return false; }
  uint32_t c = avCrcUpd(0xFFFFFFFFu, h, 4); c = ~avCrcUpd(c, (const uint8_t*)px, AV_PX_BYTES);
  avRevStr(c, rev9);
  return true;
}
static void avSaveFile(const char* key, const uint8_t* file) {
  if (!ffatReady) return;
  if (!LittleFS.exists(AV_DIR)) LittleFS.mkdir(AV_DIR);
  char path[48]; avPath(key, path, sizeof(path));
  File f = LittleFS.open(path, FILE_WRITE);
  if (!f) return;
  f.write(file, AV_FILE_BYTES);
  f.close();
}
static void avDropFile(const char* key) {
  if (!ffatReady) return;
  char path[48]; avPath(key, path, sizeof(path));
  if (LittleFS.exists(path)) LittleFS.remove(path);
}
// Buang satu berkas yg tak ada di RAM bila jumlahnya > AV_FILES_MAX.
static void avPrune() {
  if (!ffatReady) return;
  File d = LittleFS.open(AV_DIR);
  if (!d) return;
  int cnt = 0; char victim[48] = "";
  for (File e = d.openNextFile(); e; e = d.openNextFile()) {
    cnt++;
    if (!victim[0]) {
      String nm = e.name(); int sl = nm.lastIndexOf('/'); if (sl >= 0) nm = nm.substring(sl + 1);
      int dot = nm.lastIndexOf('.'); String key = dot > 0 ? nm.substring(0, dot) : nm;
      bool inRam = false;
      taskENTER_CRITICAL(&avMux); inRam = avCacheFind(avC, AV_CACHE_N, key.c_str()) >= 0; taskEXIT_CRITICAL(&avMux);
      if (!inRam) snprintf(victim, sizeof(victim), AV_DIR "/%s", nm.c_str());
    }
    e.close();
  }
  d.close();
  if (cnt > AV_FILES_MAX && victim[0]) LittleFS.remove(victim);
}

// Slot utk nama (membuat bila belum ada). created = true bila slot baru (isi masih kosong).
static int avSlotFor(const char* name, bool create, bool* created) {
  if (created) *created = false;
  int i;
  taskENTER_CRITICAL(&avMux);
  i = avCacheFind(avC, AV_CACHE_N, name);
  if (i < 0 && create) {
    i = avCacheSlot(avC, AV_CACHE_N);
    memset(&avC[i], 0, sizeof(AvEntry));
    avNameKey(name, avC[i].key);
    if (created) *created = true;
  }
  taskEXIT_CRITICAL(&avMux);
  return i;
}

// ---------------------------------------------------------------- API gambar (Chat / Telepon)
// Gambar foto orang bernama `name` (username) sbg lingkaran. false = belum ada foto (pemanggil menggambar avatar huruf).
// Efek samping: mengantre pengambilan / pengecekan ulang ke server, dan satu kali redraw saat foto tiba.
bool avatarPeerDraw(LGFX_Sprite& s, const char* name, int cx, int cy, int r) {
  if (sizeof(RP_REG_URL) <= 1 || !avNameOk(name)) return false;
  if (!avCacheAlloc()) return false;
  bool created;
  int i = avSlotFor(name, true, &created);
  if (created) {                                          // slot baru: coba muat dari LittleFS (sekali)
    char key[AV_USER_MAX + 1], rev[9]; avNameKey(name, key);
    if (avLoadFile(key, avPx[i], rev)) {
      taskENTER_CRITICAL(&avMux);
      if (!strcmp(avC[i].key, key)) { strcpy(avC[i].rev, rev); avC[i].has = 1; }
      taskEXIT_CRITICAL(&avMux);
    }
  }
  bool has;
  taskENTER_CRITICAL(&avMux);
  avC[i].used = ++avTickN;
  has = avC[i].has != 0;
  bool need = avNeedCheck(avC[i], millis(), AV_TTL_MS, AV_NONE_TTL_MS);
  if (need) avQueuePush(avQ, avQn, AV_Q_N, name);
  taskEXIT_CRITICAL(&avMux);
  if (!has) return false;
  ownerDrawAvatarPx(s, avPx[i], cx, cy, r);
  return true;
}

// ---------------------------------------------------------------- tugas jaringan
static int avRunPut(uint8_t* file, char* body) {
  char tok[65];
  if (!bkCloudToken(tok)) return AVO_PERM;
  if (!ownerAvatarCopy(file + 4)) { memset(tok, 0, sizeof(tok)); return AVO_PERM; }
  avHeader(file);
  size_t bl = avBuildPut(file, devRegId(), tok, body, AV_PUT_CAP + 16);
  memset(tok, 0, sizeof(tok));
  if (!bl) return AVO_PERM;
  char* resp = NULL; size_t rn = 0;
  int code = avRpc("put_avatar", body, bl, &resp, &rn, 128);
  char st[20] = "";
  if (avHttpOk(code) && resp) bkCloudPlainStr(resp, rn, st, sizeof(st));
  if (resp) free(resp);
  memset(body, 0, bl);
  if (!strcmp(st, "ok")) { avUp = avCrc32(file, AV_FILE_BYTES); avPend = false; avStateSave(); return AVO_OK; }
  if (!strcmp(st, "too_soon"))       { avRetryMs = 15000;  return AVO_RETRY; }
  if (!strcmp(st, "unknown_device")) { avRetryMs = 60000;  return AVO_RETRY; }   // devreg belum selesai mendaftar
  if (st[0]) return AVO_PERM;                                                    // denied / full / invalid
  return AVO_RETRY;
}

static int avRunDel() {
  char tok[65];
  if (!bkCloudToken(tok)) return AVO_PERM;
  char ab[200]; size_t al = bkCloudBuildAuth(devRegId(), tok, -1, ab, sizeof(ab));
  memset(tok, 0, sizeof(tok));
  char* resp = NULL; size_t rn = 0;
  int code = al ? avRpc("delete_avatar", ab, al, &resp, &rn, 128) : -4;
  char st[20] = "";
  if (avHttpOk(code) && resp) bkCloudPlainStr(resp, rn, st, sizeof(st));
  if (resp) free(resp);
  if (!strcmp(st, "ok") || !strcmp(st, "none")) { avDelPending = false; avStateSave(); return AVO_OK; }
  if (st[0]) return AVO_PERM;
  return AVO_RETRY;
}

static int avRunRestore(uint8_t* file) {
  char tok[65];
  if (!bkCloudToken(tok)) { avRestoreDone = true; return AVO_PERM; }
  char ab[200]; size_t al = bkCloudBuildAuth(devRegId(), tok, -1, ab, sizeof(ab));
  memset(tok, 0, sizeof(tok));
  char* resp = NULL; size_t rn = 0;
  int code = al ? avRpc("get_my_avatar", ab, al, &resp, &rn, AV_B64_LEN + 300) : -4;
  if (!avHttpOk(code) || !resp) { if (resp) free(resp); return AVO_RETRY; }
  char rev[9];
  int r = avParseGet(resp, rn, file, rev);
  free(resp);
  if (r == AV_R_NONE) { avRestoreDone = true; return AVO_OK; }
  if (r != AV_R_OK) return AVO_RETRY;
  if (ownerHasAvatar()) { avRestoreDone = true; return AVO_OK; }          // sementara itu user memilih foto sendiri: jangan timpa
  if (!ownerAvatarSetRaw(file + 4)) return AVO_RETRY;
  avUp = avCrc32(file, AV_FILE_BYTES); avPend = false; avCrcValid = false; avRestoreDone = true;
  avStateSave();
  avToastRestore = true; avDirty = true;
  return AVO_OK;
}

static int avRunPeer(uint8_t* file, char* body) {
  char name[AV_USER_MAX + 1];
  taskENTER_CRITICAL(&avMux); avQueuePop(avQ, avQn, name); taskEXIT_CRITICAL(&avMux);
  if (!name[0]) return AVO_OK;
  char have[9] = "";
  { int i = avSlotFor(name, false, nullptr);
    if (i >= 0) { taskENTER_CRITICAL(&avMux); if (avC[i].has) strcpy(have, avC[i].rev); taskEXIT_CRITICAL(&avMux); } }
  size_t bl = avBuildGetPublic(name, have[0] ? have : nullptr, body, 200);
  if (!bl) return AVO_OK;
  char* resp = NULL; size_t rn = 0;
  int code = avRpc("get_avatar", body, bl, &resp, &rn, AV_B64_LEN + 300);
  char rev[9] = "";
  int r = (avHttpOk(code) && resp) ? avParseGet(resp, rn, file, rev) : AV_R_FAIL;
  if (resp) free(resp);
  uint32_t now = millis();
  if (r == AV_R_FAIL) {                                                   // coba lagi sekitar 1 menit lagi
    int i = avSlotFor(name, true, nullptr);
    uint32_t t = now - AV_TTL_MS + 60000UL; if (!t) t = 1;
    taskENTER_CRITICAL(&avMux); avC[i].checked = t; taskEXIT_CRITICAL(&avMux);
    avRetryMs = 20000;
    return AVO_RETRY;
  }
  if (!now) now = 1;
  int i = avSlotFor(name, true, nullptr);
  char key[AV_USER_MAX + 1]; avNameKey(name, key);
  if (r == AV_R_OK) {
    taskENTER_CRITICAL(&avMux);
    if (!strcmp(avC[i].key, key)) {                                       // slot belum diambil nama lain
      memcpy(avPx[i], file + 4, AV_PX_BYTES);
      strcpy(avC[i].rev, rev); avC[i].has = 1; avC[i].none = 0; avC[i].checked = now;
    }
    taskEXIT_CRITICAL(&avMux);
    avSaveFile(key, file); avPrune();
    avDirty = true;
  } else if (r == AV_R_SAME) {
    taskENTER_CRITICAL(&avMux); avC[i].checked = now; avC[i].none = 0; taskEXIT_CRITICAL(&avMux);
  } else {                                                                // NONE
    bool had;
    taskENTER_CRITICAL(&avMux); had = avC[i].has != 0; avC[i].has = 0; avC[i].rev[0] = 0; avC[i].none = 1; avC[i].checked = now; taskEXIT_CRITICAL(&avMux);
    avDropFile(key);
    if (had) avDirty = true;
  }
  return AVO_OK;
}

static void avTask(void* arg) {
  int job = (int)(intptr_t)arg;
  uint8_t* file = avAlloc(AV_FILE_BYTES);
  char*    body = (char*)avAlloc(AV_PUT_CAP + 16);
  int res = AVO_RETRY;
  avRetryMs = 0;
  if (file && body) {
    switch (job) {
      case AVJ_PUT:     res = avRunPut(file, body);   break;
      case AVJ_DEL:     res = avRunDel();             break;
      case AVJ_RESTORE: res = avRunRestore(file);     break;
      case AVJ_PEER:    res = avRunPeer(file, body);  break;
    }
  }
  if (file) { memset(file, 0, AV_FILE_BYTES); free(file); }
  if (body) free(body);
  unsigned long now = millis();
  if (job == AVJ_PEER) {
    avPeerNext = now + (res == AVO_OK ? 600UL : (avRetryMs ? avRetryMs : 20000UL));
  } else {
    if (res == AVO_OK) { avOwnFails = 0; avOwnNext = now + 1000UL; }
    else if (res == AVO_PERM) { avOwnBlocked = true; }
    else {
      if (avOwnFails < 6) avOwnFails++;
      unsigned long d = avRetryMs ? avRetryMs : (30000UL << (avOwnFails > 4 ? 4 : avOwnFails - 1));
      avOwnNext = now + d;
      if (avOwnFails >= 6 && !avRetryMs) avOwnBlocked = true;            // menyerah sampai boot berikutnya
    }
  }
  avBusy = false;
  vTaskDelete(NULL);
}

// Dipanggil tiap putaran loop() -- murah bila tak ada pekerjaan.
void avatarTick() {
  if (sizeof(RP_REG_URL) <= 1) return;
  if (avDirty) { avDirty = false; needRedraw = true; }
  if (avToastRestore) { avToastRestore = false; showToast(RPTR("Foto profil dipulihkan dari database")); needRedraw = true; }
  if (avBusy) return;
  unsigned long now = millis();
  if (now < AV_MIN_UPTIME_MS) return;
  if (WiFi.status() != WL_CONNECTED) return;
  if (callKeyActive()) return;                                            // jangan ganggu audio panggilan yg sedang berjalan
  avStateLoad();

  int job = AVJ_NONE;
  const bool ownDue = !avOwnBlocked && (int32_t)(avOwnNext - now) <= 0;
  if (ownDue) {
    if (avDelPending) job = AVJ_DEL;
    else if (!ownerHasAvatar()) { if (!avRestoreDone) job = AVJ_RESTORE; }
    else {
      if (!avCrcValid) { avCrcValid = avCrcOfOwner(&avCrcLocal); }
      if (avCrcValid && avUp != avCrcLocal && (avPend || devRegName()[0])) job = AVJ_PUT;
      else if (avCrcValid && avPend && avUp == avCrcLocal) { avPend = false; avStateSave(); }   // sudah sama di server
    }
  }
  if (job == AVJ_NONE && avQn > 0 && (int32_t)(avPeerNext - now) <= 0) job = AVJ_PEER;
  if (job == AVJ_NONE) return;

  if (!smEnsureContig(AV_MIN_INT_BLOCK)) {                                // RAM sempit: coba lagi nanti
    if (job == AVJ_PEER) avPeerNext = now + 30000UL; else avOwnNext = now + 30000UL;
    return;
  }
  avBusy = true;
  if (xTaskCreatePinnedToCore(avTask, "avatar", 12288, (void*)(intptr_t)job, 1, NULL, 0) != pdPASS) {
    avBusy = false;
    if (job == AVJ_PEER) avPeerNext = now + 30000UL; else avOwnNext = now + 30000UL;
  }
}
