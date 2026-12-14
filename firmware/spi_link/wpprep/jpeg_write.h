// Encoder JPEG baseline kecil (4:4:4, tabel Huffman standar), membaca gambar per baris supaya hemat RAM.
#include <math.h>
typedef void (*JwRowFn)(void* u, int y, uint8_t* rgb);
struct Jw { FILE* f; uint32_t acc; int n; uint16_t code[4][256]; uint8_t len[4][256]; };

static void jw_bits(Jw* j, uint32_t c, int l) {
  j->acc = (j->acc << l) | (c & ((1u << l) - 1)); j->n += l;
  while (j->n >= 8) { int b = (j->acc >> (j->n - 8)) & 255; fputc(b, j->f); if (b == 255) fputc(0, j->f); j->n -= 8; }
}
static void jw_marker(Jw* j, int m, int len) { fputc(255, j->f); fputc(m, j->f); fputc(len >> 8, j->f); fputc(len & 255, j->f); }
static void jw_block(Jw* j, const float* in, const uint8_t* q, int tab, int* dc) {
  static const uint8_t ZZ[64] = { 0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63 };
  static float C[8][8]; static bool init = false;
  if (!init) { for (int u = 0; u < 8; u++) for (int x = 0; x < 8; x++) C[u][x] = (u ? 0.5f : 0.353553f) * cosf((2 * x + 1) * u * 3.14159265f / 16); init = true; }
  float t[64]; int out[64];
  for (int y = 0; y < 8; y++) for (int u = 0; u < 8; u++) { float s = 0; for (int x = 0; x < 8; x++) s += C[u][x] * in[y * 8 + x]; t[y * 8 + u] = s; }
  for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++) { float s = 0; for (int y = 0; y < 8; y++) s += C[v][y] * t[y * 8 + u];
    out[v * 8 + u] = (int)lroundf(s / q[v * 8 + u]); }
  int run = 0;
  for (int i = 0; i < 64; i++) {
    int v = out[ZZ[i]];
    if (i == 0) { int d = v - *dc; *dc = v; v = d; }
    else if (v == 0) { run++; continue; }
    while (run > 15) { jw_bits(j, j->code[tab + 1][0xF0], j->len[tab + 1][0xF0]); run -= 16; }
    int a = v < 0 ? -v : v, s = 0; while (a) { s++; a >>= 1; }
    const int ht = i ? tab + 1 : tab, sym = i ? (run << 4) | s : s;
    jw_bits(j, j->code[ht][sym], j->len[ht][sym]);
    if (s) jw_bits(j, (uint32_t)(v < 0 ? v - 1 : v), s);
    run = 0;
  }
  if (run) jw_bits(j, j->code[tab + 1][0], j->len[tab + 1][0]);
}
static bool jw_write(FILE* f, int w, int h, int quality, JwRowFn row, void* u) {
  static const uint8_t QL[64] = { 16,11,10,16,24,40,51,61,12,12,14,19,26,58,60,55,14,13,16,24,40,57,69,56,14,17,22,29,51,87,80,62,
    18,22,37,56,68,109,103,77,24,35,55,64,81,104,113,92,49,64,78,87,103,121,120,101,72,92,95,98,112,100,103,99 };
  static const uint8_t QC[64] = { 17,18,24,47,99,99,99,99,18,21,26,66,99,99,99,99,24,26,56,99,99,99,99,99,47,66,99,99,99,99,99,99,
    99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99 };
  static const uint8_t ZZ[64] = { 0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63 };
  static const uint8_t NDC[2][16] = { {0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0}, {0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0} };
  static const uint8_t VDC[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };
  static const uint8_t NAC[2][16] = { {0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7d}, {0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,0x77} };
  static const uint8_t VAC[2][162] = {
   {0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
    0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
    0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
    0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa},
   {0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,
    0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,
    0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,
    0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,
    0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa} };
  if (w < 1 || h < 1 || w > 65535 || h > 65535) return false;
  static Jw j; memset(&j, 0, sizeof j); j.f = f;
  uint8_t q[2][64];
  const int sc = quality < 50 ? 5000 / quality : 200 - quality * 2;
  for (int t = 0; t < 2; t++) for (int i = 0; i < 64; i++) { int v = ((t ? QC : QL)[i] * sc + 50) / 100; q[t][i] = (uint8_t)(v < 1 ? 1 : v > 255 ? 255 : v); }
  fputc(255, f); fputc(0xD8, f);
  jw_marker(&j, 0xDB, 2 + 65 * 2);
  for (int t = 0; t < 2; t++) { fputc(t, f); for (int i = 0; i < 64; i++) fputc(q[t][ZZ[i]], f); }
  jw_marker(&j, 0xC0, 17); fputc(8, f); fputc(h >> 8, f); fputc(h & 255, f); fputc(w >> 8, f); fputc(w & 255, f); fputc(3, f);
  for (int c = 0; c < 3; c++) { fputc(c + 1, f); fputc(0x11, f); fputc(c ? 1 : 0, f); }
  for (int t = 0; t < 4; t++) {                       // 0 DC-luma, 1 AC-luma, 2 DC-chroma, 3 AC-chroma
    const uint8_t* n = (t & 1) ? NAC[t / 2] : NDC[t / 2];
    const uint8_t* v = (t & 1) ? VAC[t / 2] : VDC;
    int total = 0; for (int i = 0; i < 16; i++) total += n[i];
    jw_marker(&j, 0xC4, 19 + total); fputc(((t & 1) << 4) | (t / 2), f); fwrite(n, 1, 16, f); fwrite(v, 1, total, f);
    uint16_t code = 0; int k = 0;
    for (int l = 1; l <= 16; l++) { for (int i = 0; i < n[l - 1]; i++, k++) { j.code[t][v[k]] = code++; j.len[t][v[k]] = (uint8_t)l; } code <<= 1; }
  }
  jw_marker(&j, 0xDA, 12); fputc(3, f);
  for (int c = 0; c < 3; c++) { fputc(c + 1, f); fputc(c ? 0x11 : 0, f); }
  fputc(0, f); fputc(63, f); fputc(0, f);
  uint8_t* rows = (uint8_t*)malloc((size_t)w * 3 * 8);
  if (!rows) return false;
  int dc[3] = { 0, 0, 0 };
  for (int y0 = 0; y0 < h; y0 += 8) {
    for (int y = 0; y < 8; y++) row(u, y0 + y < h ? y0 + y : h - 1, rows + (size_t)y * w * 3);
    for (int x0 = 0; x0 < w; x0 += 8) {
      float b[3][64];
      for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
        const uint8_t* p = rows + ((size_t)y * w + (x0 + x < w ? x0 + x : w - 1)) * 3;
        const float r = p[0], g = p[1], bl = p[2]; const int i = y * 8 + x;
        b[0][i] = 0.299f * r + 0.587f * g + 0.114f * bl - 128;
        b[1][i] = -0.168736f * r - 0.331264f * g + 0.5f * bl;
        b[2][i] = 0.5f * r - 0.418688f * g - 0.081312f * bl;
      }
      for (int c = 0; c < 3; c++) jw_block(&j, b[c], q[c ? 1 : 0], c ? 2 : 0, &dc[c]);
    }
  }
  free(rows);
  if (j.n) jw_bits(&j, 0x7F, 8 - j.n);
  fputc(255, f); fputc(0xD9, f);
  return ferror(f) == 0;
}
