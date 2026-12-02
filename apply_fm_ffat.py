#!/usr/bin/env python3
# apply_fm_ffat.py -- FM_FFAT_V1
# Jalankan dari root repo:  python3 apply_fm_ffat.py   (--check = cek anchor saja)
# File Explorer di layar HP kini bisa membaca flash internal (FFat), bukan cuma SD Card:
#   * ketuk judul "Files [SD]" di pojok kiri atas -> ganti ke "Files [FFat]" (dan sebaliknya)
#   * browse folder, baca file teks, hapus file/folder di FFat
#   * gambar JPG/PNG/BMP di FFat dibuka langsung di File Explorer (maks 4 MB, di-skala muat layar)
#   * video (.mjpeg/.avi) tetap hanya dari SD Card (pemutarnya memang berbasis SD)
#   * kalau SD tidak terdeteksi tapi FFat ada, File Explorer otomatis langsung ke FFat
import os, sys
M = "FM_FFAT_V1"
F = os.path.join("firmware", "phone", "phone.ino")
CHECK = "--check" in sys.argv
def rd(p): return open(p, encoding="utf-8", newline="").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="").write(s)
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)
if not os.path.exists(F): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % F)
ph = rd(F)
if M in ph: print("sudah terpasang"); sys.exit(0)

# 1) state + helper (setelah deklarasi expViewFileName)
ph = sub(ph, 'String expViewContent = "";\nString expViewFileName = "";\n',
r'''String expViewContent = "";
String expViewFileName = "";
// FM_FFAT_V1: File Explorer bisa memilih penyimpanan: SD Card (default) atau flash internal (FFat).
bool expUseFfat = false;
static fs::FS& expFs(){ return expUseFfat ? (fs::FS&)FFat : (fs::FS&)SD_MMC; }
static bool expAvail(){ return expUseFfat ? ffatReady : sdReady; }
bool rpPngDims(const uint8_t* d, size_t len, int* w, int* h);
float rpPngFitScale(int iw,int ih,int boxW,int boxH);
bool expViewIsImg = false;             // true = expViewFileName berisi gambar FFat yg ada di sprite expImg
LGFX_Sprite expImg(&display);
static PsramJpeg expJpeg;
static int expJpegCb(JPEGDRAW* d){
  expImg.pushImage(d->x, d->y, d->iWidth, d->iHeight, (lgfx::swap565_t*)d->pPixels);
  return 1;
}
static void expImgFree(){ expImg.deleteSprite(); expViewIsImg = false; }
#define EXP_IMG_MAX_BYTES (4u*1024u*1024u)
static int expImgBoxW(){ return SCR_W - 16; }
static int expImgBoxH(){ return (backY() - 6 - 4 - 12) - (44 + 24); }   // di antara label "File:" dan caption
// Buka gambar dari FFat: baca ke PSRAM, decode ke sprite expImg (contain, di tengah, tidak diperbesar).
static void expOpenImageFfat(const String& path){
  File f = expFs().open(path.c_str(), FILE_READ);
  if(!f){ showToast(RPTR("Gagal membaca file")); vibError(); return; }
  size_t sz = (size_t)f.size();
  if(sz < 16 || sz > EXP_IMG_MAX_BYTES){ f.close(); showToast(RPTR("Gambar terlalu besar (maks 4 MB)")); vibWarn(); return; }
  uint8_t* b = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!b){ f.close(); showToast(RPTR("PSRAM tidak cukup")); vibError(); return; }
  size_t got = 0;
  while(got < sz){
    size_t want = sz - got; if(want > 16384) want = 16384;
    int n = f.read(b + got, want);
    if(n <= 0) break;
    got += (size_t)n;
  }
  f.close();
  if(got != sz){ heap_caps_free(b); showToast(RPTR("Gagal membaca file")); vibError(); return; }

  int boxW = expImgBoxW(), boxH = expImgBoxH();
  if(boxH < 16){ heap_caps_free(b); return; }
  expImg.deleteSprite();
  expImg.setPsram(true);
  if(!expImg.createSprite(boxW, boxH)){ heap_caps_free(b); showToast(RPTR("PSRAM tidak cukup")); vibError(); return; }
  expImg.fillSprite(T().surface);

  int iw = 0, ih = 0;
  bool ok = false;
  const char* why = "Format gambar tidak dikenal";
  if(sz > 8 && b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G'){
    if(!rpPngDims(b, sz, &iw, &ih)) why = "File PNG rusak";
    else if((long)iw * (long)ih > 8000000L) why = "PNG terlalu besar (resolusi)";
    else {
      float sc = rpPngFitScale(iw, ih, boxW, boxH);
      int dw = (int)((float)iw * sc + 0.5f), dh = (int)((float)ih * sc + 0.5f);
      if(dw < 1) dw = 1; if(dh < 1) dh = 1;
      ok = expImg.drawPng(b, (uint32_t)sz, (boxW - dw) / 2, (boxH - dh) / 2, 0, 0, 0, 0, sc, sc);
      if(!ok) why = "Gagal decode PNG";
    }
  } else if(sz > 4 && b[0] == 0xFF && b[1] == 0xD8){
    if(!expJpeg->openRAM(b, (int)sz, expJpegCb)) why = "Gagal decode (JPG progresif?)";
    else {
      iw = expJpeg->getWidth(); ih = expJpeg->getHeight();
      int scale = 0;
      float ratio = max((float)iw / boxW, (float)ih / boxH);
      if(ratio > 4) scale = JPEG_SCALE_EIGHTH;
      else if(ratio > 2) scale = JPEG_SCALE_QUARTER;
      else if(ratio > 1) scale = JPEG_SCALE_HALF;
      int sh = (scale == JPEG_SCALE_EIGHTH) ? 3 : (scale == JPEG_SCALE_QUARTER) ? 2 : (scale == JPEG_SCALE_HALF) ? 1 : 0;
      int dw = iw >> sh, dh = ih >> sh;
      int dx = max(0, (boxW - dw) / 2), dy = max(0, (boxH - dh) / 2);
      expJpeg->setPixelType(RGB565_BIG_ENDIAN);
      ok = expJpeg->decode(dx, dy, scale) != 0;
      expJpeg->close();
      if(!ok) why = "Gagal decode JPG";
    }
  } else if(sz > 54 && b[0] == 'B' && b[1] == 'M'){
    iw = (int)((int32_t)(b[18] | (b[19] << 8) | (b[20] << 16) | ((uint32_t)b[21] << 24)));
    ih = (int)((int32_t)(b[22] | (b[23] << 8) | (b[24] << 16) | ((uint32_t)b[25] << 24)));
    if(ih < 0) ih = -ih;
    if(iw < 1 || ih < 1 || (long)iw * (long)ih > 8000000L) why = "BMP rusak / terlalu besar";
    else {
      float sc = rpPngFitScale(iw, ih, boxW, boxH);
      int dw = (int)((float)iw * sc + 0.5f), dh = (int)((float)ih * sc + 0.5f);
      if(dw < 1) dw = 1; if(dh < 1) dh = 1;
      ok = expImg.drawBmp(b, (uint32_t)sz, (boxW - dw) / 2, (boxH - dh) / 2, 0, 0, 0, 0, sc, sc);
      if(!ok) why = "Gagal decode BMP";
    }
  }
  heap_caps_free(b);
  if(!ok){ expImg.deleteSprite(); showToast(why); vibWarn(); return; }
  char cap[48];
  snprintf(cap, sizeof cap, "%dx%d  %u KB", iw, ih, (unsigned)((sz + 512) / 1024));
  expViewFileName = path;
  expViewContent = String(cap);
  expViewIsImg = true;
  expViewScrollY = 0; expViewScrollVel = 0;
  needRedraw = true;
}
''', "state expView")

