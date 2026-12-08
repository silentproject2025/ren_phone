// =====================================================================
// miner_core.h -- inti app BTC Miner (Stratum v1 + SHA256d)   // MINER_APP_V1
// =====================================================================
// Tanpa dependensi Arduino/ESP-IDF, jadi bisa dites di PC (tests/miner/run.sh).
//  * SHA256 dengan midstate: blok pertama header (64 byte) dihitung sekali per job,
//    tiap nonce hanya 2 kompresi (blok ke-2 header + hash kedua).
//  * Parser Stratum minimal: mining.subscribe (hasil), mining.set_difficulty, mining.notify.
//  * Pembuat header: coinbase -> merkle root -> 80 byte header (urutan byte sesuai Stratum v1).
// ATURAN PROYEK: fungsi publik di .ino hanya bertipe primitif; struct di sini hanya dipakai
// lewat variabel statis di miner_renphone.ino.
// =====================================================================
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

#ifndef MN_MAX_CB
#define MN_MAX_CB    4096    // byte maks coinb1 / coinb2 (PPLNS: coinbase dengan banyak output)
#endif
#ifndef MN_BSS
#define MN_BSS               // di firmware: EXT_RAM_BSS_ATTR (PSRAM)
#endif
#define MN_MAX_BR    20      // cabang merkle maks
#define MN_MAX_EN1   8       // byte maks extranonce1
#define MN_MAX_EN2   8       // byte maks extranonce2

// ---------------------------------------------------------------------
// SHA256
// ---------------------------------------------------------------------
static const uint32_t MN_K[64] = {
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
  0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
  0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
  0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
  0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
  0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
static const uint32_t MN_IV[8] = {
  0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };

static inline uint32_t mnRor(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
static inline uint32_t mnBswap(uint32_t x) {
  return (x >> 24) | ((x >> 8) & 0xFF00u) | ((x << 8) & 0xFF0000u) | (x << 24);
}

// st = keadaan (8 kata), w = 16 kata pesan (big-endian sudah diterjemahkan)
static void mnCompress(uint32_t st[8], const uint32_t in[16]) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++) w[i] = in[i];
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = mnRor(w[i-15], 7) ^ mnRor(w[i-15], 18) ^ (w[i-15] >> 3);
    uint32_t s1 = mnRor(w[i-2], 17) ^ mnRor(w[i-2], 19) ^ (w[i-2] >> 10);
    w[i] = w[i-16] + s0 + w[i-7] + s1;
  }
  uint32_t a = st[0], b = st[1], c = st[2], d = st[3], e = st[4], f = st[5], g = st[6], h = st[7];
  for (int i = 0; i < 64; i++) {
    uint32_t S1 = mnRor(e, 6) ^ mnRor(e, 11) ^ mnRor(e, 25);
    uint32_t ch = (e & f) ^ ((~e) & g);
    uint32_t t1 = h + S1 + ch + MN_K[i] + w[i];
    uint32_t S0 = mnRor(a, 2) ^ mnRor(a, 13) ^ mnRor(a, 22);
    uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t t2 = S0 + mj;
    h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  st[0] += a; st[1] += b; st[2] += c; st[3] += d; st[4] += e; st[5] += f; st[6] += g; st[7] += h;
}

