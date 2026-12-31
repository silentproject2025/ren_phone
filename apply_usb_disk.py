#!/usr/bin/env python3
# USBSHEET_V4: pilih Flashdisk -> popup langsung turun; cabut kabel tetap terdeteksi.
import re, sys
T = "firmware/phone/term_renphone.ino"
s = open(T, encoding="utf-8", newline="").read()
if "USBSHEET_V4" in s: sys.exit("sudah terpasang")

def ganti(old, new):
    global s
    if s.count(old) != 1: sys.exit("GAGAL, tidak ketemu/ganda: %s (file tidak diubah)" % old)
    s = s.replace(old, new)

ganti("usOpen = true; usDisk = false; usPress", "usOpen = true; usPress")
ganti('{ usDisk = true; usbSend("msc"); return; }',
      '{ usDisk = true; showToast(usbT("Mode flashdisk aktif", "Drive mode on")); usbSend("msc"); usbSheetClose(); return; }   // USBSHEET_V4')
ganti("termRun || usDisk) return;", "termRun) return;")
ganti("const int st = lfxSD.hid(1, zero, 4);\n",
      "const int st = lfxSD.hid(1, zero, 4);\n"
      "  if (usDisk) {                                    // USBSHEET_V4: di mode flashdisk hanya pantau cabut\n"
      "    if (st == FS_OK) miss = 0;\n"
      "    else if (st == FS_EIO && ++miss >= 8) { miss = 0; ok = 0; usDisk = false; usbSeen = 0; usbSheetClose(); usbSend(\"hid keep\"); }\n"
      "    return;\n"
      "  }\n")
open(T, "w", encoding="utf-8", newline="").write(s)
print("OK")
