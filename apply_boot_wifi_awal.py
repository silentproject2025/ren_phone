#!/usr/bin/env python3
"""BOOT_WIFI_AWAL_V1: WiFi mulai menyambung selagi menunggu Luckfox boot. Jalankan dari root repo."""
import pathlib, sys
p = pathlib.Path("firmware/phone/phone.ino")
s = p.read_text(encoding="utf-8", errors="surrogateescape")
if "BOOT_WIFI_AWAL_V1" in s: sys.exit("Patch sudah terpasang.")
def sub(old, new):
    global s
    if s.count(old) != 1: sys.exit(f"GAGAL: anchor ketemu {s.count(old)}x: {old[:60]!r}\nTidak ada yang diubah.")
    s = s.replace(old, new)
sub("  const unsigned long t0=millis();\n  unsigned long lastPing=t0, okAt=0; bool ok=false;\n",
    "  loadWifiCreds(); connectWifi();   // BOOT_WIFI_AWAL_V1: asinkron, menyambung di belakang selagi menunggu\n"
    "  const unsigned long t0=millis();\n  unsigned long lastPing=t0, okAt=0; bool ok=false;\n")
sub("  loadWifiCreds();\n  connectWifi();\n  rpHL(\"setelah_connectWifi\");",
    "  if(wifiConnecting) wifiConnectStartMs=millis();   // BOOT_WIFI_AWAL_V1: sudah dimulai, jangan ulang dari nol\n"
    "  else { loadWifiCreds(); connectWifi(); }\n  rpHL(\"setelah_connectWifi\");")
p.write_text(s, encoding="utf-8", errors="surrogateescape")
print("OK")
