#!/usr/bin/env python3
# apply_i2s_guard.py -- "i2s_channel_read(1412): The channel is not enabled" (wake word + overlay Hei Nyx).
# Penyebab: micEnsureI2S() bisa menolak membuka mic (speaker/TTS Live memegang I2S ES8311, atau begin() gagal),
# tapi pemanggil tetap menganggap mic hidup (wkHolding=true / vaWsMicOn=true) lalu readBytes() ke channel mati.
# Perbaikan: cek micI2SReady sebelum membaca; kalau mati -> coba buka lagi berkala (maks 5x/detik), tanpa baca buta.
# Pakai: python3 apply_i2s_guard.py [path/ke/repo]
import sys, os
root = sys.argv[1] if len(sys.argv) > 1 else "."
def patch(rel, pairs, tag):
    p = os.path.join(root, "firmware", "phone", rel)
    s = open(p, encoding="utf-8").read()
    if tag in s:
        print(rel, ": sudah terpasang"); return
    for old, new in pairs:
        if s.count(old) != 1:
            print("GAGAL:", rel, "-> target tidak unik/tidak ada:", old.strip()[:60]); sys.exit(1)
        s = s.replace(old, new)
    open(p, "w", encoding="utf-8").write(s)
    print("OK:", rel)

patch("wakeword_renphone.ino", [
 ("      micEnsureI2S(); wkHolding=true;\n",
  "      micEnsureI2S();\n"
  "      if(!micI2SReady){ vTaskDelay(pdMS_TO_TICKS(200)); continue; }   // WW_I2S_GUARD_V1: mic ditolak (speaker/TTS pegang I2S) -> jangan baca channel mati\n"
  "      wkHolding=true;\n"),
 ("    size_t got=0;\n    while(got<sizeof(raw)){\n      size_t r=micI2S.readBytes",
  "    if(!micI2SReady){ wkHolding=false; vTaskDelay(pdMS_TO_TICKS(30)); continue; }   // WW_I2S_GUARD_V1: mic dilepas pemakai lain\n"
  "    size_t got=0;\n    while(got<sizeof(raw)){\n      size_t r=micI2S.readBytes"),
], "WW_I2S_GUARD_V1")

patch("voiceai_renphone.ino", [
 ("  micRecording = true;\n  micEnsureI2S();\n  vaAccN = 0; vaWsMicOn = true;",
  "  micRecording = true;\n  micEnsureI2S();\n"
  "  if (!micI2SReady) Serial.println(\"[WakeOv] mic I2S TIDAK hidup saat mulai mendengar (speaker/TTS masih memegang?)\");   // WW_I2S_GUARD_V1\n"
  "  vaAccN = 0; vaWsMicOn = true;"),
 ("  int32_t raw[512];\n  size_t got = micI2S.readBytes((char*)raw, sizeof(raw));\n  int frames = (int)(got / (2 * sizeof(int32_t)));",
  "  int32_t raw[512];\n"
  "  if (!micI2SReady) {                                   // WW_I2S_GUARD_V1: coba buka lagi tiap ±200 ms, jangan baca channel mati\n"
  "    static uint32_t lastTry = 0;\n"
  "    if (millis() - lastTry > 200) { lastTry = millis(); micEnsureI2S(); }\n"
  "    if (!micI2SReady) { vTaskDelay(pdMS_TO_TICKS(20)); return 0; }\n"
  "  }\n"
  "  size_t got = micI2S.readBytes((char*)raw, sizeof(raw));\n  int frames = (int)(got / (2 * sizeof(int32_t)));"),
], "WW_I2S_GUARD_V1")
