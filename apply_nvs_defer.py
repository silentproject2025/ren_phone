#!/usr/bin/env python3
# apply_nvs_defer.py -- NVS_DEFER_V1  (target: firmware/phone/phone.ino)  -- butuh apply_unlock_cc_fast.py sudah terpasang
# Tile CC (Neopixel, Getar, Shake) menulis NVS (flash) langsung di dalam penanganan sentuh. Di ESP32-S3 + PSRAM,
# tulis flash menahan akses cache/PSRAM -> layar tersendat, baru LED menyala. Sekarang:
#  - Neopixel: saveNpxPref() cuma menandai "perlu simpan"; tulis NVS betulan 1,2 dtk kemudian (di npxStep), jadi LED
#    nyala dulu. Berlaku juga untuk slider/warna di app Neopixel (dulu tulis NVS tiap perubahan).
#  - Getar & Shake: tulis NVS lewat ccDeferAct (sesudah frame digambar).
# Jalankan dari root repo:  python3 apply_nvs_defer.py
import os, sys
P = os.path.join("firmware", "phone", "phone.ino")
if not os.path.exists(P): sys.exit("GAGAL: jalankan dari root repo.")
s = open(P, encoding="utf-8", newline="").read()
if "NVS_DEFER_V1" in s: print("sudah terpasang"); sys.exit(0)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

s = sub(s, "void saveNpxPref(){\n  Preferences p; p.begin(\"npx\",false);",
"unsigned long npxSaveDue=0;   // NVS_DEFER_V1: 0 = tidak ada simpan tertunda\n"
"void saveNpxPref(){ npxSaveDue=millis()+1200UL; if(!npxSaveDue) npxSaveDue=1; }   // NVS_DEFER_V1: tulis flash ditunda, jangan di tengah sentuh\n"
"void saveNpxPrefNow(){\n  Preferences p; p.begin(\"npx\",false);", "saveNpxPref")
s = sub(s, "void npxStep(){\n  if(!npxOn || npxMode!=1) return;",
"void npxStep(){\n  if(npxSaveDue && (long)(millis()-npxSaveDue)>=0){ npxSaveDue=0; saveNpxPrefNow(); }   // NVS_DEFER_V1\n  if(!npxOn || npxMode!=1) return;", "npxStep")
s = sub(s, "void disconnectWifi(); void toggleAirplaneMode(); void saveTheme();\n",
"void disconnectWifi(); void toggleAirplaneMode(); void saveTheme(); void saveShakePref(); void saveVibPref();\n", "fwd decl")
s = sub(s, "    else if(a==3) saveTheme();\n",
"    else if(a==3) saveTheme();\n    else if(a==4) saveShakePref();   // NVS_DEFER_V1\n    else if(a==5) saveVibPref();\n", "dispatch")
s = sub(s, "  shakeEnabled = !shakeEnabled;\n  saveShakePref();\n", "  shakeEnabled = !shakeEnabled;\n  ccDeferAct=4;   // NVS_DEFER_V1\n", "ccActShake")
s = sub(s, "  saveVibPref(); // v94: simpen ke NVS spy gak balik ke default tiap restart HP\n", "  ccDeferAct=5; // v94 + NVS_DEFER_V1: simpen ke NVS sesudah frame digambar\n", "ccActSilent")
open(P, "w", encoding="utf-8", newline="").write(s)
print("OK: NVS_DEFER_V1 terpasang.")