static inline uint32_t mnLoadBE(const uint8_t* p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static inline void mnStoreBE(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

// SHA256 penuh untuk data sembarang panjang (dipakai coinbase + merkle; jarang dipanggil)
static void mnSha256(const uint8_t* d, size_t n, uint8_t out[32]) {
  uint32_t st[8]; memcpy(st, MN_IV, sizeof(st));
  uint32_t w[16];
  size_t i = 0;
  for (; i + 64 <= n; i += 64) {
    for (int k = 0; k < 16; k++) w[k] = mnLoadBE(d + i + (size_t)k * 4);
    mnCompress(st, w);
  }
  uint8_t tail[128]; size_t r = n - i;
  memcpy(tail, d + i, r);
  tail[r++] = 0x80;
  size_t tl = (r + 8 <= 64) ? 64 : 128;
  memset(tail + r, 0, tl - r);
  uint64_t bits = (uint64_t)n * 8ULL;
  for (int k = 0; k < 8; k++) tail[tl - 1 - (size_t)k] = (uint8_t)(bits >> (8 * k));
  for (size_t o = 0; o < tl; o += 64) {
    for (int k = 0; k < 16; k++) w[k] = mnLoadBE(tail + o + (size_t)k * 4);
    mnCompress(st, w);
  }
  for (int k = 0; k < 8; k++) mnStoreBE(out + k * 4, st[k]);
}
static void mnSha256d(const uint8_t* d, size_t n, uint8_t out[32]) {
  uint8_t t[32]; mnSha256(d, n, t); mnSha256(t, 32, out);
}

// ---------------------------------------------------------------------
// Heks
// ---------------------------------------------------------------------
static int mnHexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}
// n = jumlah karakter heks (genap). Mengembalikan jumlah byte, atau -1.
static int mnHexDecode(const char* s, size_t n, uint8_t* out, size_t cap) {
  if (n & 1) return -1;
  if (n / 2 > cap) return -1;
  for (size_t i = 0; i < n; i += 2) {
    int a = mnHexVal(s[i]), b = mnHexVal(s[i + 1]);
    if (a < 0 || b < 0) return -1;
    out[i / 2] = (uint8_t)((a << 4) | b);
  }
  return (int)(n / 2);
}
static void mnHexEncode(const uint8_t* d, size_t n, char* out) {
  static const char H[] = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) { out[i * 2] = H[d[i] >> 4]; out[i * 2 + 1] = H[d[i] & 15]; }
  out[n * 2] = 0;
}

// ---------------------------------------------------------------------
// JSON Stratum minimal
// ---------------------------------------------------------------------
// p menunjuk '['. Mengisi [*b, *e) = token ke-idx di kedalaman 1 (string TERMASUK tanda kutip,
// array TERMASUK kurung). Mengembalikan false jika tidak ada.
static bool mnItem(const char* p, int idx, const char** b, const char** e) {
  if (!p || *p != '[') return false;
  p++;
  int cur = 0;
  while (*p) {
    while (*p == ' ' || *p == ',' || *p == '\n' || *p == '\r' || *p == '\t') p++;
    if (*p == ']' || !*p) return false;
    const char* st = p;
    if (*p == '"') {
      p++;
      while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
      if (!*p) return false;
      p++;
    } else if (*p == '[' || *p == '{') {
      char open = *p, close = (open == '[') ? ']' : '}';
      int dep = 0;
      while (*p) {
        if (*p == '"') { p++; while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; } if (!*p) return false; }
        else if (*p == open) dep++;
        else if (*p == close) { dep--; if (dep == 0) { p++; break; } }
        p++;
      }
      if (dep != 0) return false;
    } else {
      while (*p && *p != ',' && *p != ']') p++;
    }
    if (cur == idx) { *b = st; *e = p; return true; }
    cur++;
  }
  return false;
}
// salin isi string (tanpa tanda kutip) ke out; mengembalikan panjang, atau -1
static int mnItemStr(const char* p, int idx, char* out, size_t cap) {
  const char *b, *e;
  if (!mnItem(p, idx, &b, &e)) return -1;
  if (e - b < 2 || *b != '"') return -1;
  size_t n = (size_t)(e - b) - 2;
  if (n + 1 > cap) return -1;
  memcpy(out, b + 1, n); out[n] = 0;
  return (int)n;
}
// cari "key":[ lalu kembalikan penunjuk ke '['
static const char* mnFindArr(const char* line, const char* key) {
  size_t kl = strlen(key);
  const char* p = line;
  while ((p = strstr(p, key)) != NULL) {
    const char* q = p + kl;
    while (*q == ' ' || *q == ':') q++;
    if (*q == '[') return q;
    p = q;
  }
  return NULL;
}
static bool mnHasMethod(const char* line, const char* m) {
  const char* p = strstr(line, "\"method\"");
  if (!p) return false;
  return strstr(p, m) != NULL;
}
// id numerik pesan (-1 jika null/tidak ada)
static int mnMsgId(const char* line) {
  const char* p = strstr(line, "\"id\"");
  if (!p) return -1;
  p += 4;
  while (*p == ' ' || *p == ':') p++;
  if (*p < '0' || *p > '9') return -1;
  return atoi(p);
}
// "result":true ?
static bool mnResultTrue(const char* line) {
  const char* p = strstr(line, "\"result\"");
  if (!p) return false;
  p += 8;
  while (*p == ' ' || *p == ':') p++;
  return strncmp(p, "true", 4) == 0;
}

