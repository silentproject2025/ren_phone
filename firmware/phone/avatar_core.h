// =====================================================================
// avatar_core.h -- inti FOTO PROFIL di database + foto orang lain (Chat / Telepon).
// C++ murni tanpa Arduino/ESP-IDF supaya bisa diuji di PC (tests/avatar/test_avatar.cpp).
// Glue jaringan, LittleFS, dan UI ada di avatar_renphone.ino. Skema server: supabase/avatar.sql.
//
// FORMAT FOTO (sama dgn /owner_avatar.bin di owner_renphone.ino):
//   4 byte header  'N' 'A' 0x01 0x48(=72)   +   72*72 piksel RGB565 big-endian (10.368 byte)  = 10.372 byte
//   Dikirim sbg base64 (13.832 karakter). "rev" = CRC32 seluruh 10.372 byte, 8 hex huruf kecil.
//
// USERNAME : 3-16 karakter [A-Za-z0-9_.-] (sama dgn devreg_renphone.ino / setup.sql).
// =====================================================================
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "backup_cloud.h"          // bkB64Enc/Dec/Len, bkCloudJsonStr, bkCloudBuildAuth (sudah #pragma once)

#define AV_DIM        72
#define AV_PX_BYTES   (AV_DIM * AV_DIM * 2)           // 10368
#define AV_FILE_BYTES (4 + AV_PX_BYTES)               // 10372
#define AV_B64_LEN    13832                           // = bkB64Len(AV_FILE_BYTES)
#define AV_USER_MAX   16
#define AV_REV_LEN    8

// ---------------------------------------------------------------- CRC32 (IEEE, sama dgn zlib)
// Bertahap (utk membaca file dari LittleFS tanpa buffer sementara): c = 0xFFFFFFFF -> avCrcUpd... -> ~c
static inline uint32_t avCrcUpd(uint32_t c, const uint8_t* d, size_t n) {
  for (size_t i = 0; i < n; i++) {
    c ^= d[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(c & 1)));
  }
  return c;
}
static inline uint32_t avCrc32(const uint8_t* d, size_t n) { return ~avCrcUpd(0xFFFFFFFFu, d, n); }
static inline void avRevStr(uint32_t crc, char* out9) { snprintf(out9, 9, "%08x", (unsigned)crc); }