# 2) scanSdFiles -> pakai penyimpanan terpilih
ph = sub(ph, '  if (!sdReady) return;\n  if (!expEnsureBuf()) return;\n  File dir = SD_MMC.open(expCwd.c_str());',
              '  if (!expAvail()) return;   // FM_FFAT_V1\n  if (!expEnsureBuf()) return;\n  File dir = expFs().open(expCwd.c_str());', "scan open")
ph = sub(ph, '    dir = SD_MMC.open("/");\n    if (!dir) return;', '    dir = expFs().open("/");\n    if (!dir) return;', "scan root")

# 3) Kembali / Tutup: bebaskan sprite gambar
ph = sub(ph, '  if(expViewFileName.length() > 0){\n    expViewFileName = ""; expViewContent = "";\n    expViewScrollY = 0; expViewScrollVel = 0;\n    needRedraw = true;\n    return;\n  }\n  if(expCwd != "/"){ expGoUp(); return; }',
              '  if(expViewFileName.length() > 0){\n    expViewFileName = ""; expViewContent = "";\n    expViewScrollY = 0; expViewScrollVel = 0;\n    expImgFree();   // FM_FFAT_V1\n    needRedraw = true;\n    return;\n  }\n  if(expCwd != "/"){ expGoUp(); return; }', "goback")

# 4) buka file
ph = sub(ph, '  if(low.endsWith(".jpg") || low.endsWith(".jpeg") || low.endsWith(".png") || low.endsWith(".bmp")){\n    expKeepCwdOnce = true;',
r'''  if(expUseFfat){   // FM_FFAT_V1
    if(low.endsWith(".jpg") || low.endsWith(".jpeg") || low.endsWith(".png") || low.endsWith(".bmp")){ expOpenImageFfat(path); return; }
    if(low.endsWith(".mjpeg") || low.endsWith(".avi")){ showToast(RPTR("Video hanya bisa dari SD Card")); vibWarn(); return; }
  }
  if(low.endsWith(".jpg") || low.endsWith(".jpeg") || low.endsWith(".png") || low.endsWith(".bmp")){
    expKeepCwdOnce = true;''', "open image")
ph = sub(ph, '  File f = SD_MMC.open(path.c_str(), FILE_READ);\n  if(!f){\n    expViewFileName = path; expViewContent = "Gagal membaca isi file.";',
              '  File f = expFs().open(path.c_str(), FILE_READ);   // FM_FFAT_V1\n  if(!f){\n    expViewFileName = path; expViewContent = "Gagal membaca isi file.";', "open text")

