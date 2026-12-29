#!/usr/bin/env python3
# BRW_GAMBAR_V1: WebP/GIF/SVG/JPEG progresif/gambar besar dikonversi lewat wsrv.nl.
# Pasang SESUDAH apply_browser_baca.py.
import sys
CORE = "firmware/phone/browser_core.h"
APP  = "firmware/phone/browser_renphone.ino"
F = {p: open(p, encoding="utf-8").read() for p in (CORE, APP)}
if "BRW_GAMBAR_V1" in F[APP]: sys.exit("sudah terpasang")
if "BRW_BACA_V1" not in F[APP]: sys.exit("pasang apply_browser_baca.py dulu")

def rep(p, old, new):
    if F[p].count(old) != 1: sys.exit("gagal, tidak ada yang diubah: " + old[:90])
    F[p] = F[p].replace(old, new)

# alamat gambar boleh panjang, &amp; diterjemahkan, SVG tidak dilewati
rep(CORE, "static char brwImgSrc[BRW_IMGS][BRW_HREF_LEN];",
"#define BRW_IMG_URL  384                                  // BRW_GAMBAR_V1\nstatic char brwImgSrc[BRW_IMGS][BRW_IMG_URL] EXT_RAM_BSS_ATTR;")
rep(CORE, "char src[BRW_HREF_LEN], num[8];", "char src[BRW_IMG_URL], num[8];")
rep(CORE, """        if (has && !tiny && !strstr(src, ".svg") && brwResolve(base, src, brwImgSrc[brwImgN], BRW_HREF_LEN)) {""",
"""        for (char* am = src; (am = strstr(am, "&amp;")) != nullptr; am++) memmove(am + 1, am + 5, strlen(am + 5) + 1);
        if (has && !tiny && strlen(src) < BRW_IMG_URL - 1 && brwResolve(base, src, brwImgSrc[brwImgN], BRW_IMG_URL)) {""")
rep(APP, "img[BRW_IMGS][BRW_HREF_LEN];", "img[BRW_IMGS][BRW_IMG_URL];")

# unduh: langsung dulu, kalau gagal didekode baru lewat konverter
a = "static void brwImgFetch() {"
b = "static void brwTaskFunc(void* parameter) {"
s = F[APP]
i = s.find(a); j = s.find("// BRW_BACA_V1\nstatic bool    brwFull", i)
if i < 0 or j < 0: sys.exit("gagal, tidak ada yang diubah: brwImgFetch")
new = """static size_t brwImgGet(const char* url, uint8_t* buf) {        // 0 = gagal / lebih besar dari batas
  if (brwStop || WiFi.status() != WL_CONNECTED) return 0;
  nasaWaitForHeap();
  WiFiClientSecure sc; WiFiClient pc;
  HTTPClient http; http.setTimeout(10000); http.setConnectTimeout(8000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setUserAgent("Mozilla/5.0 (RenPhone; ESP32-S3) TextBrowser/1.0");
  http.addHeader("Accept", "image/jpeg,image/png");
  bool began;
  if (!strncasecmp(url, "https://", 8)) { sc.setInsecure(); began = http.begin(sc, url); }
  else began = http.begin(pc, url);
  size_t n = 0;
  if (began) {
    if (http.GET() == HTTP_CODE_OK) { BrwSink sink; sink.b = buf; if (http.writeToStream(&sink) > 0) n = sink.n; }
    http.end();
  }
  return n;
}
static void brwImgFetch() {                                     // BRW_GAMBAR_V1
  uint8_t* buf = (uint8_t*)ps_malloc(BRW_IMG_MAX);
  for (int i = 0; i < brwImgN && !brwStop; i++) {
    if (buf) {
      size_t n = brwImgGet(brwImgSrc[i], buf);
      if (n) brwImgDecode(i, buf, n);
      if (brwImgSt[i] != 1) {                                   // format lain / terlalu besar -> jadi JPEG baseline
        char enc[BRW_IMG_URL * 3], px[BRW_IMG_URL * 3 + 96];
        brwEnc(brwImgSrc[i], enc, sizeof enc);
        snprintf(px, sizeof px, "https://wsrv.nl/?url=%s&w=%d&h=%d&fit=inside&we&output=jpg&q=75&bg=white",
                 enc, SCR_W - 16, BRW_IMG_ROWS * BRW_LH - 4);
        n = brwImgGet(px, buf);
        if (n) brwImgDecode(i, buf, n);
      }
    }
    if (brwImgSt[i] != 1) brwImgSt[i] = 2;
    brwDone = true;                                             // gambar ulang layar
  }
  free(buf);
}

"""
F[APP] = s[:i] + new + s[j:]
rep(APP, '"Gambar tidak didukung"', '"Gambar gagal dimuat"')
for p, s in F.items():
    open(p, "w", encoding="utf-8").write(s); print("OK:", p)