// ---------------------------------------------------------------- nama
static inline bool avNameOk(const char* n) {
  if (!n) return false;
  size_t l = strlen(n);
  if (l < 3 || l > AV_USER_MAX) return false;
  for (size_t i = 0; i < l; i++) {
    char c = n[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-')) return false;
  }
  return true;
}
static inline char avLow(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static inline bool avNameEq(const char* a, const char* b) {
  for (;; a++, b++) { if (avLow(*a) != avLow(*b)) return false; if (!*a) return true; }
}
// Nama file cache: huruf kecil, aman utk LittleFS. out >= 17.
static inline void avNameKey(const char* n, char* out) {
  size_t i = 0; for (; n[i] && i < AV_USER_MAX; i++) out[i] = avLow(n[i]);
  out[i] = 0;
}

// ---------------------------------------------------------------- berkas foto
static inline void avHeader(uint8_t* h4) { h4[0] = 'N'; h4[1] = 'A'; h4[2] = 1; h4[3] = (uint8_t)AV_DIM; }
static inline bool avHeaderOk(const uint8_t* h4) { return h4[0] == 'N' && h4[1] == 'A' && h4[2] == 1 && h4[3] == (uint8_t)AV_DIM; }
// px = 10.368 byte piksel -> file 10.372 byte (out harus AV_FILE_BYTES)
static inline void avMakeFile(const uint8_t* px, uint8_t* out) { avHeader(out); memcpy(out + 4, px, AV_PX_BYTES); }

// ---------------------------------------------------------------- permintaan (JSON)
// Ruang yang dibutuhkan avBuildPut.
#define AV_PUT_CAP (160 + AV_B64_LEN)
// {"p_device_id":"..","p_token":"..","p_data":"<b64>","p_rev":"xxxxxxxx"} ; 0 = gagal
static inline size_t avBuildPut(const uint8_t* file, const char* devId, const char* token, char* out, size_t cap) {
  if (cap < AV_PUT_CAP) return 0;
  uint32_t crc = avCrc32(file, AV_FILE_BYTES); char rev[9]; avRevStr(crc, rev);
  int p = snprintf(out, cap, "{\"p_device_id\":\"%.16s\",\"p_token\":\"%.64s\",\"p_data\":\"", devId, token);
  size_t e = bkB64Enc(file, AV_FILE_BYTES, out + p, cap - (size_t)p);
  if (e != AV_B64_LEN) return 0;
  p += (int)e;
  int q = snprintf(out + p, cap - (size_t)p, "\",\"p_rev\":\"%s\"}", rev);
  return (size_t)(p + q);
}
// {"p_username":"..","p_have":"rev"|null}
static inline size_t avBuildGetPublic(const char* user, const char* haveRev, char* out, size_t cap) {
  if (!avNameOk(user)) return 0;
  int p;
  if (haveRev && strlen(haveRev) == AV_REV_LEN) p = snprintf(out, cap, "{\"p_username\":\"%s\",\"p_have\":\"%s\"}", user, haveRev);
  else                                          p = snprintf(out, cap, "{\"p_username\":\"%s\",\"p_have\":null}", user);
  return (p > 0 && (size_t)p < cap) ? (size_t)p : 0;
}

// ---------------------------------------------------------------- balasan
#define AV_R_FAIL  0     // tak terbaca / bentuk salah
#define AV_R_NONE  1     // tidak ada foto
#define AV_R_SAME  2     // cache sudah terbaru
#define AV_R_OK    3     // ada foto (file terisi)
// Baca balasan get_avatar / get_my_avatar. file harus AV_FILE_BYTES. rev (9 byte) diisi kalau ada.
static inline int avParseGet(const char* j, size_t n, uint8_t* file, char* rev9) {
  if (rev9) rev9[0] = 0;
  const char* v; size_t vl;
  if (!bkCloudJsonStr(j, n, "status", &v, &vl)) return AV_R_FAIL;
  if (bkCloudJsonEq(v, vl, "none") || bkCloudJsonEq(v, vl, "invalid")) return AV_R_NONE;
  const bool same = bkCloudJsonEq(v, vl, "same"), ok = bkCloudJsonEq(v, vl, "ok");
  if (!same && !ok) return AV_R_FAIL;
  if (rev9 && bkCloudJsonStr(j, n, "rev", &v, &vl) && vl == AV_REV_LEN) {
    for (size_t i = 0; i < vl; i++) { char c = v[i]; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) { rev9[0] = 0; return AV_R_FAIL; } }
    memcpy(rev9, v, vl); rev9[vl] = 0;
  }
  if (same) return AV_R_SAME;
  if (!bkCloudJsonStr(j, n, "data", &v, &vl) || vl != AV_B64_LEN) return AV_R_FAIL;
  long got = bkB64Dec(v, vl, file, AV_FILE_BYTES);
  if (got != AV_FILE_BYTES || !avHeaderOk(file)) return AV_R_FAIL;
  // rev dari server harus cocok dgn isi (cegah cache rusak / balasan palsu yg tak konsisten)
  if (rev9 && rev9[0]) { char mine[9]; avRevStr(avCrc32(file, AV_FILE_BYTES), mine); if (strcmp(mine, rev9) != 0) return AV_R_FAIL; }
  return AV_R_OK;
}
// Balasan fungsi teks (put/delete): "ok" | "denied" | ... -> true kalau persis ok
static inline bool avReplyOk(const char* j, size_t n) {
  char s[24]; return bkCloudPlainStr(j, n, s, sizeof(s)) && strcmp(s, "ok") == 0;
}

// ---------------------------------------------------------------- cache foto orang lain (indeks LRU)
// Indeks kecil di RAM; piksel dimuat per entri di firmware. Murni logika supaya bisa diuji.
struct AvEntry {
  char     key[AV_USER_MAX + 1];   // nama huruf kecil ("" = slot kosong)
  char     rev[AV_REV_LEN + 1];    // rev foto yang ada di slot ("" = tak punya foto / belum diketahui)
  uint32_t used;                   // tick pemakaian terakhir (LRU)
  uint32_t checked;                // tick pengecekan server terakhir (0 = belum pernah)
  uint8_t  has;                    // 1 = foto ada & valid di slot
  uint8_t  none;                   // 1 = server bilang tak ada foto (jangan tanya terus-terusan)
};
static inline int avCacheFind(const AvEntry* e, int n, const char* name) {
  char k[AV_USER_MAX + 1]; avNameKey(name, k);
  for (int i = 0; i < n; i++) if (e[i].key[0] && strcmp(e[i].key, k) == 0) return i;
  return -1;
}
// Slot untuk nama baru: slot kosong dulu, kalau penuh yang paling lama dipakai.
static inline int avCacheSlot(AvEntry* e, int n) {
  int best = 0;
  for (int i = 0; i < n; i++) { if (!e[i].key[0]) return i; if (e[i].used < e[best].used) best = i; }
  return best;
}
// Perlu tanya server? Belum pernah dicek, atau sudah lewat ttlMs (dgn \"none\" lebih lama: noneTtlMs).
static inline bool avNeedCheck(const AvEntry& e, uint32_t nowMs, uint32_t ttlMs, uint32_t noneTtlMs) {
  if (e.checked == 0) return true;
  return (uint32_t)(nowMs - e.checked) >= (e.none ? noneTtlMs : ttlMs);
}
// Antrean nama yg harus dicek (tanpa duplikat, huruf besar-kecil diabaikan). true = ditambahkan.
static inline bool avQueuePush(char q[][AV_USER_MAX + 1], int& n, int cap, const char* name) {
  if (!avNameOk(name)) return false;
  char k[AV_USER_MAX + 1]; avNameKey(name, k);
  for (int i = 0; i < n; i++) if (strcmp(q[i], k) == 0) return false;
  if (n >= cap) return false;
  strcpy(q[n++], k); return true;
}
static inline void avQueuePop(char q[][AV_USER_MAX + 1], int& n, char* out) {
  if (n <= 0) { out[0] = 0; return; }
  strcpy(out, q[0]);
  for (int i = 1; i < n; i++) strcpy(q[i - 1], q[i]);
  n--;
}
