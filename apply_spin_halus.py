#!/usr/bin/env python3
"""SPIN_HALUS_V1: loading boot tidak tersendat, komet update tetap muter saat menunggu server."""
import pathlib, re, sys
P = pathlib.Path("firmware/phone/phone.ino"); O = pathlib.Path("firmware/phone/ota_check_renphone.ino")
t = {p: p.read_text(encoding="utf-8", errors="surrogateescape") for p in (P, O)}
if "SPIN_HALUS_V1" in t[P]: sys.exit("Patch sudah terpasang.")
def sub(p, a, b):
    if t[p].count(a) != 1: sys.exit(f"GAGAL anchor ({t[p].count(a)}x): {a[:60]!r}. Tidak ada file diubah.")
    t[p] = t[p].replace(a, b)

# boot: ping Luckfox (memblokir) dipindah ke task, animasi jalan sendiri
sub(P, "static void bootWaitLuckfox(){\n", """static volatile bool blpOk = false, blpStop = false, blpDone = false;   // SPIN_HALUS_V1
static void bootPingTask(void*){
  while(!blpStop && !blpOk){
    if(lfxSD.ping()) blpOk = true;
    for(int i = 0; i < 10 && !blpStop && !blpOk; i++) vTaskDelay(pdMS_TO_TICKS(50));
  }
  blpDone = true; vTaskDelete(NULL);
}
static void bootWaitLuckfox(){
""")
sub(P, "  unsigned long lastPing=t0, okAt=0; bool ok=false;\n", """  unsigned long okAt=0; bool ok=false;
  blpOk = false; blpStop = false; blpDone = false;
  if(xTaskCreatePinnedToCore(bootPingTask, "bootping", 6144, NULL, 1, NULL, 0) != pdPASS) blpDone = true;
""")
s = t[P]; i = s.find("      if(now-lastPing>=500UL){"); e = "      if(!ok && now-t0>=BOOT_LFX_WAIT_MS)"; j = s.find(e, i)
if i < 0 or j < 0: sys.exit("GAGAL blok ping. Tidak ada file diubah.")
t[P] = s[:i] + '      if(blpOk){ sdReady=true; ok=true; okAt=now; Serial.printf("[boot] Luckfox siap setelah %lu ms\\n",now-t0); }\n' + s[j:]
sub(P, "fo=1.0f-(float)(now-okAt)/200.0f", "fo=1.0f-(float)(now-okAt)/350.0f")
sub(P, "  canvas.fillRect(cx-BL_EXT,lcy-BL_EXT,2*BL_EXT+1,2*BL_EXT+1,0x0000);\n  push();\n}",
"""  blpStop = true;
  while(!blpDone) delay(5);   // jangan lanjut selagi task masih memakai link
  canvas.fillRect(cx-BL_EXT,lcy-BL_EXT,2*BL_EXT+1,2*BL_EXT+1,0x0000);
  push();
}""")

# update: komet digambar task selama panggilan jaringan yang memblokir
sub(P, "static void updCenter(const char* s, int y, uint16_t col){", """struct UpdSpin {   // SPIN_HALUS_V1: hanya boleh membungkus kode yang TIDAK menggambar ke layar
  volatile bool run = true, done = false;
  static void task(void* a){
    UpdSpin* s = (UpdSpin*)a;
    while(s->run){ updRingDraw(-1); vTaskDelay(pdMS_TO_TICKS(50)); }
    s->done = true; vTaskDelete(NULL);
  }
  UpdSpin(){ if(xTaskCreatePinnedToCore(task, "updspin", 6144, this, 1, NULL, 0) != pdPASS) done = true; }
  ~UpdSpin(){ run = false; while(!done) delay(2); }
};
static void updCenter(const char* s, int y, uint16_t col){""")

# bungkus panggilan pertama yang memblokir sesudah setiap layar tunggu
n = 0
for p in (P, O):
    out, pos = t[p], 0
    for title in ("Menghubungi server...", "Reading changelog...", "Memeriksa rilis GitHub...", "Memeriksa channel...", "Cek update Luckfox..."):
        k = out.find(title)
        if k < 0 or "updDrawBusy(" not in out[out.rfind("\n", 0, k):k]: continue
        m = re.compile(r"^([ \t]*)(?:(int) )?(\w+)\s*=\s*((?:http\.GET|otaHttpGetSmall)\(.*?\));", re.M).search(out, k)
        if m and m.start() - k < 2500:
            ind, typ, var, call = m.groups()
            decl = f"{typ} {var}; " if typ else ""
            out = out[:m.start()] + f"{ind}{decl}{{ UpdSpin sp; {var} = {call}; }}" + out[m.end():]; n += 1
        else:
            m = re.compile(r"^([ \t]*)if \((otaHttpGetSmall\(.*?\)) != HTTP_CODE_OK\)", re.M).search(out, k)
            if m and m.start() - k < 600:
                ind, call = m.groups()
                out = out[:m.start()] + f"{ind}int hc; {{ UpdSpin sp; hc = {call}; }}\n{ind}if (hc != HTTP_CODE_OK)" + out[m.end():]; n += 1
    t[p] = out
for p in (P, O): p.write_text(t[p], encoding="utf-8", errors="surrogateescape")
print(f"OK: boot diperhalus, {n} layar tunggu diberi animasi.")
