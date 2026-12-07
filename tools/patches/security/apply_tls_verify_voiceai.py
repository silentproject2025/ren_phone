#!/usr/bin/env python3
# apply_tls_verify_voiceai.py -- TLS_VERIFY_V1 (tahap 1: Suara AI)
# Jalankan dari root repo:  python3 tools/patches/security/apply_tls_verify_voiceai.py   (--check = cek anchor saja)
# Mengganti setInsecure() di Suara AI (generateContent, TTS, WebSocket Live) dengan rpTlsApply() dari tls_verify.h.
# Kunci API Gemini ikut di URL/handshake, jadi inilah tempat pertama yang layak diverifikasi.
import os, sys
M = "TLS_VERIFY_V1"
F = os.path.join("firmware", "phone", "voiceai_renphone.ino")
CHECK = "--check" in sys.argv
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
if not os.path.exists(F): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % F)
if not os.path.exists(os.path.join("firmware", "phone", "tls_verify.h")): sys.exit("GAGAL: firmware/phone/tls_verify.h belum ada.")
s = open(F, encoding="utf-8", newline="").read()
if M in s: print("sudah terpasang"); sys.exit(0)
s = sub(s, '#include "freertos/timers.h"\n', '#include "freertos/timers.h"\n#include "tls_verify.h"       // ' + M + '\n', "include")
# 1) generateContent (chat)
s = sub(s, 'WiFiClientSecure client; client.setInsecure(); client.setTimeout(25000);\n    HTTPClient http; http.setTimeout(25000); http.setConnectTimeout(15000);',
           'WiFiClientSecure client; bool tlsOk = rpTlsApply(client); client.setTimeout(25000);   // ' + M + '\n    HTTPClient http; http.setTimeout(25000); http.setConnectTimeout(15000);', "chat client")
# 2) TTS
s = sub(s, 'WiFiClientSecure client; client.setInsecure(); client.setTimeout(75000);',
           'WiFiClientSecure client; bool tlsOk = rpTlsApply(client); client.setTimeout(75000);   // ' + M + '\n   ', "tts client")
if s.count("if (http.begin(client, url)) {") != 2: sys.exit("GAGAL: http.begin harus 2x.")
s = s.replace("if (http.begin(client, url)) {", "if (tlsOk && http.begin(client, url)) {")
# 3) WebSocket Live
s = sub(s, '  vaWc->setInsecure();\n  vaWc->setTimeout(25000);\n  if (!vaWc->connect(VA_WS_HOST, 443)) { vaSetErr("Gagal terhubung ke Gemini"); return false; }',
           '  if (!rpTlsApply(*vaWc)) { vaSetErr("Jam belum sinkron (TLS ketat)"); return false; }   // ' + M + '\n'
           '  vaWc->setTimeout(25000);\n'
           '  if (!vaWc->connect(VA_WS_HOST, 443)) { vaSetErr(rpTlsConnErr(*vaWc, "Gagal terhubung ke Gemini")); return false; }', "ws")
if CHECK: print("anchor OK"); sys.exit(0)
open(F, "w", encoding="utf-8", newline="").write(s)
print("TLS_VERIFY_V1 terpasang di", F)
