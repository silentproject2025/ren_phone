#!/usr/bin/env python3
# BRW_REDIR_V1: Browser mengikuti pengalihan 301/302/303/307/308 sendiri (termasuk http -> https).
import sys
P = "firmware/phone/browser_renphone.ino"
s = open(P, encoding="utf-8").read()
if "BRW_REDIR_V1" in s: sys.exit("sudah terpasang")
a = "    WiFiClientSecure sc; WiFiClient pc;                       // dibuat SEBELUM http"
b = "      if (code == HTTP_CODE_OK) {\n"
c = '      http.end();\n    } else snprintf(brwErr, sizeof(brwErr), RPTR("Alamat tidak valid"));\n'
if s.count(a) != 1 or s.count(c) != 1: sys.exit("gagal, bagian ini tidak cocok (tidak ada yang diubah)")
i = s.index(a); j = s.find(b, i)
if j < 0: sys.exit("gagal, bagian ini tidak cocok (tidak ada yang diubah)")
head = '''    char full[384]; strlcpy(full, url, sizeof full);           // BRW_REDIR_V1
    for (int hop = 0; ; hop++) {
    WiFiClientSecure sc; WiFiClient pc;                       // dibuat SEBELUM http supaya hidup lebih lama dari HTTPClient
    HTTPClient http; http.setTimeout(15000); http.setConnectTimeout(12000);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.setUserAgent("Mozilla/5.0 (RenPhone; ESP32-S3) TextBrowser/1.0");
    http.addHeader(RPTR("Accept"), "text/html,text/plain;q=0.9,*/*;q=0.5");
    http.addHeader("Accept-Language", "id,en;q=0.8");
    const char* keys[] = { "Location" };
    http.collectHeaders(keys, 1);
    bool began = false;
    if (!strncasecmp(full, "https://", 8)) { sc.setInsecure(); sc.setTimeout(15000); began = http.begin(sc, full); }
    else { pc.setTimeout(15000); began = http.begin(pc, full); }
    if (began) {
      int code = http.GET();
      if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
        String loc = http.header("Location");
        char next[384];
        const bool go = hop < 5 && loc.length() > 0 && brwResolve(full, loc.c_str(), next, sizeof next);
        http.end();
        if (go) { strlcpy(full, next, sizeof full); continue; }
        snprintf(brwErr, sizeof(brwErr), "HTTP %d", code); break;
      }
      strlcpy(url, full, sizeof url);                          // alamat akhir dipakai untuk tautan relatif
'''
s = s[:i] + head + s[j:]
s = s.replace(c, c + "    break;\n    }\n")
open(P, "w", encoding="utf-8").write(s)
print("OK:", P)
