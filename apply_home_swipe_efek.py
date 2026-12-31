#!/usr/bin/env python3
"""SWIPE_EFEK_V1 -- mode ke-4: slide otomatis setelah jari dilepas. Jalankan dari root repo."""
import sys
P = 'firmware/phone/'
files = {n: open(P + n, encoding='utf-8', newline='').read() for n in ('lvhome.h', 'phone.ino')}
def die(m): sys.exit('GAGAL: ' + m + '. Tidak ada file yang diubah.')
if 'swpFree' not in files['lvhome.h']: die('apply_home_swipe_fix.py belum terpasang')
if 'SWIPE_EFEK_V1' in files['lvhome.h']: sys.exit('Sudah terpasang.')
def rep(n, old, new):
    if files[n].count(old) != 1: die('%s: anchor %r tidak cocok' % (n, old[:50]))
    files[n] = files[n].replace(old, new)

H = 'lvhome.h'
rep(H, '1 = geser (kirim beda saja), 2 = instan.', '1 = geser (kirim beda saja), 2 = instan, 3 = efek (SWIPE_EFEK_V1).')
rep(H, 'if(swm<0||swm>2) swm=1;', 'if(swm<0||swm>3) swm=1;')
rep(H, 'if(m<0||m>2||', 'if(m<0||m>3||')
rep(H, '(millis()-t)/160.0f', '(millis()-t)/(swm==3?220.0f:160.0f)')
rep(H, 'if(swpState==4 && r>=36){ swpTile(swpTo); }',
'''if(swpState==4 && r>=36){
      if(plain && modeGet()==3 && swpAlloc()){ swpStart(); swpFinish(true); swpState=0; return true; }   // SWIPE_EFEK_V1
      swpTile(swpTo);
    }''')

F = 'phone.ino'
rep(F, '''settPrintFit(s,xl,ty-4,id?"Animasi Home":"Home animation",xr-150-8-xl,T().text);''',
       '''settPrintFit(s,xl,ty-4,id?"Animasi Home":"Home animation",xr-180-8-xl,T().text);''')
rep(F, '''settPrintFit(s,xl,ty+6,m==0?(id?"Paling mulus":"Smoothest"):(m==1?(id?"Seperti HP":"Phone-like"):(id?"Paling ringan":"Lightest")),xr-150-8-xl,T().subtext);
        int sw=150, sx=xr-sw, sy=ry+(rh-22)/2, segW=sw/3;''',
       '''settPrintFit(s,xl,ty+6,m==0?(id?"Paling mulus":"Smoothest"):(m==1?(id?"Seperti HP":"Phone-like"):(m==2?(id?"Paling ringan":"Lightest"):(id?"Luncur saat lepas":"Slide on release"))),xr-180-8-xl,T().subtext);
        int sw=180, sx=xr-sw, sy=ry+(rh-22)/2, segW=sw/4;''')
rep(F, 'const char* sl[3]={id?"Tirai":"Wipe",id?"Geser":"Slide",id?"Instan":"Instant"};\n        for(int k=0;k<3;k++){',
       'const char* sl[4]={id?"Tirai":"Wipe",id?"Geser":"Slide",id?"Instan":"Instant",id?"Efek":"Auto"};\n        for(int k=0;k<4;k++){')
rep(F, '''int sw=150, sx=xr-sw;
      if(x>=sx && x<=sx+sw){
        int m=(x-sx)*3/sw; if(m>2) m=2;
        if(!lvhSwipeModeSet(m))''', '''int sw=180, sx=xr-sw;
      if(x>=sx && x<=sx+sw){
        int m=(x-sx)*4/sw; if(m>3) m=3;
        if(!lvhSwipeModeSet(m))''')
for n, t in files.items():
    open(P + n, 'w', encoding='utf-8', newline='').write(t)
print('SWIPE_EFEK_V1 terpasang.')