// ---------------------------------------------------------------------
// Job Stratum
// ---------------------------------------------------------------------
struct MnJob {
  char     id[48];
  uint8_t  prev[32];            // urutan byte header
  uint8_t  cb1[MN_MAX_CB]; int cb1n;
  uint8_t  cb2[MN_MAX_CB]; int cb2n;
  uint8_t  br[MN_MAX_BR][32]; int brn;
  uint32_t version, nbits, ntime;
  bool     clean;
};

// mining.set_difficulty -> true jika ketemu
static bool mnParseDifficulty(const char* line, double* diff) {
  if (!mnHasMethod(line, "mining.set_difficulty")) return false;
  const char* a = mnFindArr(line, "\"params\"");
  if (!a) return false;
  const char *b, *e;
  if (!mnItem(a, 0, &b, &e)) return false;
  double d = atof(b);
  if (!(d > 0.0)) return false;
  *diff = d;
  return true;
}

// hasil mining.subscribe: ["...", "extranonce1", en2size] di dalam "result":[...]
static bool mnParseSubscribe(const char* line, uint8_t* en1, int* en1n, int* en2sz) {
  const char* a = mnFindArr(line, "\"result\"");
  if (!a) return false;
  char hx[2 * MN_MAX_EN1 + 4];
  int n = mnItemStr(a, 1, hx, sizeof(hx));
  if (n < 0) return false;
  int bn = mnHexDecode(hx, (size_t)n, en1, MN_MAX_EN1);
  if (bn < 0) return false;
  const char *b, *e;
  if (!mnItem(a, 2, &b, &e)) return false;
  int sz = atoi(b);
  if (sz < 1 || sz > MN_MAX_EN2) return false;
  *en1n = bn; *en2sz = sz;
  return true;
}

// stratum prevhash (8 kata, byte tiap kata terbalik terhadap header) -> byte header
static void mnPrevToHeader(const uint8_t in[32], uint8_t out[32]) {
  for (int w = 0; w < 8; w++)
    for (int k = 0; k < 4; k++) out[w * 4 + k] = in[w * 4 + (3 - k)];
}
// versi/nbits/ntime dikirim sebagai heks big-endian 8 digit
static bool mnHex32(const char* s, uint32_t* v) {
  uint8_t t[4];
  if (mnHexDecode(s, 8, t, 4) != 4) return false;
  *v = mnLoadBE(t);
  return true;
}

static bool mnParseNotify(const char* line, MnJob* j) {
  if (!mnHasMethod(line, "mining.notify")) return false;
  const char* a = mnFindArr(line, "\"params\"");
  if (!a) return false;
  static char big[2 * MN_MAX_CB + 8] MN_BSS;
  char tmp[72];
  int n = mnItemStr(a, 0, j->id, sizeof(j->id));
  if (n <= 0) return false;
  n = mnItemStr(a, 1, tmp, sizeof(tmp));
  uint8_t pv[32];
  if (n != 64 || mnHexDecode(tmp, 64, pv, 32) != 32) return false;
  mnPrevToHeader(pv, j->prev);
  n = mnItemStr(a, 2, big, sizeof(big));
  if (n < 0) return false;
  j->cb1n = mnHexDecode(big, (size_t)n, j->cb1, MN_MAX_CB);
  if (j->cb1n < 0) return false;
  n = mnItemStr(a, 3, big, sizeof(big));
  if (n < 0) return false;
  j->cb2n = mnHexDecode(big, (size_t)n, j->cb2, MN_MAX_CB);
  if (j->cb2n < 0) return false;
  const char *bb, *be;
  if (!mnItem(a, 4, &bb, &be) || *bb != '[') return false;
  j->brn = 0;
  for (int i = 0; ; i++) {
    n = mnItemStr(bb, i, tmp, sizeof(tmp));
    if (n < 0) break;
    if (j->brn >= MN_MAX_BR || n != 64 || mnHexDecode(tmp, 64, j->br[j->brn], 32) != 32) return false;
    j->brn++;
  }
  if (mnItemStr(a, 5, tmp, sizeof(tmp)) != 8 || !mnHex32(tmp, &j->version)) return false;
  if (mnItemStr(a, 6, tmp, sizeof(tmp)) != 8 || !mnHex32(tmp, &j->nbits)) return false;
  if (mnItemStr(a, 7, tmp, sizeof(tmp)) != 8 || !mnHex32(tmp, &j->ntime)) return false;
  const char *cb, *ce;
  j->clean = (mnItem(a, 8, &cb, &ce) && strncmp(cb, "true", 4) == 0);
  return true;
}

