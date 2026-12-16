#!/usr/bin/env python3
"""BOOT_LOADER_V1 (Accretion v3): loading "3 komet serempak" (anti-alias) di bawah logo accretion saat boot.
Dipakai selama Luckfox belum menjawab (boot Luckfox lebih lama dari ESP32-S3). Kalau Luckfox sudah siap, tidak ada loader dan
boot tidak diperlambat. Sentuh layar = lewati; batas tunggu BOOT_LFX_WAIT_MS (bawaan 20000).
Memasang firmware/phone/boot_loader_core.h dan mengubah firmware/phone/phone.ino + CHANGELOG-accretion-v3.md.
Jalankan dari root repo:  python apply_boot_loader.py"""
import sys, pathlib

P = pathlib.Path("firmware/phone")
INO, HDR, CL = P / "phone.ino", P / "boot_loader_core.h", pathlib.Path("CHANGELOG-accretion-v3.md")
src = INO.read_text(encoding="utf-8", errors="surrogateescape")
if "BOOT_LOADER_V1" in src:
    sys.exit("Patch sudah terpasang.")

def sub(old, new):
    global src
    n = src.count(old)
    if n != 1:
        sys.exit(f"GAGAL: anchor ketemu {n}x: {old[:70]!r}\nTidak ada file yang diubah.")
    src = src.replace(old, new)

CORE = r'''// boot_loader_core.h -- BOOT_LOADER_V1: loading boot "3 komet serempak" di bawah logo accretion (tanpa Arduino, bisa dites di PC).
// Tiga komet berputar di satu lingkaran, fase SAMA, panjang ekor SAMA (kepala bulat oranye, ekor meruncing lalu memudar ke pucat).
// Panjang ekor, jari-jari dan kecepatan "bernapas" serempak. Anti-alias: tiap piksel = cakupan (coverage) dari jarak bertanda
// ke bentuk komet (ramp 1 px), jadi tepi halus tanpa supersampling.
#pragma once
#include <stdint.h>
#include <math.h>

#define BL_PI     3.14159265f
#define BL_PERIOD (2.0f * BL_PI / 3.0f)      // 3 komet -> 120 derajat per komet
#define BL_EXT    24                         // kotak gambar: pusat +- BL_EXT piksel (R maks + hw + tepi AA < 24)

struct BlParams { float R, hw, L, head; };   // jari-jari (px), setengah tebal kepala (px), panjang ekor (rad), sudut kepala (rad)

static inline float blSmooth(float x) { return x <= 0.0f ? 0.0f : (x >= 1.0f ? 1.0f : x * x * (3.0f - 2.0f * x)); }

// t = detik sejak loader mulai. Satu napas = 1,6 dtk: ekor memanjang 40 -> 88 derajat, lingkaran sedikit membesar, putaran melambat-cepat.
static inline void blParams(float t, BlParams& p) {
  const float ph = 2.0f * BL_PI * t / 1.6f;
  const float br = 0.5f - 0.5f * cosf(ph);                            // 0..1
  p.R    = 12.6f + 2.4f * br;
  p.hw   = 3.4f;
  p.L    = (40.0f + 48.0f * br) * BL_PI / 180.0f;
  p.head = 2.0f * BL_PI * 0.87f * t + 0.55f * sinf(ph);               // searah jarum jam di layar (y ke bawah)
}

// dx,dy = posisi piksel relatif pusat. Hasil: alpha 0..1 (sudah termasuk AA). *mix: 0 = oranye kepala, 1 = pucat ujung ekor.
static inline float blPixel(float dx, float dy, const BlParams& p, float* mix) {
  *mix = 0.0f;
  const float r = sqrtf(dx * dx + dy * dy), rd = r - p.R, lim = p.hw + 1.5f;
  if (rd > lim || rd < -lim) return 0.0f;
  float d = p.head - atan2f(dy, dx);                                  // sudut di belakang kepala terdekat
  d = fmodf(d, BL_PERIOD); if (d < 0.0f) d += BL_PERIOD;
  float a = 0.0f, m = 0.0f;
  if (d <= p.L) {                                                     // badan + ekor (meruncing)
    const float s = 1.0f - d / p.L, w = p.hw * s * sqrtf(sqrtf(s));  // lebar ~ s^1.25... kepala penuh, ujung nol
    float cov = 0.5f - (fabsf(rd) - w); cov = cov < 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
    const float u = d / p.L;
    a = cov * (1.0f - 0.80f * u * sqrtf(u));
    m = blSmooth(u * 1.25f);
  }
  const float ah = (BL_PERIOD - d) * p.R;                             // jarak busur ke kepala komet berikutnya (tutup bulat di depan)
  if (ah < p.hw + 1.5f) {
    float cov = 0.5f - (sqrtf(rd * rd + ah * ah) - p.hw); cov = cov < 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
    if (cov > a) { a = cov; m = 0.0f; }
  }
  *mix = m;
  return a;
}
'''

