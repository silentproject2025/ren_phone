// GALAI_V1 -- inti pelabel foto Galeri (logika murni, tanpa NPU / Decoded / LOG): diuji di PC (tests/galai).
// Dipakai galprep.h (wpprep di Luckfox). Backend NPU ada di galai_npu.h.
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <unistd.h>
#include <sys/stat.h>
#include "gallabel_core.h"

#define GA_IN    224      // sisi masukan model (MobileNetV2)
#define GA_NCLS  1000

// ---- label kelas: berkas teks "<kategori>\t<nama>" per baris (keluaran convert_model.py) ----
static char    ga_names[GA_NCLS][GL_NAME];
static uint8_t ga_cats[GA_NCLS];
static int     ga_nlab = 0;

static bool ga_load_labels(const char* path) {
  FILE* f = fopen(path, "rb"); if (!f) return false;
  char l[160]; int n = 0;
  while (n < GA_NCLS && fgets(l, sizeof l, f)) {
    char* t = strchr(l, '\t'); if (!t) { fclose(f); return false; }
    *t++ = 0;
    int c = atoi(l); if (c < 0 || c >= GL_C_COUNT) c = 0;
    size_t k = strlen(t); while (k && (t[k - 1] == '\n' || t[k - 1] == '\r')) t[--k] = 0;
    memset(ga_names[n], 0, GL_NAME);
    if (k >= GL_NAME) { memcpy(ga_names[n], t, GL_NAME - 2); ga_names[n][GL_NAME - 2] = '.'; }   // terlalu panjang: potong, tandai titik
    else memcpy(ga_names[n], t, k);
    ga_cats[n] = (uint8_t)c; n++;
  }
  fclose(f);
  ga_nlab = n;
  return n == GA_NCLS;
}

// ---- softmax dari keluaran INT8 (zp/scale dari atribut tensor) -> kelas teratas + persen (0..100) ----
static void ga_top1(const int8_t* q, int n, int zp, float scale, int* cls, int* pct) {
  int best = 0; for (int i = 1; i < n; i++) if (q[i] > q[best]) best = i;      // dequant monoton -> argmax cukup di INT8
  double sum = 0;
  for (int i = 0; i < n; i++) sum += exp((double)(q[i] - q[best]) * scale);   // dikurangi nilai maksimum: stabil
  const double p = 1.0 / sum;                                                 // peluang kelas teratas = exp(0)/sum
  (void)zp;                                                                   // zp hilang saat selisih; ada di antarmuka utk kejelasan
  *cls = best; *pct = (int)(p * 100.0 + 0.5);
}

// ---- potong tengah gaya klasifikasi ImageNet (sisi pendek x 224/256) lalu rata-rata kotak -> 224x224 RGB888 ----
// rgb: stride dlm PIKSEL (konvensi Decoded di wpprep.cpp)
static bool ga_cover224(const uint8_t* rgb, int stride, int w, int h, uint8_t* out) {
  const int mn = w < h ? w : h;
  int side = mn * GA_IN / 256; if (side < 1) side = 1; if (side > mn) side = mn;
  const int cx = (w - side) / 2, cy = (h - side) / 2;
  for (int dy = 0; dy < GA_IN; dy++) {
    int y0 = cy + (int)((int64_t)dy * side / GA_IN), y1 = cy + (int)((int64_t)(dy + 1) * side / GA_IN); if (y1 <= y0) y1 = y0 + 1;
    for (int dx = 0; dx < GA_IN; dx++) {
      int x0 = cx + (int)((int64_t)dx * side / GA_IN), x1 = cx + (int)((int64_t)(dx + 1) * side / GA_IN); if (x1 <= x0) x1 = x0 + 1;
      uint32_t r = 0, g = 0, b = 0, n = 0;
      for (int y = y0; y < y1; y++) {
        const uint8_t* p = rgb + ((size_t)y * (size_t)stride + (size_t)x0) * 3;
        for (int x = x0; x < x1; x++, p += 3) { r += p[0]; g += p[1]; b += p[2]; n++; }
      }
      uint8_t* o = out + ((size_t)dy * GA_IN + dx) * 3;
      o[0] = (uint8_t)(r / n); o[1] = (uint8_t)(g / n); o[2] = (uint8_t)(b / n);
    }
  }
  return true;
}

