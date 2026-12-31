#!/usr/bin/env python3
"""SWIPE_MODE_V1 -- 3 pilihan animasi geser Home (Accretion v3). Jalankan dari root repo."""
import sys

P = 'firmware/phone/'
files, orig = {}, {}

def load(n):
    if n not in files:
        files[n] = orig[n] = open(P + n, encoding='utf-8', newline='').read()

def rep(n, old, new, count=1):
    load(n)
    c = files[n].count(old)
    if c != count:
        sys.exit('GAGAL: %s: anchor %r ditemukan %d kali (harus %d). Tidak ada file yang diubah.' % (n, old[:60], c, count))
    files[n] = files[n].replace(old, new)

load('lvhome.h')
if 'SWIPE_MODE_V1' in files['lvhome.h']:
    sys.exit('Sudah terpasang.')

CORE = r'''// ---------------- SWIPE_MODE_V1 ----------------
// Mode: 0 = tirai, 1 = geser (kirim beda saja), 2 = instan. shadow = cermin isi panel.
static int8_t swm=-1;
static uint16_t *smA=nullptr,*smB=nullptr,*smP=nullptr,*smLine=nullptr,*smBg=nullptr;
static int smState=0,smDir=0,smFrom=0,smTo=0,smR=0,smX=0,smY=0,smLX=0,smLY=0;   // 0 diam, 1 menunggu arah, 2 ikut jari, 3 diabaikan, 4 lepas = ganti
static uint32_t smT=0;
static int modeGet(){
  if(swm<0){ Preferences p; swm=1; if(p.begin("lvhome",true)){ swm=p.getUChar("swm",1); p.end(); } if(swm<0||swm>2) swm=1; }
  return swm;
}
static bool modeSet(int m){
  Preferences p; if(m<0||m>2||!p.begin("lvhome",false)) return false;
  bool ok=p.putUChar("swm",m)>0; p.end(); if(ok) swm=m; return ok;
}
static void smFree(){
  smState=0;
  if(smA){ free(smA); free(smB); free(smP); smA=smB=smP=nullptr; }
  if(smLine){ heap_caps_free(smLine); heap_caps_free(smBg); smLine=smBg=nullptr; }
}
static bool smAlloc(){
  if(smA) return true;
  smA=(uint16_t*)ps_malloc(W*H*2); smB=(uint16_t*)ps_malloc(W*H*2); smP=(uint16_t*)ps_malloc(W*H*2);
  smLine=(uint16_t*)heap_caps_malloc(W*4,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
  smBg=(uint16_t*)heap_caps_malloc(W*2,MALLOC_CAP_INTERNAL);
  if(smA&&smB&&smP&&smLine&&smBg) return true;
  free(smA); free(smB); free(smP); smA=smB=smP=nullptr;
  heap_caps_free(smLine); heap_caps_free(smBg); smLine=smBg=nullptr;
  return false;
}
// kirim hanya piksel yang beda dari isi panel (celah <= 12 px digabung)
static void smRow(int y,const uint16_t* n){
  uint16_t* o=shadow+y*W;
  for(int x=0;x<W;){
    while(x<W && o[x]==n[x]) x++;
    if(x>=W) break;
    int a=x,last=x;
    while(x<W && x-last<=12){ if(o[x]!=n[x]) last=x; x++; }
    int len=last-a+1;
    memcpy(smLine,n+a,len*2);
    display.pushImage(a,y,len,1,(lgfx::swap565_t*)smLine);
    memcpy(o+a,n+a,len*2);
  }
}
static void smSend(const uint16_t* img){ display.startWrite(); for(int y=0;y<H;y++) smRow(y,img+y*W); display.endWrite(); }
// tempel ikon/teks (piksel yang beda dari wallpaper) sejauh off px
static void smBlit(const uint16_t* s,int off){
  int a=off<0?-off:0, b=off>0?W-off:W;
  for(int x=a;x<b;x++) if(s[x]!=smBg[x]) smLine[x+off]=s[x];
}
static void smApply(int r){
  if(r==smR) return;
  const int y0=STATUS_H,y1=H-DOTS_H;
  display.startWrite();
  if(swm==0){   // tirai: hanya strip yang baru terbuka / tertutup lagi
    bool open=r>smR; int lo=open?smR:r, hi=open?r:smR;
    int x=smDir>0?W-hi:lo, w=hi-lo;
    const uint16_t* src=open?smB:smA;
    display.setClipRect(x,y0,w,y1-y0);
    display.pushImage(0,0,W,H,(lgfx::swap565_t*)src);
    display.clearClipRect();
    for(int y=y0;y<y1;y++) memcpy(shadow+y*W+x,src+y*W+x,w*2);
  } else {      // geser: wallpaper diam, susun per baris, kirim yang beda
    uint16_t* out=smLine+W;   // setengah kedua: hasil susunan (smLine dipakai smRow utk kirim)
    for(int y=y0;y<y1;y++){
      for(int x=0;x<W;x++) smBg[x]=__builtin_bswap16(glass[y*W+x]);
      memcpy(smLine,smBg,W*2);
      smBlit(smA+y*W,-smDir*r);
      smBlit(smB+y*W,smDir*(W-r));
      memcpy(out,smLine,W*2);
      smRow(y,out);
    }
  }
  display.endWrite();
  smR=r;
}
static void smSnap(uint16_t* dst){ lv_obj_invalidate(lv_screen_active()); lv_refr_now(disp); memcpy(dst,shadow,(size_t)W*H*2); }
static void smTile(int p){ lv_tileview_set_tile_by_index(tv,p,0,LV_ANIM_OFF); page=p; drawDots(); }
static void smStart(){
  memcpy(smP,shadow,(size_t)W*H*2);
  for(int i=0;i<APP_COUNT;i++) if(cellOf[i]) lv_obj_remove_state(cellOf[i],LV_STATE_PRESSED);
  smSnap(smA);
  smTile(smTo); smSnap(smB);
  page=smFrom; drawDots();
  memcpy(shadow,smP,(size_t)W*H*2);
  smSend(smA);   // hilangkan sorot tekan
  smR=0; hasMiss=false;
}
static void smFinish(bool commit){
  int goal=commit?W:0, r0=smR; uint32_t t=millis();
  for(;;){
    float k=(millis()-t)/160.0f; if(k>=1.0f) break;
    float e=1.0f-(1.0f-k)*(1.0f-k);
    smApply(r0+(int)((goal-r0)*e));
    delay(1);
  }
  smApply(goal);
  memcpy(smP,shadow,(size_t)W*H*2);
  smTile(commit?smTo:smFrom); smSnap(smA);
  memcpy(shadow,smP,(size_t)W*H*2);
  smSend(smA);   // titik halaman & sisa beda
  hasMiss=false;
}
static void smAbort(){
  if(smState==2 && tv){ smTile(smFrom); lv_obj_invalidate(lv_screen_active()); lvhPanelDirty=true; }
  smState=0;
}
// true = frame ini milik animasi geser (LVGL jangan menggambar)
static bool swipe(bool touched,int tx,int ty,bool plain){
  if(touched){
    if(smState==0){ smState=1; smX=tx; smY=ty; smT=millis(); }
    smLX=tx; smLY=ty;
  }
  if(smState==0) return false;
  int dx=smLX-smX, dy=smLY-smY;
  if(smState==1 && (abs(dx)>10 || abs(dy)>10)){
    bool chips=page==1 && smY<STATUS_H+CHIP_H;   // deretan chip punya geseran sendiri
    if(search||!tv||chips||smY<STATUS_H||abs(dx)<=abs(dy)) smState=3;
    else {
      lv_indev_reset(indev,NULL); lv_indev_wait_release(indev); act=A_NONE;   // batalkan ketukan
      smDir=dx<0?1:-1; smFrom=page; smTo=constrain(page+smDir,0,pages-1);
      if(smTo==smFrom) smState=3;
      else if(plain && modeGet()<2 && smAlloc()){ smState=2; smStart(); }
      else smState=4;
    }
  }
  int r=constrain(-smDir*dx,0,W);
  if(smState==2){
    if(!plain){ smAbort(); return false; }
    if(touched) smApply(r);
    else { smFinish(r>W/4 || (r>=36 && millis()-smT<280)); smState=0; }
    return true;
  }
  if(!touched){
    if(smState==4 && r>=36){ smTile(smTo); }
    smState=0;
  }
  return false;
}
'''

