// Tes inti pelabel (galai_core.h) + format label (gallabel_core.h). Pakai: lihat run.sh
#include <assert.h>
#include <vector>
#include "../../firmware/spi_link/galai/galai_core.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void test_format() {
  GlRec a; memset(&a, 0, sizeof a); a.key = 0x0123456789ABCDEFULL; a.cls = 207; a.pct = 87; a.cat = GL_C_HEWAN; strcpy(a.name, "golden retriever");
  uint8_t b[GL_REC]; glPutRec(b, &a); GlRec c; glGetRec(b, &c);
  CHECK(c.key == a.key && c.cls == 207 && c.pct == 87 && c.cat == GL_C_HEWAN && !strcmp(c.name, "golden retriever"));
  uint8_t h[GL_HDR]; glPutHdr(h, 3); uint32_t n = 0;
  CHECK(glCheckHdr(h, GL_HDR + 3 * GL_REC, &n) && n == 3);
  CHECK(!glCheckHdr(h, GL_HDR + 2 * GL_REC, &n));              // ukuran tak cocok
  h[0] = 'X'; CHECK(!glCheckHdr(h, GL_HDR + 3 * GL_REC, &n));   // magic salah
  CHECK(!strcmp(glCatName(GL_C_KENDARAAN), "Kendaraan") && !strcmp(glCatName(0), "") && !strcmp(glCatName(99), ""));
}
static void test_find() {
  std::vector<uint8_t> v; const uint64_t keys[] = { 5, 9, 100, 1ULL << 40, ~0ULL };
  for (uint64_t k : keys) { GlRec r; memset(&r, 0, sizeof r); r.key = k; r.cls = (uint16_t)(k & 0xFF); uint8_t b[GL_REC]; glPutRec(b, &r); v.insert(v.end(), b, b + GL_REC); }
  GlRec o;
  for (uint64_t k : keys) CHECK(glFind(v.data(), 5, k, &o) && o.key == k);
  CHECK(!glFind(v.data(), 5, 6, &o) && !glFind(v.data(), 5, 0, &o) && !glFind(v.data(), 0, 5, &o));
}
static void test_top1() {
  int8_t q[GA_NCLS]; for (int i = 0; i < GA_NCLS; i++) q[i] = -50;
  q[321] = 40; int cls = 0, pct = 0;
  ga_top1(q, GA_NCLS, 0, 0.5f, &cls, &pct);
  CHECK(cls == 321 && pct == 100);                              // selisih 90 x 0,5 = 45 -> exp(-45) ~ 0: pasti
  ga_top1(q, GA_NCLS, 0, 0.1f, &cls, &pct);
  CHECK(cls == 321 && pct >= 88 && pct <= 90);                  // selisih 9 -> 1 / (1 + 999 e^-9) ~ 89%
  for (int i = 0; i < GA_NCLS; i++) q[i] = 7;                   // semua sama -> 1/1000 -> 0%
  ga_top1(q, GA_NCLS, 0, 0.1f, &cls, &pct); CHECK(pct == 0);
  for (int i = 0; i < GA_NCLS; i++) q[i] = -128; q[10] = 7; q[11] = 7;   // dua kelas kembar -> 50%
  ga_top1(q, GA_NCLS, 0, 0.5f, &cls, &pct); CHECK(pct >= 49 && pct <= 51 && cls == 10);
}
static void test_cover() {
  // gambar 300x200, kiri merah / kanan biru, stride 304 (berlapis). Pusat potongan ada di x=150: tepat di batas.
  const int w = 300, h = 200, st = 304; std::vector<uint8_t> img((size_t)st * h * 3, 0);
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { uint8_t* p = &img[((size_t)y * st + x) * 3]; if (x < 150) p[0] = 255; else p[2] = 255; }
  std::vector<uint8_t> out((size_t)GA_IN * GA_IN * 3);
  CHECK(ga_cover224(img.data(), st, w, h, out.data()));
  const uint8_t* l = &out[((size_t)112 * GA_IN + 5) * 3]; const uint8_t* r = &out[((size_t)112 * GA_IN + 218) * 3];
  CHECK(l[0] == 255 && l[2] == 0 && r[0] == 0 && r[2] == 255);
  // gambar kecil (100x80) tidak boleh keluar batas
  std::vector<uint8_t> sm((size_t)100 * 80 * 3, 77); CHECK(ga_cover224(sm.data(), 100, 100, 80, out.data()) && out[0] == 77 && out[out.size() - 1] == 77);
  std::vector<uint8_t> one(3, 9); CHECK(ga_cover224(one.data(), 1, 1, 1, out.data()) && out[100] == 9);   // 1x1 pun aman
}
static void test_labels_and_index(const char* tmp) {
  char lp[600]; snprintf(lp, sizeof lp, "%s/labels.txt", tmp);
  FILE* f = fopen(lp, "w");
  for (int i = 0; i < GA_NCLS; i++) fprintf(f, "%d\tclass number %d%s\n", i % GL_C_COUNT, i, i == 5 ? " with a very very long name here" : "");
  fclose(f);
  CHECK(ga_load_labels(lp) && ga_nlab == GA_NCLS && ga_cats[8] == 1 && !strcmp(ga_names[3], "class number 3"));
  CHECK(strlen(ga_names[5]) == GL_NAME - 1 && ga_names[5][GL_NAME - 2] == '.');      // dipotong, tetap berakhir NUL
  FILE* g = fopen(lp, "w"); fprintf(g, "1\tonly one\n"); fclose(g);
  CHECK(!ga_load_labels(lp));                                                        // kurang dari 1000 baris = tidak sah
  g = fopen(lp, "w"); fprintf(g, "no tab here\n"); fclose(g); CHECK(!ga_load_labels(lp));

  ga_n = 0; ga_index_clear_seen();
  GlRec r; memset(&r, 0, sizeof r);
  const uint64_t ks[] = { 50, 10, 30, 20, 40 };
  for (uint64_t k : ks) { r.key = k; r.cls = (uint16_t)k; snprintf(r.name, GL_NAME, "n%d", (int)k); CHECK(ga_put(&r)); }
  CHECK(ga_n == 5 && ga_recs[0].key == 10 && ga_recs[4].key == 50 && ga_has(30) && !ga_has(31));
  r.key = 30; r.cls = 999; CHECK(ga_put(&r) && ga_n == 5 && ga_recs[2].cls == 999);   // ganti, bukan tambah
  CHECK(ga_index_save(tmp));
  ga_n = 0; ga_index_load(tmp);
  CHECK(ga_n == 5 && ga_recs[2].key == 30 && ga_recs[2].cls == 999 && !strcmp(ga_recs[0].name, "n10"));
  // prune: hanya yang disentuh bertahan
  ga_touch(10); ga_touch(40); CHECK(ga_prune() == 3 && ga_n == 2 && ga_recs[0].key == 10 && ga_recs[1].key == 40);
  // berkas rusak -> mulai kosong, tidak crash
  char bp[600]; snprintf(bp, sizeof bp, "%s%s", tmp, GL_PATH); FILE* b = fopen(bp, "r+b"); fseek(b, GL_HDR + GL_REC + 3, SEEK_SET); fputc(0, b); fclose(b);   // rusak tak terdeteksi (data) - tetap terbaca
  ga_n = 0; ga_index_load(tmp); CHECK(ga_n == 5);
  b = fopen(bp, "r+b"); fseek(b, 0, SEEK_END); fputc(1, b); fclose(b);              // ukuran tak cocok header
  ga_n = 7; ga_index_load(tmp); CHECK(ga_n == 0);
  // kunci tak terurut -> dianggap rusak
  ga_n = 0; ga_index_clear_seen(); r.key = 20; ga_put(&r); r.key = 10; ga_put(&r); ga_index_save(tmp);
  b = fopen(bp, "r+b"); uint8_t kk[8] = { 99, 0, 0, 0, 0, 0, 0, 0 }; fseek(b, GL_HDR, SEEK_SET); fwrite(kk, 1, 8, b); fclose(b);   // rekaman 0 jadi 99 > rekaman 1
  ga_n = 9; ga_index_load(tmp); CHECK(ga_n == 0);
  // penuh
  ga_n = 0; ga_index_clear_seen(); bool all = true; for (uint64_t k = 1; k <= GL_MAX; k++) { r.key = k; all = all && ga_put(&r); }
  r.key = GL_MAX + 1; CHECK(all && ga_n == GL_MAX && !ga_put(&r));
}
int main(int argc, char** argv) {
  test_format(); test_find(); test_top1(); test_cover();
  if (argc > 1) test_labels_and_index(argv[1]);
  if (fails) { printf("%d GAGAL\n", fails); return 1; }
  printf("test_core: LULUS\n"); return 0;
}