// ---- indeks label di RAM (terurut naik menurut key), dimuat/disimpan ke <root>/.gal/labels.bin ----
static GlRec    ga_recs[GL_MAX];
static uint8_t  ga_seen[GL_MAX];      // 1 = fotonya masih ada pada penelusuran ini (utk membuang label foto yang sudah dihapus)
static uint32_t ga_n = 0;

static uint32_t ga_lower(uint64_t key) {
  uint32_t lo = 0, hi = ga_n;
  while (lo < hi) { uint32_t m = (lo + hi) / 2; if (ga_recs[m].key < key) lo = m + 1; else hi = m; }
  return lo;
}
static bool ga_has(uint64_t key) { uint32_t i = ga_lower(key); return i < ga_n && ga_recs[i].key == key; }
static void ga_touch(uint64_t key) { uint32_t i = ga_lower(key); if (i < ga_n && ga_recs[i].key == key) ga_seen[i] = 1; }
// sisipkan / ganti. false = penuh
static bool ga_put(const GlRec* r) {
  uint32_t i = ga_lower(r->key);
  if (i < ga_n && ga_recs[i].key == r->key) { ga_recs[i] = *r; ga_seen[i] = 1; return true; }
  if (ga_n >= GL_MAX) return false;
  memmove(&ga_recs[i + 1], &ga_recs[i], (size_t)(ga_n - i) * sizeof(GlRec));
  memmove(&ga_seen[i + 1], &ga_seen[i], (size_t)(ga_n - i));
  ga_recs[i] = *r; ga_seen[i] = 1; ga_n++;
  return true;
}
// buang rekaman yang tidak disentuh. Mengembalikan jumlah yang dibuang
static uint32_t ga_prune() {
  uint32_t w = 0;
  for (uint32_t i = 0; i < ga_n; i++) if (ga_seen[i]) { if (w != i) ga_recs[w] = ga_recs[i]; ga_seen[w] = 1; w++; }
  const uint32_t gone = ga_n - w; ga_n = w; return gone;
}
static void ga_index_clear_seen() { memset(ga_seen, 0, sizeof ga_seen); }

static void ga_index_load(const char* root) {
  ga_n = 0; ga_index_clear_seen();
  char p[1100]; snprintf(p, sizeof p, "%s%s", root, GL_PATH);
  struct stat st; if (stat(p, &st) != 0 || st.st_size < GL_HDR || st.st_size > GL_HDR + (off_t)GL_MAX * GL_REC) return;
  FILE* f = fopen(p, "rb"); if (!f) return;
  uint8_t h[GL_HDR]; uint32_t n = 0;
  if (fread(h, 1, GL_HDR, f) == GL_HDR && glCheckHdr(h, (uint32_t)st.st_size, &n)) {
    uint8_t b[GL_REC]; uint32_t i = 0; uint64_t prev = 0;
    for (; i < n && fread(b, 1, GL_REC, f) == GL_REC; i++) {
      glGetRec(b, &ga_recs[i]);
      if (i && ga_recs[i].key <= prev) { i = 0; break; }          // tidak terurut = rusak -> mulai kosong
      prev = ga_recs[i].key;
    }
    ga_n = (i == n) ? n : 0;
  }
  fclose(f);
}
static bool ga_index_save(const char* root) {
  char d[1100], p[1100], t[1110];
  snprintf(d, sizeof d, "%s%s", root, GL_DIR); mkdir(d, 0755);
  snprintf(p, sizeof p, "%s%s", root, GL_PATH); snprintf(t, sizeof t, "%s.tmp", p);
  FILE* f = fopen(t, "wb"); if (!f) return false;
  uint8_t h[GL_HDR]; glPutHdr(h, ga_n);
  bool ok = fwrite(h, 1, GL_HDR, f) == GL_HDR;
  uint8_t b[GL_REC];
  for (uint32_t i = 0; ok && i < ga_n; i++) { glPutRec(b, &ga_recs[i]); ok = fwrite(b, 1, GL_REC, f) == GL_REC; }
  ok = (fflush(f) == 0) && ok;
  if (ok) fsync(fileno(f));
  ok = (fclose(f) == 0) && ok && rename(t, p) == 0;
  if (!ok) unlink(t);
  return ok;
}
