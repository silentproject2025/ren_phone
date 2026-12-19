#!/usr/bin/env python3
"""
apply_cc_smooth.py -- RP_CC_REVEAL_V1 (khusus landscape, mis. Accretion v3)

1. TARIKAN Control Center: panel TIDAK lagi digeser (semua baris berubah tiap frame),
   melainkan DIBUKA seperti tirai dari atas. Tiap frame hanya baris baru yang disalin & dikirim ke panel
   (beberapa baris, bukan ~200). Portrait & Notification Shade tidak berubah.
2. SLIDER (kecerahan/volume): selagi di-drag, latar dikembalikan dari snapshot sesi tarik
   (bukan menggambar ulang Home/app penuh tiap gerakan).
Aman-gagal: toast/banner/screenshot/menu Daya/kunci/menu DI, sesi baru, cache basi -> jalur lama (penuh).
Mati total: -DRP_CC_REVEAL=0

Pakai (root repo):  python3 tools/patches/apply_cc_smooth.py [--check]
"""
import sys, os
PATH = os.path.join("firmware", "phone", "phone.ino")
MARK = "RP_CC_REVEAL_V1"

E1_OLD = "// Panel digeser turun: dasar panel = ph (mengikuti jari). Bagian tengah disalin lurus (cepat),\n"
E1_NEW = r"""// RP_CC_REVEAL_V1 ---------------------------------------------------------------------------
#ifndef RP_CC_REVEAL
#define RP_CC_REVEAL 1   // 0 = perilaku lama (panel digeser)
#endif
bool toastVisibleNow();                               // definisi di bawah
static int  rpDirtyLo=-1, rpDirtyHi=-1;               // hint utk rpPushCanvas: hanya baris [lo,hi) yg mungkin berubah (dipakai sekali)
static int  ccRevPainted=-1;                          // baris [0,n) canvas berisi panel dari frame lalu; -1 = tak diketahui
static int  ccRevFrom=0;                              // blit mulai dari baris ini
static int  ccFullLeft=0;                             // sisa frame yg dipaksa restore penuh
static bool ccSliderKeep=false;                       // snapshot ccBg dari sesi tarik masih sah selagi CC terbuka
static inline bool ccRevealOn(){ return RP_CC_REVEAL && currentOrient==ORIENT_LANDSCAPE; }
// Mode tirai: panel diam di tempat akhirnya; hanya baris [from, ph) yg ditambahkan.
static void ccCacheBlitReveal(LGFX_Sprite& s, int ph){
  const int mx=ccMarginX(), pw=ccPanelW(), PH=ccPanelH(), R=min(22, PH/2);
  int now=ph; if(now>PH) now=PH; if(now>s.height()) now=s.height();
  int from=(ccRevPainted<0)?0:ccRevFrom; if(from<0) from=0;
  auto clipRows=[&](int a,int b)->bool{ if(a<from) a=from; if(b>now) b=now; if(b<=a) return false; s.setClipRect(mx,a,pw,b-a); return true; };
  if(now>from){
    if(clipRows(R, PH-R))  ccCache.pushSprite(&s, 0, 0);
    if(clipRows(0, R))     ccCache.pushSprite(&s, 0, 0, (uint16_t)CC_CACHE_KEY);
    if(clipRows(PH-R, PH)) ccCache.pushSprite(&s, 0, 0, (uint16_t)CC_CACHE_KEY);
    s.clearClipRect();
  }
  ccRevPainted=now;
}
// Panel digeser turun: dasar panel = ph (mengikuti jari). Bagian tengah disalin lurus (cepat),
"""

E2_OLD = "    if(ph>0){ ccCacheBlit(s,ph); ccNoShadow=true; drawToast(s); ccNoShadow=false; }   // CC_NO_SHADOW_V1\n"
E2_NEW = ("    if(ph>0){ if(ccRevealOn()) ccCacheBlitReveal(s,ph); else { ccRevPainted=-1; ccCacheBlit(s,ph); } ccNoShadow=true; drawToast(s); ccNoShadow=false; }   // CC_NO_SHADOW_V1 + RP_CC_REVEAL_V1\n"
          "    else ccRevPainted = ccRevealOn() ? 0 : -1;\n")

