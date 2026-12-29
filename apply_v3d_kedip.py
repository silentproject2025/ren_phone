#!/usr/bin/env python3
# V3D_KEDIP_V1: selagi model tampil, push() tidak lagi mengirim canvas hitam ke area model.
# Jalankan dari akar repo ren_phone:  python apply_v3d_kedip.py
import sys
P = 'firmware/phone/phone.ino'
V = 'firmware/phone/v3d_renphone.ino'
def load(p): return open(p, 'rb').read().decode('utf-8', 'surrogateescape')
def save(p, s): open(p, 'wb').write(s.encode('utf-8', 'surrogateescape'))
def rep(s, a, b):
    if s.count(a) != 1: sys.exit('Gagal: penanda tidak cocok, tidak ada file yang diubah: ' + a[:60])
    return s.replace(a, b)
p, v = load(P), load(V)
if 'V3D_KEDIP_V1' in p: sys.exit('Patch sudah terpasang.')
nl = '\r\n' if '\r\n' in p else '\n'
p = rep(p, 'void push(){ if(nyxThFreezeFrame()) return;',
    '#if !RP_LFX_LINK' + nl + 'bool v3dPushHook();   // V3D_KEDIP_V1' + nl + '#endif' + nl + 'void push(){ if(nyxThFreezeFrame()) return;')
p = rep(p, 'if(!hpPushHook() && !hwsPushHook()) rpPushCanvas();',
    nl + '#if !RP_LFX_LINK' + nl + '  if(!v3dPushHook())' + nl + '#endif' + nl + '  if(!hpPushHook() && !hwsPushHook()) rpPushCanvas();')
hook = '''// V3D_KEDIP_V1: canvas tidak berisi model, jadi hanya bagian atas dan bawah yang dikirim selagi model tampil.
bool v3dPushHook(){
  if(!v3dView || curScreen() != SCR_AGPU || toastVisibleNow() || locked || controlCenterOpen || notifShadeOpen || appSwitcherOpen || diMenuOpen) return false;
  display.startWrite();
  display.setClipRect(0, 0, SCR_W, v3dTop()); canvas.pushSprite(0, 0);
  display.setClipRect(0, v3dBottom(), SCR_W, SCR_H - v3dBottom()); canvas.pushSprite(0, 0);
  display.clearClipRect();
  display.endWrite();
  rpPushForceFull();   // salinan diff-push tidak cocok lagi: push normal berikutnya kirim penuh
  return true;
}

// Dipanggil tiap putaran loop() SETELAH canvas dikirim.'''.replace('\n', nl)
v = rep(v, '// Dipanggil tiap putaran loop() SETELAH canvas dikirim.', hook)
save(P, p); save(V, v)
print('OK: kedip 3D Viewer sudah dipatch.')
