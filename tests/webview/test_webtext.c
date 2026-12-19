// Tes webtext.h + webdraw.h (PC). Menyimpan beberapa frame ke PPM bila dijalankan dengan argumen direktori keluaran.
#include <stdio.h>
#include <assert.h>
#include "webdraw.h"
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("GAGAL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)
static const char* L(const wt_t* t, int i, char* buf) { memcpy(buf, t->lines[i].ch, t->lines[i].len); buf[t->lines[i].len] = 0; return buf; }
static void ppm(const char* dir, const char* name, const uint8_t* fb, const uint16_t* pal) {
  char p[256]; snprintf(p, sizeof p, "%s/%s.ppm", dir, name); FILE* f = fopen(p, "wb"); if (!f) return;
  fprintf(f, "P6\n%d %d\n255\n", WD_W, WD_H);
  for (int i = 0; i < WD_W * WD_H; i++) { uint16_t v = pal[fb[i]]; unsigned char rgb[3] = { (unsigned char)(((v >> 11) & 31) * 255 / 31), (unsigned char)(((v >> 5) & 63) * 255 / 63), (unsigned char)((v & 31) * 255 / 31) }; fwrite(rgb, 1, 3, f); }
  fclose(f);
}
int main(int argc, char** argv) {
  char b[128]; wt_t t; wt_init(&t);
  const char* h1 = "<!DOCTYPE html><html><head><title>Halo &amp; Dunia</title><style>p{color:red}</style><script>var x='<p>bukan teks</p>';</script></head>"
    "<body><h1>Judul Besar</h1><p>Ini paragraf pertama dengan <a href=\"/about\">tautan about</a> dan <b>tebal</b>, serta &copy; &#8212; &lt;tag&gt; &quot;kutip&quot;.</p>"
    "<ul><li>satu</li><li>dua <a href='https://x.org/y?a=1&amp;b=2#frag'>luar</a></li></ul><ol><li>a</li><li>b</li></ol>"
    "<p>Kata-yang-sangat-panjang-sekali-tanpa-spasi-yang-harus-dipecah-oleh-pembungkus-kolom-karena-melebihi-lebar-layar-dengan-jelas</p>"
    "<pre>baris  pre\n  diindent\n</pre><!-- komentar --><p>akhir &eacute;&nbsp;x &#x41; caf\xC3\xA9 \xE2\x80\x9Cquote\xE2\x80\x9D</p><img src=a.png alt=\"logo situs\"><table><tr><th>A</th><td>B</td></tr></table></body></html>";
  wt_parse(&t, h1, strlen(h1));
  CHECK(!strcmp(t.title, "Halo & Dunia"), "judul salah: '%s'", t.title);
  int found_script = 0, found_h = -1, found_pre = -1;
  for (int i = 0; i < t.nlines; i++) { L(&t, i, b); if (strstr(b, "bukan teks") || strstr(b, "color:red")) found_script = 1; if (!strcmp(b, "Judul Besar")) found_h = i; if (!strcmp(b, "baris  pre")) found_pre = i; }
  CHECK(!found_script, "isi script/style bocor");
  CHECK(found_h == 0 || (found_h >= 0 && t.lines[found_h].at[0] == WA_HEAD), "judul h1 tidak ketemu/atribut salah (%d)", found_h);
  CHECK(found_pre >= 0 && !strcmp(L(&t, found_pre + 1, b), "  diindent"), "pre tidak mempertahankan spasi");
  CHECK(t.nlinks == 2, "jumlah link %d", t.nlinks);
  CHECK(t.nlinks >= 2 && !strcmp(t.href[2], "https://x.org/y?a=1&b=2#frag"), "entitas di href: '%s'", t.nlinks >= 2 ? t.href[2] : "-");
  int ok_para = 0, found_ent = 0, found_img = 0, found_tab = 0, found_li = 0, found_ol = 0, found_acc = 0;
  for (int i = 0; i < t.nlines; i++) {
    L(&t, i, b);
    if (strstr(b, "serta (c) - <tag> \"kutip\".")) found_ent = 1;
    if (strstr(b, "Ini paragraf pertama")) ok_para = 1;
    if (strstr(b, "[logo situs]")) found_img = 1;
    if (strstr(b, "A | B")) found_tab = 1;
    if (!strcmp(b, "* satu")) found_li = 1;
    if (!strcmp(b, "2. b")) found_ol = 1;
    if (strstr(b, "akhir e x A cafe \"quote\"")) found_acc = 1;
    CHECK(t.lines[i].len <= WT_COLS, "baris %d melebihi kolom", i);
  }
  CHECK(ok_para, "paragraf hilang"); CHECK(found_ent, "entitas/tebal salah"); CHECK(found_img, "alt gambar hilang"); CHECK(found_tab, "tabel salah");
  CHECK(found_li, "li salah"); CHECK(found_ol, "ol salah"); CHECK(found_acc, "aksen/UTF-8 salah");
  { int segs = 0; for (int i = 0; i < t.nlines; i++) { L(&t, i, b); if (strstr(b, "pembungkus") || strstr(b, "wrapper") || strstr(b, "pecah") || strstr(b, "Kata-yang")) segs++; } CHECK(segs >= 2, "kata panjang tidak dipecah (segs %d)", segs); }
  // tautan 1 punya sel yang ditandai
  { int cells = 0; for (int i = 0; i < t.nlines; i++) for (int c = 0; c < t.lines[i].len; c++) if (t.lines[i].lk[c] == 1) { cells++; CHECK(t.lines[i].at[c] == WA_LINK, "atribut link"); } CHECK(cells >= 10, "sel link 1 = %d", cells); }

  // URL
  char o[WT_URLMAX];
  struct { const char* base; const char* href; const char* want; } u[] = {
    { "https://a.com/x/y.html", "/z", "https://a.com/z" },
    { "https://a.com/x/y.html", "z.html", "https://a.com/x/z.html" },
    { "https://a.com/x/y.html", "../z", "https://a.com/z" },
    { "https://a.com/x/y/z.html", "../../q/./r", "https://a.com/q/r" },
    { "https://a.com", "foo", "https://a.com/foo" },
    { "https://a.com/x?y=1", "?p=2", "https://a.com/x?p=2" },
    { "https://a.com/x/", "//b.org/c", "https://b.org/c" },
    { "http://a.com/x/y", "https://b.org/c#top", "https://b.org/c" },
    { "https://a.com/a/b/", "../c/?q=1", "https://a.com/a/c/?q=1" },
  };
  for (size_t i = 0; i < sizeof u / sizeof u[0]; i++) { int r = wt_resolve(u[i].base, u[i].href, o, sizeof o); CHECK(r && !strcmp(o, u[i].want), "resolve(%s, %s) = '%s' (harap %s)", u[i].base, u[i].href, r ? o : "-", u[i].want); }
  CHECK(!wt_resolve("https://a.com/", "#x", o, sizeof o), "anchor harus ditolak");
  CHECK(!wt_resolve("https://a.com/", "mailto:a@b.c", o, sizeof o), "mailto harus ditolak");
  CHECK(!wt_resolve("https://a.com/", "javascript:void(0)", o, sizeof o), "javascript harus ditolak");

  // halaman acak/rusak tidak boleh crash
  { uint32_t s = 7; char* junk = (char*)malloc(200000); for (int i = 0; i < 200000; i++) { s = s * 1664525u + 1013904223u; unsigned r = s >> 24; junk[i] = r < 40 ? '<' : r < 70 ? '>' : r < 90 ? '&' : r < 110 ? '"' : (char)(r % 128 | 1); }
    wt_t j; wt_init(&j); wt_parse(&j, junk, 200000); wt_free(&j); free(junk); }
  { wt_t j; wt_init(&j); const char* x = "<a href=\"unterminated"; wt_parse(&j, x, strlen(x)); wt_free(&j); }
  { wt_t j; wt_init(&j); static char big[3000000]; for (size_t i = 0; i < sizeof big; i++) big[i] = (i % 60 == 59) ? '\n' : 'a' + (char)(i % 26); wt_parse(&j, big, sizeof big); CHECK(j.nlines <= WT_MAXLINES && j.truncated, "pemotongan halaman besar (%d baris, trunc %d)", j.nlines, j.truncated); wt_free(&j); }

  if (argc > 1) {
    static uint8_t fb[WD_W * WD_H]; uint16_t pal[256]; wd_palette(pal);
    wd_draw(fb, &t, 0, 1, t.title, "0%", 0); ppm(argv[1], "page_top", fb, pal);
    wd_draw(fb, &t, 2, 2, "https://example.com/halaman", "42%", 0); ppm(argv[1], "page_sel2", fb, pal);
  }
  wt_free(&t);
  printf(fails ? "ADA %d KEGAGALAN\n" : "LULUS\n", fails);
  return fails ? 1 : 0;
}