# ---- lvhome.h
s = files['lvhome.h']
a = s.find('static bool swOn=false;')
b = s.find('static lv_obj_t *ccScr=nullptr', a)
if a < 0 or b < 0:
    sys.exit('GAGAL: blok swipe lama tidak ditemukan. Tidak ada file yang diubah.')
files['lvhome.h'] = s[:a] + CORE + s[b:]
rep('lvhome.h', 'lv_obj_set_scrollbar_mode(tv,LV_SCROLLBAR_MODE_OFF);',
    'lv_obj_set_scrollbar_mode(tv,LV_SCROLLBAR_MODE_OFF);\n  lv_obj_remove_flag(tv,LV_OBJ_FLAG_SCROLLABLE);   // SWIPE_MODE_V1: geseran diurus swipe()')
rep('lvhome.h', '  if(resumed) swOn=false;\n', '  if(resumed) smAbort();\n')
rep('lvhome.h', '  swipe(touched,tx,ty);\n', '  if(swipe(touched,tx,ty,plain)){ needRedraw=false; lastFrame=millis(); return; }\n')
rep('lvhome.h', 'if(!ccOn) freeDraw(); lastFrame=0;', 'if(!ccOn) freeDraw(); smFree(); lastFrame=0;')
rep('lvhome.h', '}  // namespace lvh\n\nbool lvhOn(){',
    '}  // namespace lvh\n\nint lvhSwipeModeGet(){ return lvh::modeGet(); }\nbool lvhSwipeModeSet(int m){ return lvh::modeSet(m); }\n\nbool lvhOn(){')

