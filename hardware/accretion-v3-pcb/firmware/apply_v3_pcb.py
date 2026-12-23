#!/usr/bin/env python3
"""Patch firmware untuk PCB Accretion v3 rev A. Jalankan dari root repo ren_phone: python3 apply_v3_pcb.py
Tombol: PWR=GPIO1, VOL+=GPIO43, VOL-=GPIO44. Luckfox power=GPIO3. Charger BQ25892 (I2C 0x6B) di bus sensor."""
import sys, pathlib
F = pathlib.Path("firmware/phone")
NEW = r'''// accretion_pcb_renphone.ino -- V3PCB_V1 (PCB Accretion v3 rev A)
#if defined(RP_V3_PCB)
#include <Wire.h>
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "driver/usb_serial_jtag.h"
#include "esp_sleep.h"
#define V3_PWR   1
#define V3_VOLP  43
#define V3_VOLM  44
#define V3_LFXEN 3
#define V3_BQ    0x6B
#ifndef RP_CHG_MA
#define RP_CHG_MA 2048          // arus cas; baterai kecil -> turunkan (<= 1C)
#endif

static int bqRead(uint8_t r){ Wire1.beginTransmission(V3_BQ); Wire1.write(r);
  if(Wire1.endTransmission(false)!=0) return -1;
  if(Wire1.requestFrom(V3_BQ,1)!=1) return -1; return Wire1.read(); }
static void bqWrite(uint8_t r,uint8_t v){ Wire1.beginTransmission(V3_BQ); Wire1.write(r); Wire1.write(v); Wire1.endTransmission(); }
static void v3SleepNow(){
  rtc_gpio_pullup_en((gpio_num_t)V3_PWR); rtc_gpio_pulldown_dis((gpio_num_t)V3_PWR);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)V3_PWR,0);
  esp_deep_sleep_start();
}

void v3PcbBoot(){
  pinMode(V3_PWR,INPUT_PULLUP);
  // bangun dari deep sleep: tombol harus DITAHAN 1,5 dtk, seperti HP
  if(esp_sleep_get_wakeup_cause()==ESP_SLEEP_WAKEUP_EXT0){
    uint32_t t0=millis();
    while(millis()-t0<1500){ if(digitalRead(V3_PWR)==HIGH) v3SleepNow(); delay(20); }
  }
  gpio_hold_dis((gpio_num_t)V3_LFXEN);
  pinMode(V3_LFXEN,OUTPUT); digitalWrite(V3_LFXEN,HIGH);      // Luckfox ON
  pinMode(V3_VOLP,INPUT_PULLUP); pinMode(V3_VOLM,INPUT_PULLUP);
  Wire1.begin(rpPinV[DP_SENS_SDA], rpPinV[DP_SENS_SCL]);
  int r;
  if((r=bqRead(0x07))>=0) bqWrite(0x07, r & ~0x30);            // watchdog off (setting tidak balik sendiri)
  if((r=bqRead(0x09))>=0) bqWrite(0x09, r & ~0x20);            // baterai tersambung lagi
  if((r=bqRead(0x04))>=0) bqWrite(0x04, (r & 0x80) | ((RP_CHG_MA/64)&0x7F));
}

// dipanggil dari powerShutdownNow() SESUDAH Luckfox diminta halt
void v3PcbPowerOff(){
#if RP_LFX_LINK
  const int link[] = { RP_LFX_PIN_CLK, RP_LFX_PIN_MOSI, RP_LFX_PIN_MISO, RP_LFX_PIN_CS, RP_LFX_PIN_HS };
  for(int p: link) if(p>=0) pinMode(p,INPUT);                  // jangan memberi daya balik ke Luckfox
#endif
  digitalWrite(V3_LFXEN,LOW); gpio_hold_en((gpio_num_t)V3_LFXEN);
  while(digitalRead(V3_PWR)==LOW) delay(20);
  int st=bqRead(0x11), r=bqRead(0x09);
  // tanpa USB: ship mode (baterai diputus ~10 dtk lagi). Ada USB: cukup deep sleep supaya tetap mengisi.
  if(st>=0 && !(st&0x80) && r>=0) bqWrite(0x09, r | 0x28);
}

void v3PcbLoop(){
  static uint32_t tDown=0, tVol=0, tUsb=0; static bool longDone=false; static int lastIin=-1;
  uint32_t now=millis();
  bool p=digitalRead(V3_PWR)==LOW;
  if(p){
    if(!tDown){ tDown=now; longDone=false; }
    else if(!longDone && now-tDown>1200){ longDone=true; vibTap(); powerMenuShow(); needRedraw=true; }
  }else if(tDown){
    if(!longDone && now-tDown>40){ locked=true; lockScreenReset(); needRedraw=true; }   // tekan pendek = kunci
    tDown=0;
  }
  int d = digitalRead(V3_VOLP)==LOW ? 8 : digitalRead(V3_VOLM)==LOW ? -8 : 0;
  if(d && now-tVol>220){ tVol=now; ccVolSync(); ccVolSet(constrain(ccVolGet()+d,0,127)); ccVolCommit(); vibTap(); needRedraw=true; }
  // tersambung ke PC -> batasi 500 mA; adaptor -> 3 A
  if(now-tUsb>2000){ tUsb=now;
    int iin = usb_serial_jtag_is_connected() ? 0x48 : 0x7A;
    if(iin!=lastIin){ bqWrite(0x00,iin); lastIin=iin; } else if(bqRead(0x00)>=0 && bqRead(0x00)!=iin) bqWrite(0x00,iin);
  }
}
#endif
'''
def sub(fn, old, new):
    p = F/fn; s = p.read_text()
    if new in s: return
    if s.count(old) != 1: sys.exit("GAGAL: pola tidak cocok di %s: %r (ketemu %d). Tidak ada yang ditulis." % (fn, old, s.count(old)))
    edits[fn] = None; p_new[fn] = p_new.get(fn, s).replace(old, new)
