#ifndef GALLABEL_CORE_H
#define GALLABEL_CORE_H
// GALAI_V1: format berkas label foto Galeri hasil NPU Luckfox. Dipakai bersama oleh wpprep (penulis, Luckfox)
// dan gallery_renphone.ino (pembaca, HP) supaya format tidak bisa berbeda. Diuji: tests/galai.
//
// Berkas: <folder data>/.gal/labels.bin  (di HP: /.gal/labels.bin)
//   header 16 B : "NLB1" | jumlah rekaman u32 | versi u32 (=1) | cadangan u32       (little-endian)
//   rekaman 40 B: key u64 | kelas u16 | persen u8 | kategori u8 | nama[28] (ASCII, diakhiri NUL)
//   rekaman DIURUTKAN naik menurut key. key = gcKey64(path, ukuran, 0) -- sama dgn nama thumbnail (galcache_core.h).
//   kelas = GL_NONE (0xFFFF): foto sudah dicoba tapi tak ada label yakin (atau tak bisa didecode) -> jangan dicoba lagi.
#include <stdint.h>
#include <string.h>

#define GL_DIR     "/.gal"
#define GL_PATH    "/.gal/labels.bin"
#define GL_HDR     16
#define GL_REC     40
#define GL_NAME    28
#define GL_MAX     2000          // 2000 x 40 B = 80 KB; Galeri HP memuat paling banyak 1000 foto
#define GL_NONE    0xFFFF
#define GL_MIN_PCT 30            // di bawah ini label tidak dipercaya -> disimpan sebagai GL_NONE

// Urutan HARUS sama dgn CATS di firmware/spi_link/galai/convert_model.py (tes memeriksanya)
enum { GL_C_NONE = 0, GL_C_HEWAN, GL_C_MAKANAN, GL_C_PEMANDANGAN, GL_C_KENDARAAN, GL_C_ORANG, GL_C_TUMBUHAN, GL_C_COUNT };
static inline const char* glCatName(int c) {
  static const char* const n[GL_C_COUNT] = { "", "Hewan", "Makanan", "Pemandangan", "Kendaraan", "Orang", "Tumbuhan" };
  return (c > 0 && c < GL_C_COUNT) ? n[c] : "";
}

typedef struct { uint64_t key; uint16_t cls; uint8_t pct; uint8_t cat; char name[GL_NAME]; } GlRec;

static inline void glPutHdr(uint8_t* p, uint32_t count) {
  memset(p, 0, GL_HDR); memcpy(p, "NLB1", 4);
  for (int i = 0; i < 4; i++) p[4 + i] = (uint8_t)(count >> (8 * i));
  p[8] = 1;
}
// 1 = header sah dan ukuran berkas pas; *count terisi
static inline int glCheckHdr(const uint8_t* p, uint32_t fileLen, uint32_t* count) {
  if (fileLen < GL_HDR || memcmp(p, "NLB1", 4) != 0 || p[8] != 1) return 0;
  uint32_t n = 0; for (int i = 0; i < 4; i++) n |= (uint32_t)p[4 + i] << (8 * i);
  if (n > GL_MAX || (uint64_t)GL_HDR + (uint64_t)n * GL_REC != fileLen) return 0;
  *count = n; return 1;
}
static inline void glPutRec(uint8_t* p, const GlRec* r) {
  memset(p, 0, GL_REC);
  for (int i = 0; i < 8; i++) p[i] = (uint8_t)(r->key >> (8 * i));
  p[8] = (uint8_t)r->cls; p[9] = (uint8_t)(r->cls >> 8); p[10] = r->pct; p[11] = r->cat;
  memcpy(p + 12, r->name, GL_NAME); p[12 + GL_NAME - 1] = 0;
}
static inline void glGetRec(const uint8_t* p, GlRec* r) {
  r->key = 0; for (int i = 0; i < 8; i++) r->key |= (uint64_t)p[i] << (8 * i);
  r->cls = (uint16_t)(p[8] | (p[9] << 8)); r->pct = p[10]; r->cat = p[11];
  memcpy(r->name, p + 12, GL_NAME); r->name[GL_NAME - 1] = 0;
}
static inline uint64_t glRecKey(const uint8_t* p) { uint64_t k = 0; for (int i = 0; i < 8; i++) k |= (uint64_t)p[i] << (8 * i); return k; }
// recs = isi berkas tepat setelah header (n rekaman, terurut). 1 = ketemu (out terisi)
static inline int glFind(const uint8_t* recs, uint32_t n, uint64_t key, GlRec* out) {
  uint32_t lo = 0, hi = n;
  while (lo < hi) {
    uint32_t mid = (lo + hi) / 2; uint64_t k = glRecKey(recs + (size_t)mid * GL_REC);
    if (k < key) lo = mid + 1; else hi = mid;
  }
  if (lo < n && glRecKey(recs + (size_t)lo * GL_REC) == key) { glGetRec(recs + (size_t)lo * GL_REC, out); return 1; }
  return 0;
}
#endif