// ---------------------------------------------------------------------
// Header + midstate
// ---------------------------------------------------------------------
// coinbase = cb1 + en1 + en2 + cb2 -> merkle root -> header 80 byte (nonce = 0)
static bool mnBuildHeader(const MnJob* j, const uint8_t* en1, int en1n,
                          const uint8_t* en2, int en2n, uint8_t hdr[80]) {
  static uint8_t cb[2 * MN_MAX_CB + MN_MAX_EN1 + MN_MAX_EN2] MN_BSS;
  int tot = j->cb1n + en1n + en2n + j->cb2n;
  if (tot > (int)sizeof(cb)) return false;
  int o = 0;
  memcpy(cb + o, j->cb1, (size_t)j->cb1n); o += j->cb1n;
  memcpy(cb + o, en1, (size_t)en1n);       o += en1n;
  memcpy(cb + o, en2, (size_t)en2n);       o += en2n;
  memcpy(cb + o, j->cb2, (size_t)j->cb2n); o += j->cb2n;
  uint8_t root[32];
  mnSha256d(cb, (size_t)o, root);
  for (int i = 0; i < j->brn; i++) {
    uint8_t cat[64];
    memcpy(cat, root, 32); memcpy(cat + 32, j->br[i], 32);
    mnSha256d(cat, 64, root);
  }
  hdr[0] = (uint8_t)j->version; hdr[1] = (uint8_t)(j->version >> 8);
  hdr[2] = (uint8_t)(j->version >> 16); hdr[3] = (uint8_t)(j->version >> 24);
  memcpy(hdr + 4, j->prev, 32);
  memcpy(hdr + 36, root, 32);
  hdr[68] = (uint8_t)j->ntime; hdr[69] = (uint8_t)(j->ntime >> 8);
  hdr[70] = (uint8_t)(j->ntime >> 16); hdr[71] = (uint8_t)(j->ntime >> 24);
  hdr[72] = (uint8_t)j->nbits; hdr[73] = (uint8_t)(j->nbits >> 8);
  hdr[74] = (uint8_t)(j->nbits >> 16); hdr[75] = (uint8_t)(j->nbits >> 24);
  hdr[76] = hdr[77] = hdr[78] = hdr[79] = 0;
  return true;
}

// ---------------------------------------------------------------------
// Target & pemindaian nonce
// ---------------------------------------------------------------------
// target = 0xFFFF * 2^208 / diff, 32 byte big-endian
static void mnTargetFromDiff(double diff, uint8_t out[32]) {
  if (!(diff > 0.0)) diff = 1.0;
  double v = (65535.0 / diff) * ldexp(1.0, 208);
  if (v >= ldexp(1.0, 256)) { memset(out, 0xFF, 32); return; }
  double x = v;
  for (int i = 0; i < 32; i++) {
    double w = ldexp(1.0, 8 * (31 - i));
    double q = floor(x / w);
    if (q > 255.0) q = 255.0;
    if (q < 0.0) q = 0.0;
    out[i] = (uint8_t)q;
    x -= q * w;
  }
}
// kesulitan yang dicapai oleh hash 32 byte big-endian (angka hash)
static double mnDiffOfHash(const uint8_t be[32]) {
  double hv = 0.0;
  for (int i = 0; i < 32; i++) hv = hv * 256.0 + (double)be[i];
  if (hv <= 0.0) return 1e300;
  return (65535.0 * ldexp(1.0, 208)) / hv;
}

struct MnCtx {
  uint32_t mid[8];       // midstate setelah blok pertama header
  uint32_t tail[3];      // kata 16..18 header (merkle tail, ntime, nbits) big-endian
  uint8_t  target[32];   // target share, big-endian
  uint32_t tgtTop;       // 32 bit teratas target
  uint64_t bestTop64;    // hash terbaik yang pernah terlihat (64 bit teratas; makin kecil makin baik)
};

