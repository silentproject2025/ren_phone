#!/usr/bin/env python3
"""CC_LUNCUR_V1 -- Control Center terbuka/tertutup sendiri sekali usap (Accretion v3). Jalankan dari root repo."""
import sys
P = 'firmware/phone/'
files = {n: open(P + n, encoding='utf-8', newline='').read() for n in ('lvcc.h', 'phone.ino')}
def die(m): sys.exit('GAGAL: ' + m + '. Tidak ada file yang diubah.')
if 'CC_LUNCUR_V1' in files['lvcc.h']: sys.exit('Sudah terpasang.')
def rep(n, old, new):
    if files[n].count(old) != 1: die('%s: anchor %r ditemukan %d kali' % (n, old[:50], files[n].count(old)))
    files[n] = files[n].replace(old, new)

CORE = r'''// ---------------- CC_LUNCUR_V1: sekali usap, CC terbuka/tertutup sendiri ----------------
// Isi panel diam; tiap frame hanya baris yang baru terbuka/tertutup yang dikirim.
int8_t ccGlideReq=0;                 // 1 = buka, -1 = tutup; diproses ccGlideTick() di loop()
static int8_t ccGlideV=-1;
bool ccGlideOn(){
  if(ccGlideV<0){ Preferences p; ccGlideV=1; if(p.begin("lvhome",true)){ ccGlideV=p.getUChar("ccgl",1); p.end(); } }
  return ccGlideV==1;
}
bool ccGlideSet(bool v){
  Preferences p; if(!p.begin("lvhome",false)) return false;
  bool ok=p.putUChar("ccgl",v?1:0)>0; p.end(); if(ok) ccGlideV=v?1:0; return ok;
}
void ccGlideTick(){
  if(!ccGlideReq) return;
  const bool open=ccGlideReq>0; ccGlideReq=0;
  ccAnimating=false;
  if(open){ controlCenterOpen=true; ccOffset=(float)SCR_H; }
  else    { controlCenterOpen=false; ccOffset=0; lvh::ccDrop(); }   // buang layar CC supaya latar blur berikutnya tidak basi
  renderCurrentFrame();              // canvas = tampilan akhir
  rpAsyncFinish();
  int done=0; const uint32_t t0=millis();
  while(done<SCR_H){
    float t=(millis()-t0)/220.0f; if(t>1.0f) t=1.0f;
    float e=1.0f-(1.0f-t)*(1.0f-t);
    int h=(int)(SCR_H*e+0.5f);
    if(h>done){
      display.startWrite();
      display.setClipRect(0, open?done:SCR_H-h, SCR_W, h-done);
      canvas.pushSprite(&display,0,0);
      display.clearClipRect();
      display.endWrite();
      done=h;
    } else delay(1);
  }
  rpPushForceFull(); lvhPanelDirty=true; needRedraw=true;
}
'''
F = 'lvcc.h'
rep(F, 'bool lvccUse(){ return lvhOn()', CORE + 'bool lvccUse(){ return lvhOn()')
rep(F, '#else\nbool lvccUse(){ return false; }', '#else\nint8_t ccGlideReq=0;\nbool ccGlideOn(){ return false; }\nbool ccGlideSet(bool){ return false; }\nvoid ccGlideTick(){}\nbool lvccUse(){ return false; }')

F = 'phone.ino'
rep(F, 'bool lvhOn(); int lvhSwipeModeGet();', 'extern int8_t ccGlideReq; bool ccGlideOn(); bool ccGlideSet(bool); void ccGlideTick();   // CC_LUNCUR_V1\nbool lvhOn(); int lvhSwipeModeGet();')
rep(F, '  controlCenterOpen=true;\n  ccAnimFromH=ccOffset; ccAnimToH=(float)ccPanelH();',
       '  controlCenterOpen=true;\n  if(lvccUse() && ccGlideOn()){ ccGlideReq=1; ccAnimating=false; ccOffset=(float)ccPanelH(); return; }   // CC_LUNCUR_V1\n  ccAnimFromH=ccOffset; ccAnimToH=(float)ccPanelH();')
rep(F, 'void closeControlCenter(){\n', 'void closeControlCenter(){\n  if(lvccUse() && ccGlideOn()){ ccGlideReq=-1; return; }   // CC_LUNCUR_V1\n')
rep(F, '  if(ccAnimating){\n    uiBoostKick();', '  ccGlideTick();   // CC_LUNCUR_V1\n\n  if(ccAnimating){\n    uiBoostKick();')
rep(F, '      panelPullBegin(gStartX < SCR_W/2, gStartY); // PANEL-PULL:',
'''      if(gStartX>=SCR_W/2 && lvccUse() && ccGlideOn()){   // CC_LUNCUR_V1: tidak ikut jari
        gGestureDone=true; openControlCenter(); wasTouched=touched; delay(1); return;
      }
      panelPullBegin(gStartX < SCR_W/2, gStartY); // PANEL-PULL:''')
rep(F, 'SR_SWIPE /* SWIPE_MODE_V1 */,', 'SR_SWIPE /* SWIPE_MODE_V1 */, SR_CCGL /* CC_LUNCUR_V1 */,')
rep(F, 'SADD(SR_SWIPE,38);   // SWIPE_MODE_V1\n', 'SADD(SR_SWIPE,38);   // SWIPE_MODE_V1\n      SADD(SR_CCGL,38);    // CC_LUNCUR_V1\n')
rep(F, '    case SR_SWIPE:    return "animasi', '    case SR_CCGL:     return "control center cc luncur animasi usap glide";\n    case SR_SWIPE:    return "animasi')
rep(F, 'case SR_ICST: case SR_SWIPE: case SR_ACCENT:', 'case SR_ICST: case SR_SWIPE: case SR_CCGL: case SR_ACCENT:')
rep(F, '    case SR_SWIPE:    col=CHIP_PURPLE; break;', '    case SR_SWIPE:    col=CHIP_PURPLE; break;\n    case SR_CCGL:     col=CHIP_PURPLE; break;')
rep(F, 'case SR_SWIPE: us=UIC_GRID; break;', 'case SR_SWIPE: us=UIC_GRID; break;   case SR_CCGL: us=UIC_ARROWS_UD; break;')
rep(F, '      case SR_SWIPE: {   // SWIPE_MODE_V1: pil', '''      case SR_CCGL: {   // CC_LUNCUR_V1
        const bool id=uiLang==LANG_ID;
        settPrintFit(s,xl,ty-4,id?"CC meluncur":"Gliding CC",xr-34-8-xl,T().text);
        settPrintFit(s,xl,ty+6,id?"Sekali usap, tidak ikut jari":"One swipe, no finger follow",xr-34-8-xl,T().subtext);
        iosSwitch(s,xr-34,ry+(rh-20)/2,ccGlideOn());
        } break;
      case SR_SWIPE: {   // SWIPE_MODE_V1: pil''')
rep(F, '    case SR_SWIPE: {   // SWIPE_MODE_V1\n', '''    case SR_CCGL:   // CC_LUNCUR_V1
      if(!ccGlideSet(!ccGlideOn())) showToast(RPTR("Gagal simpan"));
      needRedraw=true; break;
    case SR_SWIPE: {   // SWIPE_MODE_V1
''')
for n, t in files.items():
    open(P + n, 'w', encoding='utf-8', newline='').write(t)
print('CC_LUNCUR_V1 terpasang.')