E3_OLD = "  if(ph<=0) return;\n  ccDrawLiveH(s, ph, true);"
E3_NEW = "  ccRevPainted=-1;   // RP_CC_REVEAL_V1: jalur live menggambar penuh\n  if(ph<=0) return;\n  ccDrawLiveH(s, ph, true);"

E4_OLD = "#if RP_PUSH_DIFF\nstatic uint8_t* rpSh = nullptr;"
E4_NEW = "static bool ccMotionNow();   // RP_CC_REVEAL_V1: definisi di bawah\n#if RP_PUSH_DIFF\nstatic uint8_t* rpSh = nullptr;"

E5_OLD = "static void rpPushCanvas(){\n  uint32_t now=millis();\n"
E5_NEW = "static void rpPushCanvas(){\n  uint32_t now=millis();\n  const int hLo=rpDirtyLo, hHi=rpDirtyHi; rpDirtyLo=rpDirtyHi=-1;   // RP_CC_REVEAL_V1: sekali pakai, tak boleh basi\n"

E6_OLD = "  if(!rpFindDirtyRows(src, rpSh, rowB, H, y0, y1)){ rpStSkip++; return; }   // identik: panel sudah benar\n"
E6_NEW = """  int sLo=0, sHi=H;   // RP_CC_REVEAL_V1
#if RP_CC_REVEAL
  if(hLo>=0 && hHi>hLo && hHi<=H && ccMotionNow()){ sLo=hLo; sHi=hHi; }
#endif
  if(!rpFindDirtyRows(src+(size_t)sLo*rowB, rpSh+(size_t)sLo*rowB, rowB, sHi-sLo, y0, y1)){ rpStSkip++; return; }   // identik: panel sudah benar
  y0+=sLo; y1+=sLo;
"""

E7_OLD = """static bool ccBgRestore(){
#if CC_CACHE_V1
  if(!ccBgValid) return false;
  if(!ccMotionNow() || canvas.getColorDepth()!=16 || !canvas.getBuffer()
     || ccBg.width()!=canvas.width() || ccBg.height()!=canvas.height()){ ccBgValid=false; return false; }
  memcpy(canvas.getBuffer(), ccBg.getBuffer(), (size_t)canvas.width()*(size_t)canvas.height()*2);
  return true;
"""
E7_NEW = """static bool ccBgRestore(){
#if CC_CACHE_V1
  // RP_CC_REVEAL_V1: slider di-drag (CC diam) -> latar dari snapshot sesi tarik, bukan gambar ulang Home/app
  const bool slOK = RP_CC_REVEAL && ccSliderKeep && controlCenterOpen && ccSliderDrag && !panelPullActive && !ccAnimating
                    && !locked && !appSwitcherOpen && !homeAodActive && !powerMenuOpen && !callOverlayActive();
  if(!ccBgValid && !slOK){ ccRevPainted=-1; return false; }
  if((!ccMotionNow() && !slOK) || canvas.getColorDepth()!=16 || !canvas.getBuffer() || !ccBg.getBuffer()
     || ccBg.width()!=canvas.width() || ccBg.height()!=canvas.height()){ ccBgValid=false; ccRevPainted=-1; return false; }
  const int Hh=canvas.height();
  const size_t rowB=(size_t)canvas.width()*2;
  int cFrom=0, cTo=Hh;                         // baris yg disalin dari snapshot
  rpDirtyLo=rpDirtyHi=-1;
#if RP_CC_REVEAL
  {
    const bool ex = nyxShotThumbActive() || callBannerActive() || toastVisibleNow() || powerMenuOpen || lcOpen || diMenuOpen;
    const bool forceFull = ex || ccFullLeft>0 || !ccCacheValid;
    if(ccFullLeft>0) ccFullLeft--;
    if(!slOK && controlCenterOpen && ccRevealOn() && !forceFull && ccRevPainted>=0){
      const int PH=ccPanelH();
      int now=(int)ccOffset; if(now<0) now=0; if(now>PH) now=PH;
      int old=ccRevPainted; if(old>PH) old=PH;
      ccRevFrom = now<old ? now : old;         // buka: blit dari 'old'; tutup: tak ada yg di-blit
      cFrom=now; cTo=(now<old) ? old+4 : now;  // tutup: kembalikan latar utk baris yg tadinya panel; buka: tak perlu
      int hi=(now>old?now:old)+4; if(hi>Hh) hi=Hh;
      rpDirtyLo=ccRevFrom; rpDirtyHi=hi;
    } else ccRevPainted=-1;                    // restore penuh -> canvas bersih
  }
#endif
  if(cTo>Hh) cTo=Hh;
  if(cTo>cFrom) memcpy((uint8_t*)canvas.getBuffer()+(size_t)cFrom*rowB, (const uint8_t*)ccBg.getBuffer()+(size_t)cFrom*rowB, rowB*(size_t)(cTo-cFrom));
  return true;
"""

