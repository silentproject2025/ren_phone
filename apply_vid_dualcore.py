#!/usr/bin/env python3
# VID_DUAL_V1: video besar (480x300) digambar di core 0, core 1 tetap menerima dari Luckfox.
# Mati secara bawaan. Aktif bila file .update/dual ada di folder data Luckfox. Jalankan dari akar repo ren_phone.
import sys

P = "firmware/phone/doom_renphone.ino"
s = open(P, encoding="utf-8").read()
if "VID_DUAL_V1" in s:
    sys.exit("sudah terpasang")

def sub(old, new):
    global s
    if s.count(old) != 1:
        sys.exit("gagal, bagian ini tidak cocok (tidak ada yang diubah): " + old[:60])
    s = s.replace(old, new)

# 1) task penggambar
sub("static uint8_t* lfxDrx2 = nullptr;\n", r'''static uint8_t* lfxDrx2 = nullptr;

// VID_DUAL_V1: layar hanya dipakai SATU core pada satu waktu. Core 1 wajib vdWait() sebelum menyentuh layar.
struct VidDual { TaskHandle_t task; uint8_t* fb; uint16_t* dma[2]; uint16_t pal[256]; volatile bool busy; };
static VidDual vd;
static void vdTask(void*){
  static const uint8_t ra[6] = { 0, 0, 1, 2, 2, 3 }, rb[6] = { 0, 1, 1, 2, 3, 3 };
  for(;;){
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    const int ox = (display.width() - 480) / 2, oy = (display.height() - 300) / 2;
    int c = 0;
    for(int y = 0; y + 4 <= VF_H; y += 4){
      const uint8_t* src = vd.fb + (size_t)y * VF_W;
      uint16_t* o = vd.dma[c];
      for(int j = 0; j < 6; j++){
        const uint8_t* la = src + ra[j] * VF_W;
        const uint8_t* lb = src + rb[j] * VF_W;
        for(int x = 0; x < VF_W; x += 2){
          uint16_t a = __builtin_bswap16(vd.pal[la[x]]), b = __builtin_bswap16(vd.pal[la[x + 1]]);
          if(la != lb){ a = vidAvg(a, __builtin_bswap16(vd.pal[lb[x]])); b = vidAvg(b, __builtin_bswap16(vd.pal[lb[x + 1]])); }
          *o++ = __builtin_bswap16(a); *o++ = __builtin_bswap16(vidAvg(a, b)); *o++ = __builtin_bswap16(b);
        }
      }
      display.waitDMA();
      display.pushImageDMA(ox, oy + y * 3 / 2, 480, 6, (const lgfx::swap565_t*)vd.dma[c]);
      c ^= 1;
    }
    display.waitDMA();
    __atomic_store_n(&vd.busy, false, __ATOMIC_RELEASE);
    vTaskDelay(1);   // beri napas IDLE0 (watchdog)
  }
}
static void vdWait(){ while(__atomic_load_n(&vd.busy, __ATOMIC_ACQUIRE)) vTaskDelay(1); }
static bool vdStart(uint16_t* d0, uint16_t* d1){
  vd.busy = false; vd.dma[0] = d0; vd.dma[1] = d1;
  vd.fb = (uint8_t*)heap_caps_malloc((size_t)VF_W * VF_H, MALLOC_CAP_SPIRAM);
  if(!vd.fb) return false;
  if(xTaskCreatePinnedToCore(vdTask, "vidDraw", 4096, NULL, 1, &vd.task, 0) != pdPASS){ heap_caps_free(vd.fb); vd.fb = nullptr; return false; }
  return true;
}
static void vdSubmit(const uint8_t* fb, const uint16_t* pal){
  vdWait();   // frame sebelumnya belum selesai: tunggu, jangan buang
  display.clearClipRect();
  memcpy(vd.fb, fb, (size_t)VF_W * VF_H); memcpy(vd.pal, pal, sizeof vd.pal);
  __atomic_store_n(&vd.busy, true, __ATOMIC_RELEASE);
  xTaskNotifyGive(vd.task);
}
static void vdStop(){
  if(!vd.task) return;
  vdWait(); vTaskDelete(vd.task); vd.task = nullptr;
  heap_caps_free(vd.fb); vd.fb = nullptr;
}
''')

# 2) nyalakan bila file penanda ada (dibaca sebelum link dipakai video, sama seperti pipe)
sub('  if(lfxSD.exists("/.update/pipe")){\n', '  const bool dualFlag = lfxSD.exists("/.update/dual");   // VID_DUAL_V1\n  if(lfxSD.exists("/.update/pipe")){\n')
sub("    while(!doomStopRequested){\n      const uint16_t btn = doomLfxButtons();\n",
    "    const bool dualOn = vidCap && dualFlag && vdStart(dmab[0], dmab[1]);   // VID_DUAL_V1\n"
    "    while(!doomStopRequested){\n      const uint16_t btn = doomLfxButtons();\n")

# 3) tunggu sebelum core 1 menggambar sendiri
sub("vidResize = false; vidBig = vidCap && vidBigPref; hudOn = false;",
    "vdWait(); vidResize = false; vidBig = vidCap && vidBigPref; hudOn = false;")
sub("        if(redraw || (!want && hudOn)){\n", "        if(redraw || (!want && hudOn)){\n          vdWait();   // VID_DUAL_V1\n")
sub("        toastOn = armed;\n", "        toastOn = armed;\n        vdWait();   // VID_DUAL_V1\n")

# 4) jalur gambar
a = "      if(hudOn) display.setClipRect(VID_SL_W, VID_TOP_H,"
b = "      DLP_T(tq = micros();)\n      display.waitDMA();\n      DLP_T(const uint32_t tw = micros(); dlp.dma += tw - tq;)\n"
i = s.find(a); j = s.find(b, i)
if i < 0 or j < 0:
    sys.exit("gagal: blok gambar tidak cocok (tidak ada yang diubah)")
clip = s[i:j]
s = s[:i] + ("      const bool vdUse = dualOn && emuSys == 3 && vidBig && !hudOn;   // VID_DUAL_V1\n"
             "      if(!vdUse){\n      vdWait();\n" + clip + "      }\n") + s[j:]
sub(b, "      DLP_T(tq = micros();)\n      if(!vdUse) display.waitDMA();\n      DLP_T(const uint32_t tw = micros(); dlp.dma += tw - tq;)\n")
sub("      if(mcFull()){ mcBlit(fb, palx, y, n, dmab, c); }\n",
    "      if(vdUse){ if(last) vdSubmit(fb, palx); }   // VID_DUAL_V1\n      else if(mcFull()){ mcBlit(fb, palx, y, n, dmab, c); }\n")
sub("frames = 0; tFps = now; display.waitDMA(); doomDrawOverlay();",
    "frames = 0; tFps = now; vdWait(); display.waitDMA(); doomDrawOverlay();")

# 5) berhenti sebelum layar dilepas dan buffer DMA dibebaskan
sub("    if(pipeOn && lfxArmed) lfxReap(150);", "    vdStop();   // VID_DUAL_V1\n    if(pipeOn && lfxArmed) lfxReap(150);")

open(P, "w", encoding="utf-8").write(s)
print("OK:", P)
