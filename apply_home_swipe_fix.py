#!/usr/bin/env python3
"""SWIPE_MODE_FIX -- perbaiki error build apply_home_swipe_mode.py. Jalankan dari root repo."""
import re, sys
P = 'firmware/phone/lvhome.h'
s = open(P, encoding='utf-8', newline='').read()

def die(m): sys.exit('GAGAL: ' + m + '. Tidak ada file yang diubah.')
if 'SWIPE_MODE_V1' not in s: die('apply_home_swipe_mode.py belum terpasang')
if 'swpFree' in s: sys.exit('Sudah diperbaiki.')

# 1) angkat blok swipe
a = s.find('// ---------------- SWIPE_MODE_V1')
b = s.find('static lv_obj_t *ccScr=nullptr', a)
if a < 0 or b < 0: die('blok swipe tidak ditemukan')
core = s[a:b]
s = s[:a] + s[b:]
# 2) ganti awalan sm -> swp supaya tidak bentrok dengan smFree/smAlloc milik sysmem
names = r'\bsm(A|B|P|Line|Bg|State|Dir|From|To|R|X|Y|LX|LY|T|Free|Alloc|Row|Send|Blit|Apply|Snap|Tile|Start|Finish|Abort)\b'
core = re.sub(names, r'swp\1', core)
s = s.replace('if(resumed) smAbort();', 'if(resumed) swpAbort();').replace('freeDraw(); smFree();', 'freeDraw(); swpFree();')
# 3) taruh blok SEBELUM idle() yang memakainya
anchor = 'static void idle(Screen cur){'
if s.count(anchor) != 1: die('idle() tidak ditemukan')
s = s.replace(anchor, core + anchor)
# 4) pindahkan getter/setter ke setelah blok (sebelum #else)
g = 'int lvhSwipeModeGet(){ return lvh::modeGet(); }\nbool lvhSwipeModeSet(int m){ return lvh::modeSet(m); }\n'
if s.count(g) != 1: die('getter mode tidak ditemukan')
s = s.replace(g, '')
end = 'static void lvhFrame(bool t,int x,int y,bool p){ lvh::frame(t,x,y,p); }\n'
if s.count(end) != 1: die('lvhFrame tidak ditemukan')
s = s.replace(end, end + g)
open(P, 'w', encoding='utf-8', newline='').write(s)
print('SWIPE_MODE_FIX terpasang.')
