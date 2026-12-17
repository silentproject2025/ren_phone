#!/usr/bin/env python3
"""WP_OFFLOAD_V1: wallpaper di FFat diproses wpprep, hasilnya disimpan di FFat.
Pasang SETELAH apply_wp_ffat.py. Jalankan dari root repo: python apply_wp_ffat_prep.py"""
import sys, pathlib

INO = pathlib.Path("firmware/phone/phone.ino")
src = INO.read_text(encoding="utf-8", errors="surrogateescape")
if "WP_OFFLOAD_V1" in src:
    sys.exit("Patch sudah terpasang.")
if "WP_FFAT_V1" not in src:
    sys.exit("Pasang apply_wp_ffat.py dulu.")

def sub(old, new):
    global src
    n = src.count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor ketemu {n}x: {old[:70]!r}\nTidak ada file yang diubah.")
    src = src.replace(old, new)

BLOCK = r'''
// WP_OFFLOAD_BEGIN
// WP_OFFLOAD_V1: JPG di FFat dipinjamkan ke Luckfox (folder app Theme, tidak menimpa berkas pengguna), wpprep memprosesnya,
// hasil .wp ditarik ke FFat, lalu berkas pinjaman dihapus. Disalin sedikit-sedikit tiap loop supaya UI tidak macet.
static const char* wpOffCache(){ return (SCR_W>=SCR_H) ? "/wp_l.wp" : "/wp_p.wp"; }
static int  wpOffState = 0;            // 0 diam, 1 kirim JPG, 2 tunggu wpprep, 3 tarik hasil
static bool wpOffWant = false;
static uint8_t wpOffTried = 0;         // bit per orientasi: sekali coba per boot / upload
static int  wpOffW = 0;
static unsigned long wpOffT = 0, wpOffPoll = 0;
static File wpOffIn, wpOffOut;
static char wpOffSrc[48], wpOffRes[200];

static void wpOffCleanup(){
  if(wpOffIn) wpOffIn.close();
  if(wpOffOut) wpOffOut.close();
  wpOffState = 0;
  FFat.remove("/wp.tmp");
  const bool land[2] = { true, false };
  for(int i=0;i<2;i++){
    const char* mark = land[i] ? "/wpoff_l" : "/wpoff_p";
    if(!FFat.exists(mark)) continue;
    const char* tmp = land[i] ? "/apps/theme/data/wallpaper2.jpg" : "/apps/theme/data/wallpaper1.jpg";
    wpcInvalidate(tmp);
    SD_MMC.remove(tmp);
    if(!SD_MMC.exists(tmp)) FFat.remove(mark);
  }
}
// 1 = selesai, 0 = lanjut, -1 = gagal
static int wpOffCopy(){
  static uint8_t b[4096];
  for(int i=0;i<2;i++){
    const size_t r = wpOffIn.read(b, sizeof b);
    if(!r) return 1;
    if(wpOffOut.write(b, r)!=r) return -1;
  }
  return 0;
}
static void wpOffStep(){
  if(!ffatReady || !sdReady) return;
  const unsigned long now = millis();
  if(wpOffState && (SCR_W!=wpOffW || now-wpOffT>90000UL)){ wpOffCleanup(); return; }
  if(wpOffState==0){
    if(now-wpOffPoll<3000) return;
    wpOffPoll = now;
    if(FFat.exists("/wpoff_l") || FFat.exists("/wpoff_p")){ wpOffCleanup(); return; }   // sisa bila listrik mati
    const uint8_t bit = (SCR_W>=SCR_H) ? 1 : 2;
    if(!wpOffWant || (wpOffTried&bit) || !SD_MMC.exists("/.update/wpp.ok")) return;
    wpOffWant = false; wpOffTried |= bit;
    const char* tmp = (SCR_W>=SCR_H) ? "/apps/theme/data/wallpaper2.jpg" : "/apps/theme/data/wallpaper1.jpg";
    if(SD_MMC.exists(tmp)) return;
    wpOffIn = FFat.open(wpOffSrc, FILE_READ);
    if(!wpOffIn) return;
    if(wpOffIn.size() > 1024UL*1024UL){ wpOffIn.close(); return; }   // penyimpanan Luckfox sempit
    SD_MMC.mkdir("/apps"); SD_MMC.mkdir("/apps/theme"); SD_MMC.mkdir("/apps/theme/data");
    File m = FFat.open((SCR_W>=SCR_H) ? "/wpoff_l" : "/wpoff_p", FILE_WRITE);
    if(!m){ wpOffIn.close(); return; }
    m.write((const uint8_t*)"1", 1); m.close();
    wpOffOut = SD_MMC.open(tmp, FILE_WRITE);
    wpOffW = SCR_W; wpOffT = now; wpOffState = 1;
    if(!wpOffOut || wpcName(tmp, SCR_W, SCR_H, wpOffRes, sizeof wpOffRes)!=0) wpOffCleanup();
    return;
  }
  if(wpOffState==2){
    if(now-wpOffPoll<1000) return;
    wpOffPoll = now;
    if(!SD_MMC.exists(wpOffRes)) return;
    wpOffIn = SD_MMC.open(wpOffRes, FILE_READ);
    wpOffOut = FFat.open("/wp.tmp", FILE_WRITE);
    if(!wpOffIn || !wpOffOut){ wpOffCleanup(); return; }
    wpOffState = 3;
    return;
  }
  const int r = wpOffCopy();
  if(r==0) return;
  if(r<0){ wpOffCleanup(); return; }
  wpOffIn.close(); wpOffOut.close();
  if(wpOffState==1){ wpcRequest(); wpOffState = 2; return; }
  FFat.remove(wpOffCache());
  FFat.rename("/wp.tmp", wpOffCache());
  wpOffCleanup();
  loadWallpaper();
  needRedrawNow();
}
static bool wpOffTryCache(const char* srcPath){
  File s = FFat.open(srcPath, FILE_READ);
  if(!s) return false;
  const uint32_t srcSize = (uint32_t)s.size();
  s.close();
  File c = FFat.open(wpOffCache(), FILE_READ);
  if(!c) return false;
  uint8_t h[WPC_HDR];
  if(c.read(h, WPC_HDR)!=WPC_HDR || wpcCheckHdr(h, SCR_W, SCR_H, srcSize, (size_t)c.size())!=0){ c.close(); return false; }
  const size_t imgB = wpcImgBytes(SCR_W, SCR_H);
  wallpaperImg.setPsram(true);
  if(!wallpaperImg.createSprite(SCR_W,SCR_H)){ c.close(); return false; }
  uint8_t* dst = (uint8_t*)wallpaperImg.getBuffer();
  if(!dst || wallpaperImg.getColorDepth()!=16 || c.read(dst, imgB)!=imgB){ wallpaperImg.deleteSprite(); c.close(); return false; }
#if WP_BLUR_CARD
  const size_t blurB = wpcBlurBytes(SCR_W, SCR_H);
  if(wpcBlurMatches(h) && (size_t)c.size()==(size_t)WPC_HDR+imgB+blurB && wpbDimW(SCR_W)<=WPB_MAX_W){
    uint16_t* b=(uint16_t*)heap_caps_malloc(blurB, MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(b){
      if(c.read((uint8_t*)b, blurB)==blurB){ wpbBuf=b; wpbBw=wpbDimW(SCR_W); wpbBh=wpbDimH(SCR_H); wpbReady=true; }
      else heap_caps_free(b);
    }
  }
#endif
  c.close();
  return true;
}
// wallpaper baru diunggah: buang hasil lama
static void wpOffForget(){
  FFat.remove("/wp_l.wp"); FFat.remove("/wp_p.wp");
  wpOffTried = 0;
}
// WP_OFFLOAD_END
'''