E8_OLD = "  if(!controlCenterOpen && !notifShadeOpen && !powerMenuOpen && !ccWarmOk) ccBlurFree();   // CC_GLASS_V1/OVERLAY_GLASS_V1: tak ada overlay -> lepas snapshot blur\n"
E8_NEW = E8_OLD + """#if RP_CC_REVEAL
  {  // RP_CC_REVEAL_V1: riwayat utk frame berikutnya
    const bool ex = nyxShotThumbActive() || callBannerActive() || toastVisibleNow() || powerMenuOpen || lcOpen || diMenuOpen;
    if(ex){ ccFullLeft=2; rpDirtyLo=rpDirtyHi=-1; }          // ada gambar di luar panel -> restore penuh 2 frame
    if(!ccMotionNow()){ ccRevPainted=-1; rpDirtyLo=rpDirtyHi=-1; }
    if(ccBgValid && ccMotionNow() && controlCenterOpen) ccSliderKeep=true;
    if(!controlCenterOpen) ccSliderKeep=false;
  }
#endif
"""

EDITS = [("blok statis + blit tirai", E1_OLD, E1_NEW), ("drawControlCenter: blit tirai", E2_OLD, E2_NEW),
         ("drawControlCenter: jalur live", E3_OLD, E3_NEW), ("fwd decl ccMotionNow", E4_OLD, E4_NEW),
         ("rpPushCanvas: ambil hint", E5_OLD, E5_NEW), ("rpPushCanvas: scan rentang", E6_OLD, E6_NEW),
         ("ccBgRestore", E7_OLD, E7_NEW), ("akhir renderCurrentFrame", E8_OLD, E8_NEW)]

def main():
    check = "--check" in sys.argv
    if not os.path.exists(PATH): sys.exit(f"tidak ada {PATH} -- jalankan dari root repo")
    src = open(PATH, encoding="utf-8").read()
    if MARK in src: print("sudah terpasang"); return
    out = src
    for name, old, new in EDITS:
        n = out.count(old)
        if n != 1: sys.exit(f"GAGAL: anchor '{name}' ditemukan {n}x (harus 1x). Tidak ada yang diubah.")
        out = out.replace(old, new)
    if check: print(f"OK: {len(EDITS)} anchor cocok"); return
    open(PATH + ".bak_cc_smooth", "w", encoding="utf-8").write(src)
    open(PATH, "w", encoding="utf-8").write(out)
    print(f"terpasang {len(EDITS)} perubahan. Cadangan: {PATH}.bak_cc_smooth")
if __name__ == "__main__": main()