# 5) hapus
ph = sub(ph, '    ok = SD_MMC.rmdir(path.c_str());', '    ok = expFs().rmdir(path.c_str());   // FM_FFAT_V1', "rmdir")
ph = sub(ph, '    galForgetFile(path.c_str());               // buang thumbnail cache-nya juga (sebelum file hilang)\n    ok = SD_MMC.remove(path.c_str());',
              '    if(!expUseFfat) galForgetFile(path.c_str());   // buang thumbnail cache-nya juga (sebelum file hilang); cache hanya ada di SD\n    ok = expFs().remove(path.c_str());   // FM_FFAT_V1', "remove")

# 6) pointer tick
ph = sub(ph, 'expViewFileName.length() > 0 || !sdReady || webPwEditing', 'expViewFileName.length() > 0 || !expAvail() || webPwEditing', "pointer tick")

# 7) enter / exit
ph = sub(ph, '  expKeepCwdOnce = false;\n  expViewScrollY = 0;    // v12\n',
r'''  expKeepCwdOnce = false;
  expImgFree();                                                       // FM_FFAT_V1
  if(expUseFfat && !ffatReady) expUseFfat = false;                    // FFat tidak ada -> SD
  if(!expUseFfat && !sdReady && ffatReady) expUseFfat = true;         // SD tidak ada tapi FFat ada -> langsung FFat
  expViewScrollY = 0;    // v12
''', "enter")
ph = sub(ph, 'void fileExpExit(){ webFmArm();', 'void fileExpExit(){ expImgFree(); /*FM_FFAT_V1*/ webFmArm();', "exit")

# 8) gambar
ph = sub(ph, '    s.setTextColor(0x3ADF);s.setCursor(8,26);s.print("File Explorer");',
              '    s.setTextColor(0x3ADF);s.setCursor(8,26);s.print(expUseFfat ? "Files [FFat]" : "Files [SD]");   // FM_FFAT_V1: ketuk = ganti penyimpanan', "title")
ph = sub(ph, '    s.drawFastHLine(10,viewTop+20,SCR_W-20,T().divider);\n\n    // v12: isi file di-wrap',
r'''    s.drawFastHLine(10,viewTop+20,SCR_W-20,T().divider);

    if(expViewIsImg){   // FM_FFAT_V1: pratinjau gambar dari FFat
      if(expImg.width() > 0) expImg.pushSprite(&s, 8, viewTop + 24);
      s.setTextColor(T().subtext); s.setCursor(10, viewBot - 14); s.print(expViewContent.c_str());
      drawBack(s);drawToast(s);
      return;
    }

    // v12: isi file di-wrap''', "img draw")
ph = sub(ph, '  if(!sdReady){\n    s.setTextColor(T().danger);s.setTextSize(2);s.setCursor(20,80);\n    s.print(RPTR("SD Card Tdk Siap"));\n    drawBack(s);drawToast(s);\n    return;\n  }\n\n  expClampScroll();',
              '  if(!expAvail()){   // FM_FFAT_V1\n    s.setTextColor(T().danger);s.setTextSize(2);s.setCursor(20,80);\n    if(expUseFfat) s.print("FFat Tdk Siap"); else s.print(RPTR("SD Card Tdk Siap"));\n    drawBack(s);drawToast(s);\n    return;\n  }\n\n  expClampScroll();', "not ready")
ph = sub(ph, '    s.print(RPTR("SD Card Kosong / Belum ada file."));',
              '    if(expUseFfat) s.print("FFat kosong / belum ada file."); else s.print(RPTR("SD Card Kosong / Belum ada file."));   // FM_FFAT_V1', "empty")

# 9) sentuhan: ganti penyimpanan + gating
ph = sub(ph, '    if(expCwd == "/" && wifiConnected && webServerRunning && y >= 31 && y < 44){   // WEBPW_EDIT_V1: ketuk baris login',
r'''    if(expCwd == "/" && y >= 18 && y < 31 && x < 100){   // FM_FFAT_V1: ketuk judul = ganti SD <-> FFat
      bool want = !expUseFfat;
      if(want && !ffatReady){ showToast(RPTR("FFat tidak tersedia")); vibWarn(); return; }
      if(!want && !sdReady){ showToast(RPTR("SD Card Tdk Siap")); vibWarn(); return; }
      expUseFfat = want; expScrollItem = 0; expDelArmIdx = -1;
      scanSdFiles(); expClampScroll(); needRedraw = true; return;
    }

    if(expCwd == "/" && wifiConnected && webServerRunning && y >= 31 && y < 44){   // WEBPW_EDIT_V1: ketuk baris login''', "toggle")
ph = sub(ph, '    if(!sdReady) return;\n\n    // Prev/Next (tombol langsung)', '    if(!expAvail()) return;   // FM_FFAT_V1\n\n    // Prev/Next (tombol langsung)', "touch gate")

if CHECK: print("OK: semua anchor ditemukan"); sys.exit(0)
wr(F, ph)
print("terpasang: " + M)