WAIT = r'''#if RP_SD_REMOTE
// BOOT_LOADER_V1: Luckfox boot lebih lama dari ESP32-S3. Selama link belum menjawab, tampilkan loading 3 komet di bawah logo.
// Sudah siap (mis. restart dari menu Daya) -> langsung kembali, tanpa loader. Sentuh layar = lewati (lfxTick() menyambung belakangan).
#include "boot_loader_core.h"
#ifndef BOOT_LFX_WAIT_MS
#define BOOT_LFX_WAIT_MS 20000UL
#endif
static void bootLoaderDraw(LGFX_Sprite& g,int cx,int cy,float t,float fade){
  BlParams p; blParams(t,p);
  const uint16_t c0=bootRGB(250,62,4), c1=bootRGB(255,205,185);
  g.fillRect(cx-BL_EXT,cy-BL_EXT,2*BL_EXT+1,2*BL_EXT+1,0x0000);
  for(int y=-BL_EXT;y<=BL_EXT;y++) for(int x=-BL_EXT;x<=BL_EXT;x++){
    float m; float a=blPixel((float)x,(float)y,p,&m)*fade;
    if(a<=0.01f) continue;
    g.drawPixel(cx+x,cy+y,lerpColor565(0x0000,lerpColor565(c0,c1,m),a));
  }
}
static void bootWaitLuckfox(){
  if(sdReady || bootSkipReq) return;
  const int w=canvas.width(), h=canvas.height(), cx=w/2, my=h/2-16-2;
  const BootLogo* L=bootLogoPick(w);
  const int lcy=my+L->h/2+BL_EXT+12;             // di bawah wordmark
  canvas.fillSprite(0x0000);
  bootDrawLogoFinal(canvas,cx,my,w,1.0f);        // logo digambar sekali; tiap frame hanya kotak loader yang diganti
  push();
  const unsigned long t0=millis();
  unsigned long lastPing=t0, okAt=0; bool ok=false;
  for(;;){
    unsigned long now=millis();
    if(!ok){
      if(now-lastPing>=500UL){ lastPing=now; if(lfxSD.ping()){ sdReady=true; ok=true; okAt=now; Serial.printf("[boot] Luckfox siap setelah %lu ms\n",now-t0); } }
      if(!ok && now-t0>=BOOT_LFX_WAIT_MS){ Serial.println("[boot] Luckfox belum menjawab, lanjut tanpa menunggu"); break; }
      if(!ok && bootSkipPoll()) break;
    }
    float fade=(float)(now-t0)/250.0f; if(fade>1.0f) fade=1.0f;
    if(ok){ float fo=1.0f-(float)(now-okAt)/200.0f; if(fo<=0.0f) break; if(fo<fade) fade=fo; }
    bootLoaderDraw(canvas,cx,lcy,(float)(now-t0)/1000.0f,fade);
    push();
    delay(1); yield();
  }
  canvas.fillRect(cx-BL_EXT,lcy-BL_EXT,2*BL_EXT+1,2*BL_EXT+1,0x0000);
  push();
}
#endif

void runBootSequence(){'''

sub("void runBootSequence(){", WAIT)
sub('  rpHL("setelah_initSD");\n',
    '  rpHL("setelah_initSD");\n#if RP_SD_REMOTE\n  bootWaitLuckfox();   // BOOT_LOADER_V1\n#endif\n')

if CL.exists():
    c = CL.read_text(encoding="utf-8")
    key = "## Unreleased\n"
    if key in c:
        c = c.replace(key, key + "- New: boot loading animation (BOOT_LOADER_V1, `boot_loader_core.h`). While the Luckfox is still booting, three comets with the same tail length turn together under the accretion logo, anti-aliased, with tails and radius breathing in sync. If the Luckfox already answers (for example a restart from the power menu) there is no loader and boot is not slower. Touch skips it; the wait ends after `BOOT_LFX_WAIT_MS` (default 20000). Not yet tested on a device. Script: `apply_boot_loader.py`\n", 1)
        CL.write_text(c, encoding="utf-8")

HDR.write_text(CORE, encoding="utf-8")
INO.write_text(src, encoding="utf-8", errors="surrogateescape")
print("OK: BOOT_LOADER_V1 terpasang (boot_loader_core.h, phone.ino, CHANGELOG-accretion-v3.md).")
