#!/usr/bin/env python3
# ICON_SD_V1: icon pack disimpan & dimuat dari SD card. Jalankan di root repo.
import re, sys
A='firmware/phone/iconpack_renphone.ino'; B='firmware/phone/theme_renphone.ino'
a=open(A,encoding='utf-8').read(); b=open(B,encoding='utf-8').read()
if 'ICON_SD_V1' in a: sys.exit('sudah terpasang')
if 'FFat.' not in a or b.count('"Flash write failed"')!=1: sys.exit('gagal: kode tidak cocok')
a=re.sub(r'\bFFat\.','SD_MMC.',a); a=re.sub(r'\bffatReady\b','sdReady',a)
open(A,'w',encoding='utf-8').write('// ICON_SD_V1: pack & pilihan aktif sekarang di SD card\n'+a)
open(B,'w',encoding='utf-8').write(b.replace('"Flash write failed"','"SD card write failed"'))
print('ICON_SD_V1 terpasang')
