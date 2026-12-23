#!/usr/bin/env python3
# apply_push_async.py -- PUSH_ASYNC_V1: kirim frame ke layar lewat DMA di latar (ala LVGL flush_cb + flush_ready),
# sementara CPU sudah menggambar frame berikutnya. Dulu push() menunggu seluruh kiriman SPI selesai (blocking),
# jadi waktu per frame = gambar + kirim. Sekarang ~ maks(gambar, kirim).
#
# Cara kerja:
#  * rpSh (salinan isi panel di PSRAM yang sudah dipakai diff-push) jadi buffer kirim: baris yang berubah disalin
#    canvas -> rpSh, lalu display.pushImageDMA() mengirim dari rpSh. canvas bebas diubah selama DMA jalan.
#  * Transaksi SPI sengaja dibiarkan terbuka sampai DMA selesai (pola sama dgn doom_renphone.ino): rpAsyncFinish().
#  * rpAsyncFinish() dipanggil: awal push(), awal loop() bila DMA sudah idle (tanpa menunggu), navPush(), appOnEnter()/
#    appOnExit(), dan lewat display.startWrite() (disembunyikan di class LGFX) -> semua kode lama yg buka transaksi
#    sendiri otomatis menunggu DMA dulu.
#  * Akses panel "asing" saat transaksi async terbuka (mis. kbFastTick) ditangkap lewat override writeCommand() ->
#    rpForeignTx naik -> diff-push tahu salinan panel basi -> kirim penuh (tidak ada hantu).
#  * TIDAK dipakai: layar NES/Doom, board dgn SD di bus layar (RP_SD_SPI), panel QSPI ST77922, diff-push mati.
# Matikan total: -DRP_PUSH_ASYNC=0  (perilaku kembali persis seperti sebelumnya).
# Pakai: python3 apply_push_async.py [path/ke/repo]
import sys, os
root = sys.argv[1] if len(sys.argv) > 1 else "."
def patch(rel, pairs, tag):
    p = os.path.join(root, "firmware", "phone", rel)
    s = open(p, encoding="utf-8").read()
    if tag in s:
        print(rel, ": sudah terpasang"); return
    for old, new in pairs:
        if s.count(old) != 1:
            print("GAGAL:", rel, "-> target tidak unik/tidak ada:", old.strip()[:80]); sys.exit(1)
        s = s.replace(old, new)
    open(p, "w", encoding="utf-8").write(s)
    print("OK:", rel)

DECL_OLD = "#if RP_PUSH_DIFF\nvolatile bool     rpOwnPush   = false;   // true selama push() sendiri menulis ke panel\n"
DECL_NEW = '''// PUSH_ASYNC_V1: lihat apply_push_async.py. Aktif hanya kalau diff-push aktif, panel bukan QSPI, SD tidak berbagi bus layar.
#ifndef RP_PUSH_ASYNC
#define RP_PUSH_ASYNC 1
#endif
#if RP_PUSH_ASYNC && RP_PUSH_DIFF && !RP_PANEL_ST77922 && !RP_SD_SPI
#define RP_ASYNC_ON 1
#else
#define RP_ASYNC_ON 0
#endif
#if RP_ASYNC_ON
volatile bool rpAsyncOpen = false;   // true = transaksi display terbuka & DMA frame terakhir mungkin masih jalan
void rpAsyncFinish();                // tunggu DMA selesai + tutup transaksi (definisi dekat rpPushCanvas)
#else
static inline void rpAsyncFinish(){}
#endif
''' + DECL_OLD

BEGIN_OLD = '''  void beginTransaction(void) override {
    if(!rpOwnPush) rpForeignTx = rpForeignTx + 1;
    lgfx::Bus_SPI::beginTransaction();
  }
'''
BEGIN_NEW = BEGIN_OLD + '''#if RP_ASYNC_ON
  // PUSH_ASYNC_V1: perintah panel dari kode lain selagi transaksi async terbuka tidak memanggil beginTransaction()
  // (transaksinya bersarang) -> hitung di sini supaya salinan isi panel (rpSh) dianggap basi.
  auto writeCommand(uint32_t data, uint_fast8_t bit_length) -> decltype(lgfx::Bus_SPI::writeCommand(data, bit_length)) override {
    if(rpAsyncOpen && !rpOwnPush) rpForeignTx = rpForeignTx + 1;
    return lgfx::Bus_SPI::writeCommand(data, bit_length);
  }
#endif
'''

CLS_OLD = "public:\n  LGFX(void) {\n    { auto cfg = _bus_instance.config();"
CLS_NEW = '''public:
#if RP_ASYNC_ON
  // PUSH_ASYNC_V1: semua display.startWrite() dari kode lain menunggu DMA frame sebelumnya dulu.
  void startWrite(bool transaction = true) { rpAsyncFinish(); lgfx::LGFX_Device::startWrite(transaction); }
#endif
  LGFX(void) {
    { auto cfg = _bus_instance.config();'''