sub("// WPPIPE_END\n", "// WPPIPE_END\n" + BLOCK)
# berkas pinjaman tidak boleh dianggap wallpaper dari app Theme
sub("if(wallpaperFileExists(thm)) return thm;",
    'if(!(ffatReady && FFat.exists((SCR_W>=SCR_H) ? "/wpoff_l" : "/wpoff_p")) && wallpaperFileExists(thm)) return thm;   // WP_OFFLOAD_V1')
sub("  if(sdReady && !onFfat && wpcTryLoad(wpPath)){",
'''  if(onFfat && wpOffTryCache(wpPath)){   // WP_OFFLOAD_V1
    if(!wpbReady) wpBlurBake();
    wallpaperReady=true;
    needRedrawNow();
    return true;
  }
  if(sdReady && !onFfat && wpcTryLoad(wpPath)){''')
sub("  if(sdReady && !onFfat){ wpcRequest();",
    '  if(onFfat){ strncpy(wpOffSrc, wpPath, sizeof(wpOffSrc)-1); wpOffWant = true; }   // WP_OFFLOAD_V1\n  if(sdReady && !onFfat){ wpcRequest();')
sub("      wpcInvalidate(fn.c_str());   // WPPIPE_V1: file sumber berubah -> cache Luckfox usang\n",
    "      wpcInvalidate(fn.c_str());   // WPPIPE_V1: file sumber berubah -> cache Luckfox usang\n      wpOffForget();   // WP_OFFLOAD_V1\n")
sub("#if RP_SD_REMOTE\n  lfxTick();\n#endif", "#if RP_SD_REMOTE\n  lfxTick();\n  wpOffStep();   // WP_OFFLOAD_V1\n#endif")
# prototipe untuk pemakai yang berada di atas blok
sub("// WP_FFAT_V1: di Accretion v3 salinan", "#if RP_SD_REMOTE\nstatic void wpOffForget();   // WP_OFFLOAD_V1\n#endif\n// WP_FFAT_V1: di Accretion v3 salinan")
first = "void wpcInvalidate(const char* srcPath);   // WPPIPE_V1: buang cache wallpaper buatan Luckfox utk file sumber ini\n"
sub(first, first + "static void wpOffForget();   // WP_OFFLOAD_V1\n")

INO.write_text(src, encoding="utf-8", errors="surrogateescape")
print("OK: WP_OFFLOAD_V1 terpasang.")
