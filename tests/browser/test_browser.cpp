// Uji logika murni app Browser (browser_core.h) di PC. Jalankan: sh tests/browser/run.sh
#include <string.h>
#if defined(__GLIBC__) && !__GLIBC_PREREQ(2, 38)          // glibc lama tidak punya strlcpy (Arduino/ESP-IDF punya)
static inline size_t strlcpy(char* d, const char* s, size_t n) { size_t l = strlen(s); if (n) { size_t c = l >= n ? n - 1 : l; memcpy(d, s, c); d[c] = 0; } return l; }
#endif
#include "../../firmware/phone/browser_core.h"
#include <assert.h>
#include <string>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("GAGAL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define CHECK_STR(a, b) do { std::string _a = (a), _b = (b); if (_a != _b) { printf("GAGAL %s:%d\n  dapat : [%s]\n  harap : [%s]\n", __FILE__, __LINE__, _a.c_str(), _b.c_str()); fails++; } } while (0)

static std::string conv(const char* html, const char* base = "https://example.com/dir/page.html") {
  brwConvert(html, strlen(html), base);
  return std::string(brwTxt, brwTxtLen);
}
static std::string resolve(const char* base, const char* href) {
  char o[BRW_HREF_LEN]; return brwResolve(base, href, o, sizeof o) ? std::string(o) : std::string("<tolak>");
}
static std::string norm(const char* in) { char o[BRW_URL_LEN]; brwNormalize(in, o, sizeof o); return o; }

