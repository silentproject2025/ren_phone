#!/usr/bin/env python3
# UKUR_RAM_V1: cetak heap internal + sisa stack semua task ke serial. Hanya untuk pengukuran.
# Jalankan dari root repo ren_phone. Batalkan nanti dengan: git revert <commit ini>
import sys, re, os
P = "firmware/phone/phone.ino"
if not os.path.isfile(P): sys.exit("Jalankan dari folder ren_phone.")
t = open(P, encoding="utf-8").read()
if "UKUR_RAM_V1" in t: sys.exit("Sudah diterapkan.")
m = list(re.finditer(r"^void loop\s*\(\s*\)\s*\{[^\n]*\n", t, re.M))
if len(m) != 1: sys.exit(f"Batal: void loop() cocok {len(m)}x")
code = r'''// ---- UKUR_RAM_V1 (sementara) ----
#include <esp_memory_utils.h>
static void rpUkurRam() {
  static uint32_t lastS = 0, lastP = 0;
  const uint32_t now = millis();
  if (now - lastS < 1000) return;
  lastS = now;
#if configUSE_TRACE_FACILITY
  struct Rec { char name[configMAX_TASK_NAME_LEN]; uint32_t minFree; bool psram, alive; };
  static Rec rec[48] EXT_RAM_BSS_ATTR;
  static TaskStatus_t st[48] EXT_RAM_BSS_ATTR;
  static int n = 0;
  const UBaseType_t c = uxTaskGetSystemState(st, 48, nullptr);
  for (int i = 0; i < n; i++) rec[i].alive = false;
  for (UBaseType_t k = 0; k < c; k++) {
    int i = 0;
    while (i < n && strncmp(rec[i].name, st[k].pcTaskName, configMAX_TASK_NAME_LEN) != 0) i++;
    if (i == n) {
      if (n >= 48) continue;
      strlcpy(rec[n].name, st[k].pcTaskName, sizeof(rec[n].name));
      rec[n].minFree = 0xFFFFFFFFu; n++;
    }
    if (st[k].usStackHighWaterMark < rec[i].minFree) rec[i].minFree = st[k].usStackHighWaterMark;
    rec[i].psram = esp_ptr_external_ram(st[k].pxStackBase);
    rec[i].alive = true;
  }
#endif
  if (now - lastP < 15000) return;
  lastP = now;
  Serial.printf("[ukur] t=%lus int bebas=%u blok=%u terendah=%u dma=%u psram=%u\n", (unsigned long)(now / 1000),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
#if configUSE_TRACE_FACILITY
  if (!c) Serial.println("[ukur] task lebih dari 48, daftar tidak diperbarui");
  for (int i = 0; i < n; i++)
    Serial.printf("[ukur] task %-16s sisa_min=%u %s %s\n", rec[i].name, (unsigned)rec[i].minFree,
                  rec[i].psram ? "PSRAM" : "INTERNAL", rec[i].alive ? "hidup" : "selesai");
#else
  Serial.println("[ukur] trace facility mati: daftar task tidak tersedia");
#endif
}

'''
i, j = m[0].start(), m[0].end()
t = t[:i] + code + t[i:j] + "  rpUkurRam();   // UKUR_RAM_V1\n" + t[j:]
open(P, "w", encoding="utf-8").write(t)
print("OK: UKUR_RAM_V1 diterapkan.")