static void mnCtxInit(MnCtx* c, const uint8_t hdr[80], double diff) {
  memcpy(c->mid, MN_IV, sizeof(c->mid));
  uint32_t w[16];
  for (int i = 0; i < 16; i++) w[i] = mnLoadBE(hdr + i * 4);
  mnCompress(c->mid, w);
  for (int i = 0; i < 3; i++) c->tail[i] = mnLoadBE(hdr + 64 + i * 4);
  mnTargetFromDiff(diff, c->target);
  c->tgtTop = mnLoadBE(c->target);
}
static void mnCtxSetDiff(MnCtx* c, double diff) {
  mnTargetFromDiff(diff, c->target);
  c->tgtTop = mnLoadBE(c->target);
}

// hash satu nonce -> h[8] (kata keluaran SHA256 kedua; digest = h big-endian)
static inline void mnHashNonce(const MnCtx* c, uint32_t nonce, uint32_t h[8]) {
  uint32_t w[16];
  uint32_t st[8];
  memcpy(st, c->mid, sizeof(st));
  w[0] = c->tail[0]; w[1] = c->tail[1]; w[2] = c->tail[2];
  w[3] = mnBswap(nonce);                      // nonce disimpan little-endian di header
  w[4] = 0x80000000u;
  for (int i = 5; i < 15; i++) w[i] = 0;
  w[15] = 640;                                // 80 byte
  mnCompress(st, w);
  for (int i = 0; i < 8; i++) w[i] = st[i];
  w[8] = 0x80000000u;
  for (int i = 9; i < 15; i++) w[i] = 0;
  w[15] = 256;
  memcpy(h, MN_IV, 8 * sizeof(uint32_t));
  mnCompress(h, w);
}

// Pindai [n0, n0+cnt). Mengembalikan true jika ada nonce yang memenuhi target share
// (nonce di *found). Selalu memperbarui bestTop64.
static bool mnScan(MnCtx* c, uint32_t n0, uint32_t cnt, uint32_t* found) {
  uint32_t h[8];
  for (uint32_t i = 0; i < cnt; i++) {
    uint32_t nonce = n0 + i;
    mnHashNonce(c, nonce, h);
    uint32_t top = mnBswap(h[7]);
    if (top <= c->tgtTop) {
      uint64_t t64 = ((uint64_t)top << 32) | mnBswap(h[6]);
      if (t64 < c->bestTop64) c->bestTop64 = t64;
      uint8_t be[32];
      for (int k = 0; k < 8; k++) mnStoreBE(be + k * 4, mnBswap(h[7 - k]));
      if (memcmp(be, c->target, 32) <= 0) { *found = nonce; return true; }
    } else if (top < 0x00100000u) {         // cukup kecil untuk dihitung sebagai "best difficulty"
      uint64_t t64 = ((uint64_t)top << 32) | mnBswap(h[6]);
      if (t64 < c->bestTop64) c->bestTop64 = t64;
    }
  }
  return false;
}
// kesulitan dari bestTop64 (perkiraan; presisi 64 bit teratas)
static double mnBestDiff(uint64_t top64) {
  if (top64 == 0 || top64 == ~0ULL) return 0.0;
  return 65535.0 * 65536.0 / (double)top64;
}

// string "KH/s" dsb
static void mnFmtRate(double hps, char* out, size_t cap) {
  if (hps >= 1e6)      snprintf(out, cap, "%.2f MH/s", hps / 1e6);
  else if (hps >= 1e3) snprintf(out, cap, "%.1f KH/s", hps / 1e3);
  else                 snprintf(out, cap, "%.0f H/s", hps);
}
// kesulitan dengan akhiran K/M/G/T
static void mnFmtDiff(double d, char* out, size_t cap) {
  if (d >= 1e12)      snprintf(out, cap, "%.2fT", d / 1e12);
  else if (d >= 1e9)  snprintf(out, cap, "%.2fG", d / 1e9);
  else if (d >= 1e6)  snprintf(out, cap, "%.2fM", d / 1e6);
  else if (d >= 1e3)  snprintf(out, cap, "%.2fK", d / 1e3);
  else                snprintf(out, cap, "%.2f", d);
}

