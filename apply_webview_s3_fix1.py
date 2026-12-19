#!/usr/bin/env python3
# apply_webview_s3_fix1.py: perbaikan build WEB_S3_V1. Prototipe otomatis Arduino ditaruh di atas `struct LfxWebJob`,
# jadi fungsi yang menerima LfxWebJob* tidak dikenal tipenya. Parameternya diganti void* (di-cast di dalam fungsi).
# Jalankan dari root repo:  python3 apply_webview_s3_fix1.py
import sys
P = "firmware/phone/doom_renphone.ino"
s = open(P, encoding="utf-8").read()
if "lfxWebJobFree(void* vj)" in s:
    print("lewati (sudah diperbaiki):", P); sys.exit(0)
pairs = [
    ("static void lfxWebJobFree(LfxWebJob* j){ if(!j) return; if(j->buf) heap_caps_free(j->buf); heap_caps_free(j); }",
     "static void lfxWebJobFree(void* vj){   // void*: prototipe otomatis Arduino muncul sebelum struct LfxWebJob\n  LfxWebJob* j = (LfxWebJob*)vj;\n  if(!j) return;\n  if(j->buf) heap_caps_free(j->buf);\n  heap_caps_free(j);\n}"),
    ("static void lfxWebJobDrop(LfxWebJob* j){\n  if(!j) return;",
     "static void lfxWebJobDrop(void* vj){\n  LfxWebJob* j = (LfxWebJob*)vj;\n  if(!j) return;"),
]
for old, new in pairs:
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: potongan ditemukan %d kali (harus 1):\n%s" % (n, old[:160]))
    s = s.replace(old, new)
open(P, "w", encoding="utf-8").write(s)
print("ok:", P)
