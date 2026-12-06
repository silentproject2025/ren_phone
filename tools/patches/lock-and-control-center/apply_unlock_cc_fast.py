#!/usr/bin/env python3
# apply_unlock_cc_fast.py -- UNLOCK_FAST_V1 + CC_DEFER_V1
# Target: firmware/phone/phone.ino, firmware/phone/lockcred_renphone.ino, CHANGELOG.md
# Jalankan dari root repo:  python3 apply_unlock_cc_fast.py   (--check = cek anchor saja, tidak menulis)
#
#  1) UNLOCK_FAST_V1 : unlock setelah PIN terasa lambat.
#       - hash PBKDF2 sekarang didahului uiBoostKick() (CPU naik ke clock boost, bukan jalan di clock idle)
#       - animasi zoom unlock 450 ms -> 280 ms (UNLOCK_ZOOM_MS; hanya untuk unlock, buka-app tetap NAV_ZOOM_MS)
#  2) CC_DEFER_V1    : tile Control Center terasa delay/stuck.
#       - tile Wi-Fi & Pesawat: WiFi.disconnect()/begin() yang memblokir tidak lagi dipanggil di tengah
#         penanganan sentuh; toast muncul dulu, aksi berat jalan di putaran loop() berikutnya (setelah frame digambar)
#       - tile Tema: tulis NVS (saveTheme) juga ditunda sesudah frame digambar
import os, sys
P_PH = os.path.join("firmware", "phone", "phone.ino")
P_LC = os.path.join("firmware", "phone", "lockcred_renphone.ino")
P_CL = "CHANGELOG.md"
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
for p in (P_PH, P_LC, P_CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
ph, lc, cl = rd(P_PH), rd(P_LC), rd(P_CL)
if "UNLOCK_FAST_V1" in ph or "CC_DEFER_V1" in ph: print("sudah terpasang"); sys.exit(0)

# ---- 1a) lockcred: naikkan clock sebelum hash
lc = sub(lc,
"  uint32_t t0 = millis();\n  uint8_t h[32]; bkPbkdf2(",
"  uiBoostKick();   // UNLOCK_FAST_V1: hash jangan jalan di clock idle\n  uint32_t t0 = millis();\n  uint8_t h[32]; bkPbkdf2(", "lcCheck boost")

# ---- 1b) phone.ino: durasi zoom unlock
ph = sub(ph,
"void navPlayZoomOpen(){\n  const bool rnd=!navZoomPlain;",
"#ifndef UNLOCK_ZOOM_MS\n#define UNLOCK_ZOOM_MS 280UL   // UNLOCK_FAST_V1: zoom buka-kunci (navZoomPlain) lebih singkat dari buka-app\n#endif\nvoid navPlayZoomOpen(){\n  const bool rnd=!navZoomPlain;", "navPlayZoomOpen head")
ph = sub(ph,
"  const unsigned long t0=millis();\n  int lx0=-1,ly0=-1,lx1=-1,ly1=-1;",
"  const unsigned long t0=millis();\n  const unsigned long zoomMs = navZoomPlain ? UNLOCK_ZOOM_MS : NAV_ZOOM_MS;   // UNLOCK_FAST_V1\n  int lx0=-1,ly0=-1,lx1=-1,ly1=-1;", "zoomMs decl")
ph = sub(ph,
"    bool lastFrame = el>=NAV_ZOOM_MS;\n    float lin = lastFrame ? 1.0f : (float)el/(float)NAV_ZOOM_MS;",
"    bool lastFrame = el>=zoomMs;\n    float lin = lastFrame ? 1.0f : (float)el/(float)zoomMs;", "zoom loop")

# ---- 2a) flag + fwd decl sebelum connectWifi
ph = sub(ph,
"void connectWifi(bool announceResult=false){\n",
"// CC_DEFER_V1: aksi berat tile Control Center ditunda ke loop() berikutnya (sesudah frame digambar)\n"
"volatile uint8_t ccDeferAct=0;   // 1 = toggle Wi-Fi, 2 = toggle Pesawat, 3 = simpan tema\n"
"void disconnectWifi(); void toggleAirplaneMode(); void saveTheme();\n"
"void connectWifi(bool announceResult=false){\n", "ccDeferAct decl")
ph = sub(ph,
"void wifiConnectStep(){\n  if(wifiConnecting){",
"void wifiConnectStep(){\n"
"  if(ccDeferAct){   // CC_DEFER_V1\n"
"    uint8_t a=ccDeferAct; ccDeferAct=0;\n"
"    if(a==1){ if(wifiConnected) disconnectWifi(); else connectWifi(); }\n"
"    else if(a==2) toggleAirplaneMode();\n"
"    else if(a==3) saveTheme();\n"
"    needRedraw=true;\n"
"  }\n"
"  if(wifiConnecting){", "wifiConnectStep head")

# ---- 2b) aksi tile
ph = sub(ph,
"void ccActWifi(){ if(wifiConnected) disconnectWifi(); else connectWifi(); }\nvoid ccActAirplane(){ toggleAirplaneMode(); }\n",
"void ccActWifi(){      // CC_DEFER_V1\n"
"  showToast(wifiConnected ? \"Mematikan Wi-Fi...\" : (wifiConnecting ? \"Membatalkan...\" : \"Menyambung Wi-Fi...\"));\n"
"  ccDeferAct=1; needRedraw=true;\n"
"}\n"
"void ccActAirplane(){  // CC_DEFER_V1\n"
"  showToast(airplaneMode ? \"Mode pesawat mati...\" : \"Mode pesawat aktif...\");\n"
"  ccDeferAct=2; needRedraw=true;\n"
"}\n", "ccActWifi/Airplane")
ph = sub(ph,
"void ccActTheme(){ themeIdx=(themeIdx+1)%THEME_COUNT; saveTheme(); }",
"void ccActTheme(){ themeIdx=(themeIdx+1)%THEME_COUNT; ccDeferAct=3; needRedraw=true; }   // CC_DEFER_V1: tulis NVS sesudah frame", "ccActTheme")

# ---- CHANGELOG
cl = sub(cl, "## Unreleased\n",
"## Unreleased\n"
"- Improved: faster unlock after the PIN and snappier Control Center tiles (UNLOCK_FAST_V1, CC_DEFER_V1). The PIN hash is now preceded by `uiBoostKick()` so PBKDF2 does not run at the idle clock, and the unlock zoom is 280 ms (`UNLOCK_ZOOM_MS`, was `NAV_ZOOM_MS` 450 ms; opening an app is unchanged). The *Wi-Fi* and *Airplane* tiles used to call the blocking `WiFi.disconnect()` / `WiFi.begin()` inside the touch handler, which froze the screen for a moment; now a toast shows first and the work runs in the next `loop()` pass (`ccDeferAct`, handled at the top of `wifiConnectStep()`). The *Theme* tile also writes NVS after the frame is drawn. The WiFi call itself can still block briefly, but after the feedback is on screen. Not yet compiled or tested on a device. Script: `apply_unlock_cc_fast.py`\n", "changelog")

if CHECK: print("OK: semua anchor cocok (tidak menulis)."); sys.exit(0)
wr(P_PH, ph); wr(P_LC, lc); wr(P_CL, cl)
print("OK: UNLOCK_FAST_V1 + CC_DEFER_V1 terpasang. Compile lalu tes di HP.")
