#!/usr/bin/env python3
# USBSTALL_V1: matikan opsi "stall" mass_storage (menghindari crash dwc3 di kernel RV1103/RV1106).
import re, sys
P = "firmware/spi_link/luckfox/usbmode.sh"
s = open(P, encoding="utf-8", newline="").read()
if "USBSTALL_V1" in s: sys.exit("sudah terpasang")
pola = re.compile(r'echo 1 >"(\$G/functions/mass_storage\.0/lun\.0|\$LUN)/removable"')
if not pola.search(s): sys.exit("GAGAL, baris mass_storage tidak ketemu (file tidak diubah)")
s = pola.sub(lambda m: 'echo 0 >"$G/functions/mass_storage.0/stall"   # USBSTALL_V1\n      ' + m.group(0), s)
open(P, "w", encoding="utf-8", newline="").write(s)
print("OK")