// alamat BTC masuk akal? (pemeriksaan bentuk saja, bukan checksum)
static bool mnAddrOk(const char* a) {
  size_t n = strlen(a);
  if (n < 26 || n > 62) return false;
  for (size_t i = 0; i < n; i++) {
    char ch = a[i];
    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))) return false;
  }
  if (a[0] == '1' || a[0] == '3') return n <= 35;
  if ((a[0] == 'b' || a[0] == 'B') && (a[1] == 'c' || a[1] == 'C') && a[2] == '1') return true;
  return false;
}

// =====================================================================
// Duino-Coin (DUCO-S1): SHA1(last_hash + nonce desimal) == expected_hash     // MINER_DUCO_V1
// =====================================================================
static inline uint32_t mnRol(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

static void mnSha1Block(uint32_t h[5], const uint8_t b[64]) {
  uint32_t w[80];
  for (int i = 0; i < 16; i++) w[i] = mnLoadBE(b + i * 4);
  for (int i = 16; i < 80; i++) w[i] = mnRol(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
  uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4];
  for (int i = 0; i < 80; i++) {
    uint32_t f, k;
    if (i < 20)      { f = (bb & c) | ((~bb) & d);           k = 0x5A827999u; }
    else if (i < 40) { f = bb ^ c ^ d;                       k = 0x6ED9EBA1u; }
    else if (i < 60) { f = (bb & c) | (bb & d) | (c & d);    k = 0x8F1BBCDCu; }
    else             { f = bb ^ c ^ d;                       k = 0xCA62C1D6u; }
    uint32_t t = mnRol(a, 5) + f + e + k + w[i];
    e = d; d = c; c = mnRol(bb, 30); bb = a; a = t;
  }
  h[0] += a; h[1] += bb; h[2] += c; h[3] += d; h[4] += e;
}
static const uint32_t MN_SHA1_IV[5] = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u };

// SHA1 untuk data pendek (<= 55 byte), dipakai tes
static void mnSha1Short(const uint8_t* d, size_t n, uint8_t out[20]) {
  uint8_t b[64]; memset(b, 0, sizeof(b));
  if (n > 55) n = 55;
  memcpy(b, d, n); b[n] = 0x80;
  uint32_t bits = (uint32_t)n * 8u;
  b[62] = (uint8_t)(bits >> 8); b[63] = (uint8_t)bits;
  uint32_t h[5]; memcpy(h, MN_SHA1_IV, sizeof(h));
  mnSha1Block(h, b);
  for (int i = 0; i < 5; i++) mnStoreBE(out + i * 4, h[i]);
}

struct MnDuco {
  uint8_t  blk[64];      // 40 karakter last_hash (ASCII) di depan
  uint32_t exp[5];       // expected_hash (20 byte) sebagai 5 kata
};

// "last,expected,diff" -> job. last = 40 karakter heks (dipakai sebagai TEKS), expected = 40 heks.
static bool mnDucoParseJob(const char* line, MnDuco* j, uint32_t* diff) {
  size_t n = strlen(line);
  if (n < 83) return false;
  if (line[40] != ',' || line[81] != ',') return false;
  for (int i = 0; i < 40; i++) if (mnHexVal(line[i]) < 0) return false;
  uint8_t e[20];
  if (mnHexDecode(line + 41, 40, e, 20) != 20) return false;
  long dv = atol(line + 82);
  if (dv < 1) return false;
  if (dv > 40000000L) dv = 40000000L;
  memset(j->blk, 0, sizeof(j->blk));
  memcpy(j->blk, line, 40);
  for (int i = 0; i < 5; i++) j->exp[i] = mnLoadBE(e + i * 4);
  *diff = (uint32_t)dv;
  return true;
}