int main() {
  brwTxt = (char*)malloc(BRW_TXT_CAP);
  brwLnS = (int32_t*)malloc(sizeof(int32_t) * BRW_MAX_LINES);
  brwLnE = (int32_t*)malloc(sizeof(int32_t) * BRW_MAX_LINES);

  // ---- normalisasi ketikan ----
  CHECK_STR(norm("example.com"), "https://example.com");
  CHECK_STR(norm("  http://a.b/c  "), "http://a.b/c");
  CHECK_STR(norm("localhost:8080/x"), "https://localhost:8080/x");
  CHECK_STR(norm("harga emas hari ini"), "https://lite.duckduckgo.com/lite/?q=harga+emas+hari+ini");
  CHECK_STR(norm("kata"), "https://lite.duckduckgo.com/lite/?q=kata");
  CHECK_STR(norm("c++ & rust"), "https://lite.duckduckgo.com/lite/?q=c%2B%2B+%26+rust");
  CHECK_STR(norm("   "), "");

  // ---- URL relatif ----
  const char* B = "https://example.com/dir/page.html?x=1#top";
  CHECK_STR(resolve(B, "https://other.org/a"), "https://other.org/a");
  CHECK_STR(resolve(B, "//cdn.net/z"), "https://cdn.net/z");
  CHECK_STR(resolve(B, "/root.html"), "https://example.com/root.html");
  CHECK_STR(resolve(B, "sibling.html"), "https://example.com/dir/sibling.html");
  CHECK_STR(resolve(B, "?q=2"), "https://example.com/dir/page.html?q=2");
  CHECK_STR(resolve("https://example.com", "a.html"), "https://example.com/a.html");
  CHECK_STR(resolve("http://h.com/a/b", "c"), "http://h.com/a/c");
  CHECK_STR(resolve(B, "#bagian"), "<tolak>");
  CHECK_STR(resolve(B, "javascript:void(0)"), "<tolak>");
  CHECK_STR(resolve(B, "mailto:a@b.c"), "<tolak>");
  CHECK_STR(resolve(B, ""), "<tolak>");
  CHECK_STR(resolve(B, "//duckduckgo.com/l/?uddg=https%3A%2F%2Fexample.org%2Fa%3Fb%3D1&rut=abc"), "https://example.org/a?b=1");

  // ---- HTML -> teks ----
  CHECK_STR(conv("<html><head><title>Halo &amp; Dunia</title><style>p{color:red}</style></head><body><p>Isi  pertama</p><p>Kedua</p></body></html>"),
            "Isi pertama\n\nKedua");
  CHECK_STR(brwTitle, "Halo & Dunia");
  CHECK_STR(conv("<body><script>var x='<b>jangan</b>';</script>Teks<noscript>tidak</noscript> aman<!-- komentar <b> --></body>"), "Teks aman");
  CHECK_STR(conv("<ul><li>satu</li><li>dua</li></ul>"), "- satu\n- dua");
  CHECK_STR(conv("a<br>b<br/>c"), "a\nb\nc");
  CHECK_STR(conv("<h1>Judul</h1><p>Isi</p>"), "Judul\n\nIsi");
  CHECK_STR(conv("x &lt;tag&gt; &quot;q&quot; &#39;s&#39; &nbsp;y &#8212; z &hellip; &unknown; &#x41;"), "x <tag> \"q\" 's' y - z ... A");
  CHECK_STR(conv("\xE2\x80\x9CKutip\xE2\x80\x9D \xE2\x80\x93 caf\xC3\xA9"), "\"Kutip\" - caf");
  CHECK_STR(conv("<pre>a  b\n  c</pre>"), "a  b\n  c");
  CHECK_STR(conv("<table><tr><td>A</td><td>B</td></tr><tr><td>C</td><td>D</td></tr></table>"), "A B\nC D");

  // ---- tautan ----
  CHECK_STR(conv("Lihat <a href=\"/x.html\">halaman X</a> dan <a href='http://y.org'>Y</a>."), "Lihat halaman X dan Y.");
  CHECK(brwLinkN == 2);
  CHECK_STR(brwLinkHref[0], "https://example.com/x.html");
  CHECK_STR(brwLinkHref[1], "http://y.org");
  CHECK_STR(brwLinkLbl[0], "halaman X");
  conv("<a href=\"/img\"><img src=a.png></a>teks <a href=\"#top\">atas</a> <a href=\"javascript:1\">js</a><a href=/z>Z</a>");
  CHECK(brwLinkN == 1);                                       // gambar tanpa teks, #, javascript: tidak dihitung
  CHECK_STR(brwLinkHref[0], "https://example.com/z");
  CHECK_STR(brwLinkLbl[0], "Z");
  { std::string h; for (int i = 0; i < BRW_MAX_LINKS + 20; i++) h += "<a href=\"/p" + std::to_string(i) + "\">l" + std::to_string(i) + "</a> ";
    conv(h.c_str()); CHECK(brwLinkN == BRW_MAX_LINKS); }

  // ---- tahan terhadap masukan jelek (tanpa crash / tanpa lewat batas) ----
  conv("<a href=\"/x\">tanpa penutup");
  conv("<div <p>>>><<<&&&;;; &#99999999999; <title>t");
  conv("<a href=\"" "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" "\">x</a>");
  conv("");
  CHECK(brwTxtLen == 0);
  { std::string big = "<p>"; for (int i = 0; i < 20000; i++) big += "kata lagi "; big += "</p>";
    conv(big.c_str()); CHECK(brwTxtLen < BRW_TXT_CAP); CHECK(brwTxt[brwTxtLen] == 0); }

  // ---- pembungkus baris ----
  conv("satu dua tiga empat lima enam tujuh delapan sembilan sepuluh");
  brwWrap(20);
  CHECK(brwLnN == 4);
  for (int i = 0; i < brwLnN; i++) CHECK(brwLnE[i] - brwLnS[i] <= 20);
  conv("kataSangatPanjangTanpaSpasiSamaSekaliYangHarusDipotongPaksa");
  brwWrap(20);
  CHECK(brwLnN >= 3);
  for (int i = 0; i < brwLnN; i++) CHECK(brwLnE[i] - brwLnS[i] <= 20);
  conv("<p>a</p><p>b</p>");
  brwWrap(20);
  CHECK(brwLnN == 3 && brwLnE[1] == brwLnS[1]);              // baris kosong di antara paragraf
  { std::string big = "<p>"; for (int i = 0; i < 30000; i++) big += "x\n"; big += "</p>";
    conv(big.c_str()); brwWrap(20); CHECK(brwLnN <= BRW_MAX_LINES); }

  free(brwTxt); free(brwLnS); free(brwLnE);
  // ---- BRW_BIG_V1: saringan saat unduh ----
  {
    auto st = [](const std::string& in) {
      BrwStrip f; std::string o(in.size() + 2, 0); size_t n = 0;
      for (char c : in) n = f.put(&o[0], n, c);
      o.resize(n); return o;
    };
    CHECK_STR(st("a<script>x='<p></scr'</script>b"), "ab");
    CHECK_STR(st("a<STYLE type=\"a>b\">p{}</Style >b"), "ab");
    CHECK_STR(st("a<!-- <b> - -- -->b"), "ab");
    CHECK_STR(st("a<svg/>b<svg x=1><path/></svg>c"), "abc");
    CHECK_STR(st("<img src=\"data:image/png;base64,AAAA\" alt=x>"), "<img src=\"\" alt=x>");
    CHECK_STR(st("<scripts>tetap</scripts> data: biasa"), "<scripts>tetap</scripts> data: biasa");
  }

  if (fails) { printf("%d GAGAL\n", fails); return 1; }
  printf("browser: semua tes lulus\n");
  return 0;
}