HELP_OLD = "static void rpPlainPush(){ rpOwnPush=true; canvas.pushSprite(0,0); rpOwnPush=false; }\n"
HELP_NEW = HELP_OLD + '''#if RP_ASYNC_ON
bool nesIsPlaying(); bool doomIsBusy();
void rpAsyncFinish(){
  if(!rpAsyncOpen) return;
  display.waitDMA();
  rpAsyncOpen=false;
  display.endWrite();
}
// loop(): tutup transaksi bila DMA sudah selesai sendiri (tanpa menunggu, tidak menahan CPU).
static void rpAsyncIdleTick(){ if(rpAsyncOpen && !display.dmaBusy()) rpAsyncFinish(); }
static bool rpAsyncEligible(){
  if(display.getStartCount()!=0) return false;   // ada transaksi lain terbuka -> jalur lama
  if(curScreen()==SCR_NES || curScreen()==SCR_DOOM) return false;
  if(nesIsPlaying() || doomIsBusy()) return false;
  return true;
}
// Kirim baris y..y+h-1 dari rpSh (sudah berisi salinan canvas) lewat DMA, transaksi dibiarkan terbuka.
static void rpAsyncKick(int y, int h){
  if(h<=0 || !rpSh) return;
  const int W=canvas.width(); const size_t rowB=(size_t)W*2;
  rpOwnPush=true;
  if(!rpAsyncOpen){ display.lgfx::LGFX_Device::startWrite(true); rpAsyncOpen=true; }
  display.pushImageDMA(0, y, W, h, (const lgfx::swap565_t*)(rpSh+(size_t)y*rowB));
  rpOwnPush=false;
}
#endif
'''

patch("phone.ino", [
 (DECL_OLD, DECL_NEW),
 (BEGIN_OLD, BEGIN_NEW),
 (CLS_OLD, CLS_NEW),
 (HELP_OLD, HELP_NEW),
 ("static void rpPushCanvas(){\n  uint32_t now=millis();\n",
  "static void rpPushCanvas(){\n  rpAsyncFinish();   // PUSH_ASYNC_V1\n  uint32_t now=millis();\n"),
 ("  if((int32_t)(rpBypassUntil-now)>0){ rpShValid=false; rpStByp++; rpPlainPush(); return; }   // game/animasi penuh: tanpa overhead\n",
  "  if((int32_t)(rpBypassUntil-now)>0){\n"
  "#if RP_ASYNC_ON\n"
  "    if(rpAsyncEligible()){ memcpy(rpSh, src, need); rpAsyncKick(0,H); rpShValid=false; rpStByp++; return; }   // PUSH_ASYNC_V1\n"
  "#endif\n"
  "    rpShValid=false; rpStByp++; rpPlainPush(); return; }   // game/animasi penuh: tanpa overhead\n"),
 ("  if(!trusted){\n    rpPlainPush(); rpStFull++;\n",
  "  if(!trusted){\n"
  "#if RP_ASYNC_ON\n"
  "    if(clean && rpAsyncEligible()){   // PUSH_ASYNC_V1\n"
  "      memcpy(rpSh, src, need); rpAsyncKick(0,H); rpStFull++;\n"
  "      rpShValid=true; rpShW=W; rpShH=H; rpShRot=(int)display.getRotation(); rpShTx=rpForeignTx; rpShFullMs=now; rpBusy=0;\n"
  "      return;\n"
  "    }\n"
  "#endif\n"
  "    rpPlainPush(); rpStFull++;\n"),
 ("  rpOwnPush=true;\n  if(g0>=0){\n    display.setClipRect(0,y0,W,ha);",
  "#if RP_ASYNC_ON\n"
  "  if(rpAsyncEligible()){   // PUSH_ASYNC_V1: salin dulu ke rpSh, kirim dari sana lewat DMA, CPU langsung lanjut\n"
  "    if(g0>=0){\n"
  "      memcpy(rpSh+(size_t)y0*rowB,     src+(size_t)y0*rowB,     rowB*(size_t)ha);\n"
  "      memcpy(rpSh+(size_t)(g1+1)*rowB, src+(size_t)(g1+1)*rowB, rowB*(size_t)hb);\n"
  "      rpAsyncKick(y0, ha); rpAsyncKick(g1+1, hb);\n"
  "    } else { memcpy(rpSh+(size_t)y0*rowB, src+(size_t)y0*rowB, rowB*(size_t)h); rpAsyncKick(y0, h); }\n"
  "    if(rpBusy>=6){ rpBypassUntil=now+400; rpBusy=0; rpShValid=false; }\n"
  "    return;\n"
  "  }\n"
  "#endif\n"
  "  rpOwnPush=true;\n  if(g0>=0){\n    display.setClipRect(0,y0,W,ha);"),
 ("  unsigned long t0=micros(); if(!hpPushHook()",
  "  unsigned long t0=micros(); rpAsyncFinish(); if(!hpPushHook()"),
 ("void navPush(Screen s){\n  hwsLeave(\"navPush\",1);",
  "void navPush(Screen s){\n  rpAsyncFinish();   // PUSH_ASYNC_V1\n  hwsLeave(\"navPush\",1);"),
 ("void appOnEnter(Screen s){ int i=", "void appOnEnter(Screen s){ rpAsyncFinish(); int i="),
 ("void appOnExit(Screen s){  int i=",  "void appOnExit(Screen s){  rpAsyncFinish(); int i="),
 ("void loop(){\n  rpHLLoopPoll();\n",
  "void loop(){\n#if RP_ASYNC_ON\n  rpAsyncIdleTick();   // PUSH_ASYNC_V1\n#endif\n  rpHLLoopPoll();\n"),
], "PUSH_ASYNC_V1")
