#!/usr/bin/env python3
# apply_wake_stall.py -- pelengkap apply_i2s_guard.py (jalur non-ES8311, mis. Accretion v3).
# 1) micEnsureI2S() versi non-ES8311 selalu menandai mic "siap" walau micI2S.begin() GAGAL -> sekarang ikut hasil begin().
# 2) Wake task: kalau tidak ada sampel masuk >1,5 dtk padahal merasa memegang mic (channel mati diam-diam),
#    lepas lalu buka ulang sendiri, tanpa perlu toggle wake word.
# Pakai: python3 apply_wake_stall.py [path/ke/repo]
import sys, os
root = sys.argv[1] if len(sys.argv) > 1 else "."
def patch(rel, pairs, tag):
    p = os.path.join(root, "firmware", "phone", rel)
    s = open(p, encoding="utf-8").read()
    if tag in s:
        print(rel, ": sudah terpasang"); return
    for old, new in pairs:
        if s.count(old) != 1:
            print("GAGAL:", rel, "-> target tidak unik/tidak ada:", old.strip()[:70]); sys.exit(1)
        s = s.replace(old, new)
    open(p, "w", encoding="utf-8").write(s)
    print("OK:", rel)

patch("phone.ino", [
 ("  micI2S.begin(I2S_MODE_STD, (uint32_t)MIC_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);\n  micI2SReady=true;\n",
  "  micI2SReady = micI2S.begin(I2S_MODE_STD, (uint32_t)MIC_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);   // WW_STALL_V1: jangan tandai siap kalau begin() gagal\n"
  "  if(!micI2SReady) Serial.println(\"[audio] micI2S.begin GAGAL\");\n"),
], "WW_STALL_V1")

patch("wakeword_renphone.ino", [
 ("    if(got<sizeof(raw)){ vTaskDelay(pdMS_TO_TICKS(2)); continue; }\n",
  "    static uint32_t wkLastGood=0;   // WW_STALL_V1\n"
  "    if(got>=sizeof(raw)) wkLastGood=millis();\n"
  "    if(got<sizeof(raw)){\n"
  "      if(millis()-wkLastGood>1500){ micReleaseI2S(); wkHolding=false; wkLastGood=millis(); Serial.println(\"[wake] mic macet >1,5 dtk -> buka ulang\"); }   // WW_STALL_V1\n"
  "      vTaskDelay(pdMS_TO_TICKS(2)); continue;\n"
  "    }\n"),
], "WW_STALL_V1")
