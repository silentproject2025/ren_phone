#!/usr/bin/env python3
# USBSHEET_V2: deteksi tetap jalan saat terkunci / sudah tercolok saat boot. Jalankan SESUDAH apply_usb_sheet.py
import sys
T, P = 'firmware/phone/term_renphone.ino', 'firmware/phone/phone.ino'
f = {p: open(p, encoding='utf-8').read() for p in (T, P)}
if 'USBSHEET_V1' not in f[T]: sys.exit('Jalankan apply_usb_sheet.py dulu.')
if 'USBSHEET_V2' in f[T]: sys.exit('Sudah pernah dipasang.')
def rep(p, old, new):
    if f[p].count(old) != 1: sys.exit('GAGAL, tidak ada file yang diubah: ' + old[:60])
    f[p] = f[p].replace(old, new)
rep(T, "  static uint8_t miss = 0;\n  if (usPending", "  static uint8_t miss = 0, ok = 0;   // USBSHEET_V2\n  if (usPending")
rep(T, "if (!usbAutoOn() || locked || !lfxAlive()", "if (!usbAutoOn() || !lfxAlive()")
rep(T, "    if (usbSeen == 0) usPending = true;\n    usbSeen = 1;\n",
       "    if (ok < 2) ok++;                              // dua kali berturut = benar-benar ada komputer\n    if (ok >= 2 && usbSeen != 1) { usPending = true; usbSeen = 1; }\n")
rep(T, "} else if (st == FS_EIO && ++miss >= 2) {", "} else if (st == FS_EIO && (ok = 0, ++miss >= 2)) {")
rep(P, "\n  if(locked){\n", "\n  if(locked){\n#if RP_LFX_LINK\n    usbAutoPoll();   // USBSHEET_V2: tetap pantau, popup muncul sesudah dibuka kunci\n#endif\n")
for p, s in f.items(): open(p, 'w', encoding='utf-8').write(s)
print('OK: USBSHEET_V2 terpasang.')
