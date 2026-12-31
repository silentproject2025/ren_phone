#!/usr/bin/env python3
# USBSHEET_V3: popup USB tetap terdeteksi saat Home masuk AOD; cek 500 ms, cabut = 4x gagal.
import sys

def ganti(path, old, new, done):
    s = open(path, encoding="utf-8", newline="").read()
    if done in s:
        print("sudah:", done); return path, s
    if s.count(old) != 1:
        sys.exit("GAGAL, tidak ketemu/ganda di %s: %s (tidak ada file yang diubah)" % (path, old))
    return path, s.replace(old, new)

P = "firmware/phone/phone.ino"
T = "firmware/phone/term_renphone.ino"
hasil = [ganti(P, "    homeIdleTick(touched);\n    if(homeAodActive){",
    "    homeIdleTick(touched);\n    if(homeAodActive){\n#if RP_LFX_LINK\n      usbAutoPoll();   // USBSHEET_V3: popup juga muncul saat AOD\n#endif",
    "USBSHEET_V3")]

s = open(T, encoding="utf-8", newline="").read()
for old, new in (("if (millis() - last < 1500) return;\n  last = millis();\n  if (!usbAutoOn()", "if (millis() - last < 500) return;\n  last = millis();\n  if (!usbAutoOn()"),
                 ("++miss >= 2)) { miss = 2;", "++miss >= 4)) { miss = 4;")):
    if new in s: continue
    if s.count(old) != 1: sys.exit("GAGAL di %s: %s (tidak ada file yang diubah)" % (T, old))
    s = s.replace(old, new)
hasil.append((T, s))

for path, isi in hasil:
    open(path, "w", encoding="utf-8", newline="").write(isi)
print("OK")
