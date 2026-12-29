#!/usr/bin/env python3
"""PET_WIFI_V1: pet tidak gampang putus dari HP. Jalankan dari akar repo."""
import pathlib, sys

p = pathlib.Path("firmware/accretion_pet/net.h")
s = p.read_text(encoding="utf-8")
if "PET_WIFI_V1" in s:
    sys.exit("Sudah terpasang.")
EDITS = [
    ("WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true);",
     "WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true);\n"
     "  WiFi.setSleep(false);   // PET_WIFI_V1: modem sleep bikin siaran UDP sering hilang"),
    ("  renStatus.store(state);\n}\nstatic bool otaOk",
     "  // PET_WIFI_V1: siaran telat sebentar jangan langsung dianggap putus\n"
     "  if (!(state & 2) && beaconAt && millis() - beaconAt < 20000) return;\n"
     "  renStatus.store(state);\n}\nstatic bool otaOk"),
]
for old, new in EDITS:
    if s.count(old) != 1:
        sys.exit(f"Batal, pola tidak cocok: {old!r}")
    s = s.replace(old, new)
p.write_text(s, encoding="utf-8")
print("OK", p)