// ---- SHA1 cepat khusus DUCO-S1 (MINER_DUCO_FAST_V1) ----
//  * 40 byte pertama blok (last_hash) tetap selama satu job -> w[0..9] tetap, jadi
//    10 ronde pertama dihitung SEKALI per panggilan, bukan per nonce (hemat 10/80 ronde).
//  * Jadwal pesan bergulir 16 kata (bukan w[80]) + 80 ronde di-unroll tanpa percabangan.
//  * Hasil identik dengan mnSha1Block (dites di PC terhadap versi referensi).
#ifndef MN_HOT
#define MN_HOT               // di firmware: IRAM_ATTR (loop panas di RAM internal)
#endif
// Build Arduino memakai -Os; loop hash ini jauh lebih cepat dengan -O2 (diukur di PC: ~2x)
#if defined(__GNUC__) && !defined(__clang__)
#define MN_FAST __attribute__((optimize("O2")))
#else
#define MN_FAST
#endif
#define MN_W(i)   w[(i) & 15]
#define MN_WX(i)  (MN_W(i) = mnRol(MN_W((i) - 3) ^ MN_W((i) - 8) ^ MN_W((i) - 14) ^ MN_W(i), 1))
#define MN_F1(b,c,d) ((d) ^ ((b) & ((c) ^ (d))))
#define MN_F2(b,c,d) ((b) ^ (c) ^ (d))
#define MN_F3(b,c,d) (((b) & (c)) | ((d) & ((b) | (c))))
#define MN_RD(a,b,c,d,e,F,K,W) do { (e) += mnRol((a), 5) + F((b),(c),(d)) + (K) + (W); (b) = mnRol((b), 30); } while (0)
#define MN_R5(F,K,i,WM) do { \
    MN_RD(a,b,c,d,e,F,K,WM((i)+0)); MN_RD(e,a,b,c,d,F,K,WM((i)+1)); MN_RD(d,e,a,b,c,F,K,WM((i)+2)); \
    MN_RD(c,d,e,a,b,F,K,WM((i)+3)); MN_RD(b,c,d,e,a,F,K,WM((i)+4)); } while (0)
#define MN_K1 0x5A827999u
#define MN_K2 0x6ED9EBA1u
#define MN_K3 0x8F1BBCDCu
#define MN_K4 0xCA62C1D6u