edits, p_new = {}, {}
def sub(fn, old, new):
    s = p_new.get(fn) or (F/fn).read_text()
    if new in s: return
    if s.count(old) != 1: sys.exit("GAGAL: pola tidak cocok di %s: %r (ketemu %d). Tidak ada yang ditulis." % (fn, old, s.count(old)))
    p_new[fn] = s.replace(old, new)
sub("display_conf.h", '  #define RP_DISP_ID          "accretion3"\n',
    '  #define RP_DISP_ID          "accretion3"\n  #define RP_V3_PCB           1          // V3PCB_V1\n  void v3PcbBoot(); void v3PcbLoop(); void v3PcbPowerOff();\n  #ifndef RP_IMU_DEFAULT\n  #define RP_IMU_DEFAULT      1          // LSM6DS3 di PCB\n  #endif\n')
sub("power_renphone.ino", "#define PWR_WAKE_GPIO   GPIO_NUM_0",
    "#if defined(RP_V3_PCB)\n#define PWR_WAKE_GPIO   GPIO_NUM_1\n#else\n#define PWR_WAKE_GPIO   GPIO_NUM_0\n#endif\n//")
sub("power_renphone.ino", "  WiFi.disconnect(true, false);\n  WiFi.mode(WIFI_OFF);\n",
    "  WiFi.disconnect(true, false);\n  WiFi.mode(WIFI_OFF);\n#if defined(RP_V3_PCB)\n  v3PcbPowerOff();\n#endif\n")
sub("phone.ino", "  devpinsBoot();\n  SdPrefs::migrate();",
    "  devpinsBoot();\n#if defined(RP_V3_PCB)\n  v3PcbBoot();\n#endif\n  SdPrefs::migrate();")
sub("phone.ino", "void loop(){\n", "void loop(){\n#if defined(RP_V3_PCB)\n  v3PcbLoop();\n#endif\n")
wf = pathlib.Path(".github/workflows/build-firmware.yml")
if wf.exists():
    w = wf.read_text()
    if "accretion_pcb_renphone.ino" not in w:
        import re
        w = re.sub(r"(?m)^([ \t]*)cp firmware/phone/power_renphone\.ino build_sketch/.*$", lambda m: m.group(0)+"\n"+m.group(1)+"cp firmware/phone/accretion_pcb_renphone.ino build_sketch/", w)
        wf.write_text(w)
for fn, s in p_new.items(): (F/fn).write_text(s)
(F/"accretion_pcb_renphone.ino").write_text(NEW)
print("OK")