# ---- phone.ino : baris Pengaturan
F = 'phone.ino'
rep(F, 'bool lvhOn(); void lvhCcEnd();', 'bool lvhOn(); int lvhSwipeModeGet(); bool lvhSwipeModeSet(int); void lvhCcEnd();')
rep(F, 'SR_ZOPEN, SR_ZCLOSE /* NAV_CFG_V1 */,', 'SR_ZOPEN, SR_ZCLOSE /* NAV_CFG_V1 */, SR_SWIPE /* SWIPE_MODE_V1 */,')
rep(F, 'SADD(SR_ICST,38);   /* ICONSTYLE_V1 */',
    'SADD(SR_ICST,38);   /* ICONSTYLE_V1 */\n#if defined(RP_BOARD_ACCRETION_V3)\n      SADD(SR_SWIPE,38);   // SWIPE_MODE_V1\n#endif\n')
rep(F, '    case SR_ICST:     return "gaya ikon',
    '    case SR_SWIPE:    return "animasi geser home tirai instan swipe slide transition";\n    case SR_ICST:     return "gaya ikon')
rep(F, 'case SR_SPI: case SR_WALL: case SR_ICST: case SR_ACCENT:', 'case SR_SPI: case SR_WALL: case SR_ICST: case SR_SWIPE: case SR_ACCENT:')
rep(F, '    case SR_ICST:     col=CHIP_ORANGE; break;', '    case SR_SWIPE:    col=CHIP_PURPLE; break;\n    case SR_ICST:     col=CHIP_ORANGE; break;')

rep(F, 'case SR_HOMEEDIT: us=UIC_GRID; break;', 'case SR_HOMEEDIT: us=UIC_GRID; break;   case SR_SWIPE: us=UIC_GRID; break;')

DRAW = r'''#if defined(RP_BOARD_ACCRETION_V3)
      case SR_SWIPE: {   // SWIPE_MODE_V1: pil Tirai / Geser / Instan
        const bool id=uiLang==LANG_ID; int m=lvhSwipeModeGet();
        settPrintFit(s,xl,ty-4,id?"Animasi Home":"Home animation",xr-150-8-xl,T().text);
        settPrintFit(s,xl,ty+6,m==0?(id?"Paling mulus":"Smoothest"):(m==1?(id?"Seperti HP":"Phone-like"):(id?"Paling ringan":"Lightest")),xr-150-8-xl,T().subtext);
        int sw=150, sx=xr-sw, sy=ry+(rh-22)/2, segW=sw/3;
        nyxAaRR(s, sx,sy,sw,22,11,T().surface2);
        nyxAaRR(s, sx+2+m*segW,sy+2,segW-4,18,9,T().accent);
        const char* sl[3]={id?"Tirai":"Wipe",id?"Geser":"Slide",id?"Instan":"Instant"};
        for(int k=0;k<3;k++){
          s.setTextColor(k==m?(uint16_t)0xFFFF:T().subtext);
          s.setCursor(sx+k*segW+segW/2-s.textWidth(sl[k])/2,sy+7); s.print(sl[k]);
        }
        } break;
#endif
'''
rep(F, '      case SR_ICST: {   // ICONSTYLE_V1: pil 3', DRAW + '      case SR_ICST: {   // ICONSTYLE_V1: pil 3')
TAP = r'''#if defined(RP_BOARD_ACCRETION_V3)
    case SR_SWIPE: {   // SWIPE_MODE_V1
      int sw=150, sx=xr-sw;
      if(x>=sx && x<=sx+sw){
        int m=(x-sx)*3/sw; if(m>2) m=2;
        if(!lvhSwipeModeSet(m)) showToast(RPTR("Gagal simpan"));
        needRedraw=true;
      }
      } break;
#endif
'''
rep(F, '    case SR_ICST: {   // ICONSTYLE_V1\n      int sw=150', TAP + '    case SR_ICST: {   // ICONSTYLE_V1\n      int sw=150')

for n, t in files.items():
    if t != orig[n]:
        open(P + n, 'w', encoding='utf-8', newline='').write(t)
        print('diubah:', P + n)
print('SWIPE_MODE_V1 terpasang.')