// Cari nonce di [n0, n0+cnt). true jika SHA1(last + nonce) == expected.
static MN_HOT MN_FAST bool mnDucoScan(const MnDuco* job, uint32_t n0, uint32_t cnt, uint32_t* found) {
  uint8_t m[64]; memcpy(m, job->blk, 64);
  char t[12];
  int nl = snprintf(t, sizeof(t), "%u", (unsigned)n0);
  if (nl < 1 || nl > 10) return false;
  memcpy(m + 40, t, (size_t)nl);
  #define MN_DUCO_PAD() do { \
    m[40 + nl] = 0x80; \
    for (int i_ = 41 + nl; i_ < 64; i_++) m[i_] = 0; \
    uint32_t bits_ = (uint32_t)(40 + nl) * 8u; \
    m[62] = (uint8_t)(bits_ >> 8); m[63] = (uint8_t)bits_; } while (0)
  MN_DUCO_PAD();

  // ---- pra-hitung: w[0..9] dan state setelah ronde 0..9 (tetap untuk seluruh job) ----
  uint32_t w0[10];
  for (int i = 0; i < 10; i++) w0[i] = mnLoadBE(m + i * 4);
  uint32_t s0, s1, s2, s3, s4;
  {
    uint32_t w[16];
    for (int i = 0; i < 10; i++) w[i] = w0[i];
    uint32_t a = MN_SHA1_IV[0], b = MN_SHA1_IV[1], c = MN_SHA1_IV[2], d = MN_SHA1_IV[3], e = MN_SHA1_IV[4];
    MN_R5(MN_F1, MN_K1, 0, MN_W); MN_R5(MN_F1, MN_K1, 5, MN_W);
    s0 = a; s1 = b; s2 = c; s3 = d; s4 = e;
  }
  const uint32_t e0 = job->exp[0] - MN_SHA1_IV[0], e1 = job->exp[1] - MN_SHA1_IV[1], e2 = job->exp[2] - MN_SHA1_IV[2],
                 e3 = job->exp[3] - MN_SHA1_IV[3], e4 = job->exp[4] - MN_SHA1_IV[4];

  uint32_t nonce = n0;
  for (uint32_t i = 0; i < cnt; i++, nonce++) {
    uint32_t w[16];
    for (int k = 0; k < 10; k++) w[k] = w0[k];
    for (int k = 10; k < 16; k++) w[k] = mnLoadBE(m + k * 4);
    uint32_t a = s0, b = s1, c = s2, d = s3, e = s4;
    MN_RD(a,b,c,d,e,MN_F1,MN_K1,MN_W(10)); MN_RD(e,a,b,c,d,MN_F1,MN_K1,MN_W(11)); MN_RD(d,e,a,b,c,MN_F1,MN_K1,MN_W(12));
    MN_RD(c,d,e,a,b,MN_F1,MN_K1,MN_W(13)); MN_RD(b,c,d,e,a,MN_F1,MN_K1,MN_W(14));
    MN_RD(a,b,c,d,e,MN_F1,MN_K1,MN_W(15)); MN_RD(e,a,b,c,d,MN_F1,MN_K1,MN_WX(16)); MN_RD(d,e,a,b,c,MN_F1,MN_K1,MN_WX(17));
    MN_RD(c,d,e,a,b,MN_F1,MN_K1,MN_WX(18)); MN_RD(b,c,d,e,a,MN_F1,MN_K1,MN_WX(19));
    MN_R5(MN_F2, MN_K2, 20, MN_WX); MN_R5(MN_F2, MN_K2, 25, MN_WX); MN_R5(MN_F2, MN_K2, 30, MN_WX); MN_R5(MN_F2, MN_K2, 35, MN_WX);
    MN_R5(MN_F3, MN_K3, 40, MN_WX); MN_R5(MN_F3, MN_K3, 45, MN_WX); MN_R5(MN_F3, MN_K3, 50, MN_WX); MN_R5(MN_F3, MN_K3, 55, MN_WX);
    MN_R5(MN_F2, MN_K4, 60, MN_WX); MN_R5(MN_F2, MN_K4, 65, MN_WX); MN_R5(MN_F2, MN_K4, 70, MN_WX);
    MN_RD(a,b,c,d,e,MN_F2,MN_K4,MN_WX(75));
    // tolak dini: kata hasil ke-5 = rol(nilai ronde 75, 30) -> 4 ronde terakhir hanya untuk kandidat
    if (mnRol(e, 30) == e4) {
      MN_RD(e,a,b,c,d,MN_F2,MN_K4,MN_WX(76)); MN_RD(d,e,a,b,c,MN_F2,MN_K4,MN_WX(77));
      MN_RD(c,d,e,a,b,MN_F2,MN_K4,MN_WX(78)); MN_RD(b,c,d,e,a,MN_F2,MN_K4,MN_WX(79));
      if (a == e0 && b == e1 && c == e2 && d == e3 && e == e4) { *found = nonce; return true; }
    }
    // nonce berikutnya: tambah 1 pada digit desimal di m[40..]
    int p = 40 + nl - 1;
    while (p >= 40) { if (m[p] == '9') { m[p] = '0'; p--; } else { m[p]++; break; } }
    if (p < 40) {                                   // 99..9 -> 100..0 (satu digit lebih panjang)
      if (nl >= 10) return false;
      m[40] = '1'; for (int k = 1; k <= nl; k++) m[40 + k] = '0';
      nl++;
      MN_DUCO_PAD();
    }
  }
  #undef MN_DUCO_PAD
  return false;
}
#undef MN_W
#undef MN_WX
#undef MN_RD
#undef MN_R5

// ---- JSON datar: ambil nilai string / angka ("key":"value" / "key":123) ----
static bool mnJsonStr(const char* js, const char* key, char* out, size_t cap) {
  char pat[40]; snprintf(pat, sizeof(pat), "\"%s\"", key);
  const char* p = strstr(js, pat);
  if (!p) return false;
  p += strlen(pat);
  while (*p == ' ' || *p == ':') p++;
  if (*p != '"') return false;
  p++;
  size_t n = 0;
  while (*p && *p != '"' && n + 1 < cap) out[n++] = *p++;
  if (*p != '"') return false;
  out[n] = 0;
  return n > 0;
}
static bool mnJsonInt(const char* js, const char* key, long* v) {
  char pat[40]; snprintf(pat, sizeof(pat), "\"%s\"", key);
  const char* p = strstr(js, pat);
  if (!p) return false;
  p += strlen(pat);
  while (*p == ' ' || *p == ':') p++;
  if (*p < '0' || *p > '9') return false;
  *v = atol(p);
  return true;
}
// username / key Duino-Coin masuk akal? (tanpa koma, spasi, atau kutip)
static bool mnDucoNameOk(const char* a) {
  size_t n = strlen(a);
  if (n < 2 || n > 32) return false;
  for (size_t i = 0; i < n; i++) {
    char ch = a[i];
    if (ch <= 32 || ch >= 127 || ch == ',' || ch == '"' || ch == '\\') return false;
  }
  return true;
}
