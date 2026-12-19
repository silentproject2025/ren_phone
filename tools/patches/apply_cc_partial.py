#!/usr/bin/env python3
"""
apply_cc_partial.py -- CC_PARTIAL_V1 (Accretion v3 / ST7796, uji dulu)

Mengurangi trafik PSRAM saat Control Center / Notification Shade digeser:
  1. ccBgRestore() hanya menyalin baris yang pernah tertutup panel (+margin), bukan seluruh 307 KB.
  2. rpPushCanvas() hanya membandingkan baris itu (hint) dengan salinan bayangan rpSh.
Aman-gagal: kalau ada overlay lain (toast, banner, thumbnail screenshot, menu Daya, kunci layar, menu DI),
sesi baru, atau panel belum punya riwayat -> kembali ke salin/bandingkan penuh (perilaku lama).
Mati total: -DRP_CC_PARTIAL=0

Pakai (dari root repo):
    python3 tools/patches/apply_cc_partial.py --check
    python3 tools/patches/apply_cc_partial.py
Idempoten & atomik. Cadangan: phone.ino.bak_cc_partial
"""
import sys, os
PATH = os.path.join("firmware", "phone", "phone.ino")
MARK = "CC_PARTIAL_V1"

EDITS = [
 ("extern nsOffset",
  "extern bool nsAnimating;   // phone_notif_center.ino\n",
  "extern bool nsAnimating;   // phone_notif_center.ino\nextern float nsOffset;     // CC_PARTIAL_V1 (phone_notif_center.ino)\n"),

 ("hint global (di luar #if RP_PUSH_DIFF)",
  "#if RP_PUSH_DIFF\nstatic uint8_t* rpSh = nullptr;",
  "#ifndef RP_CC_PARTIAL\n#define RP_CC_PARTIAL 1   // CC_PARTIAL_V1: 0 = perilaku lama\n#endif\nstatic int rpDirtyHint = -1;   // CC_PARTIAL_V1: >0 = hanya baris 0..hint-1 yang mungkin berubah (dipakai sekali oleh rpPushCanvas)\nstatic bool ccMotionNow();     // CC_PARTIAL_V1: definisi di bawah\n#if RP_PUSH_DIFF\nstatic uint8_t* rpSh = nullptr;"),

 ("rpPushCanvas: ambil hint sekali",
  "static void rpPushCanvas(){\n  uint32_t now=millis();\n",
  "static void rpPushCanvas(){\n  uint32_t now=millis();\n  const int hintRows=rpDirtyHint; rpDirtyHint=-1;   // CC_PARTIAL_V1: dipakai sekali, tak boleh basi\n"),

 ("rpPushCanvas: cari baris berubah hanya di hint",
  "  if(!rpFindDirtyRows(src, rpSh, rowB, H, y0, y1)){ rpStSkip++; return; }   // identik: panel sudah benar\n",
  "  int scanRows=H;   // CC_PARTIAL_V1\n#if RP_CC_PARTIAL\n  if(hintRows>0 && hintRows<H && ccMotionNow()) scanRows=hintRows;\n#endif\n  if(!rpFindDirtyRows(src, rpSh, rowB, scanRows, y0, y1)){ rpStSkip++; return; }   // identik: panel sudah benar\n"),

 ("ccBgRestore: salin parsial",
  "  memcpy(canvas.getBuffer(), ccBg.getBuffer(), (size_t)canvas.width()*(size_t)canvas.height()*2);\n  return true;\n",
  """  {  // CC_PARTIAL_V1: hanya baris yg pernah tertutup panel (+margin) yang perlu dikembalikan dari snapshot
    const int Hh=canvas.height();
    int rows=Hh;
#if RP_CC_PARTIAL
    const bool exNow = nyxShotThumbActive() || callBannerActive() || toastVisibleNow() || powerMenuOpen || lcOpen || diMenuOpen;
    if(ccFullLeft>0){ ccFullLeft--; }
    else if(!exNow && ccCovPrev>=0){
      int cov=ccCovNow(); if(ccCovPrev>cov) cov=ccCovPrev;
      rows=cov+CC_PARTIAL_MARGIN; if(rows>Hh) rows=Hh; if(rows<1) rows=1;
      if(rows<Hh) rpDirtyHint=rows;
    }
#endif
    memcpy(canvas.getBuffer(), ccBg.getBuffer(), (size_t)canvas.width()*(size_t)rows*2);
  }
  return true;
"""),

 ("ccBgRestore: statis + ccCovNow",
  "static bool ccBgRestore(){\n",
  """// CC_PARTIAL_V1: bawah panel pada frame sebelumnya / sekarang. -1 = tak ada riwayat (restore penuh).
#define CC_PARTIAL_MARGIN 32   // bayangan, pegangan (ph-9..ph+4), pembulatan
bool toastVisibleNow();        // definisi di bawah (CC_PARTIAL_V1 memakainya lebih awal)
static int ccCovPrev=-1;
static int ccFullLeft=0;       // sisa frame yg dipaksa restore penuh (setelah ada overlay ekstra)
static int ccCovNow(){
  float o = controlCenterOpen ? ccOffset : (notifShadeOpen ? nsOffset : 0.0f);
  if(o<0) o=0; if(o>4000.0f) o=4000.0f;
  return (int)o;
}
static bool ccBgRestore(){
"""),

 ("akhir renderCurrentFrame: catat riwayat",
  "  if(!controlCenterOpen && !notifShadeOpen && !powerMenuOpen && !ccWarmOk) ccBlurFree();   // CC_GLASS_V1/OVERLAY_GLASS_V1: tak ada overlay -> lepas snapshot blur\n",
  """  if(!controlCenterOpen && !notifShadeOpen && !powerMenuOpen && !ccWarmOk) ccBlurFree();   // CC_GLASS_V1/OVERLAY_GLASS_V1: tak ada overlay -> lepas snapshot blur
#if RP_CC_PARTIAL
  {  // CC_PARTIAL_V1: catat riwayat utk frame berikutnya
    const bool ex = nyxShotThumbActive() || callBannerActive() || toastVisibleNow() || powerMenuOpen || lcOpen || diMenuOpen;
    if(ex){ ccFullLeft=2; rpDirtyHint=-1; }                 // ada gambar di luar area panel -> 2 frame berikut restore penuh
    ccCovPrev = ccMotionNow() ? ccCovNow() : -1;            // sesi baru / diam -> restore penuh
    if(!ccMotionNow()) rpDirtyHint=-1;
  }
#endif
"""),
]

def main():
    check = "--check" in sys.argv
    if not os.path.exists(PATH): sys.exit(f"tidak ada {PATH} -- jalankan dari root repo")
    src = open(PATH, encoding="utf-8").read()
    if MARK in src:
        print("sudah terpasang (penanda CC_PARTIAL_V1 ada)"); return
    out = src
    for name, old, new in EDITS:
        n = out.count(old)
        if n != 1:
            sys.exit(f"GAGAL: anchor '{name}' ditemukan {n}x (harus tepat 1x). Tidak ada yang diubah.")
        out = out.replace(old, new)
    if check:
        print(f"OK: {len(EDITS)} anchor cocok, siap dipasang"); return
    open(PATH + ".bak_cc_partial", "w", encoding="utf-8").write(src)
    open(PATH, "w", encoding="utf-8").write(out)
    print(f"terpasang {len(EDITS)} perubahan. Cadangan: {PATH}.bak_cc_partial")

if __name__ == "__main__": main()
