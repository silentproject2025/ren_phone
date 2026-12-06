#!/usr/bin/env python3
"""
PSRAM_MISC_V1 -- pindahkan 3 array statis (zero-init, tanpa ISR/DMA) dari RAM internal ke PSRAM.
Jalankan di root repo:  python apply_psram_misc.py       (idempotent; berhenti kalau anchor tidak cocok persis)
  i18n.h   : i18nKey (2048 B) + i18nIdx (1024 B)  -> cache terjemahan RPTR, hanya dibaca/ditulis dari task biasa
  phone.ino: infZBuf (1920 B)                      -> z-buffer raycaster Inferno, hanya dari task game
Total hemat ~5 KB RAM internal statis.
"""
import sys, os
BASE = "firmware/phone/"
EDITS = [
  ("i18n.h",
   "static const char* i18nKey[I18N_CACHE_N];         // alamat literal",
   "static const char* i18nKey[I18N_CACHE_N] EXT_RAM_BSS_ATTR;   // alamat literal  PSRAM_MISC_V1"),
  ("i18n.h",
   "static int16_t     i18nIdx[I18N_CACHE_N];         // indeks pasangan kamus, -1 = tak ada terjemahan",
   "static int16_t     i18nIdx[I18N_CACHE_N] EXT_RAM_BSS_ATTR;   // indeks pasangan kamus, -1 = tak ada terjemahan  PSRAM_MISC_V1"),
  ("phone.ino",
   "float infZBuf[INF_MAX_COLS];",
   "float infZBuf[INF_MAX_COLS] EXT_RAM_BSS_ATTR; // PSRAM_MISC_V1"),
]
cache = {}
for f, old, new in EDITS:
    p = BASE + f
    if not os.path.exists(p): sys.exit(f"[GAGAL] {p} tidak ada. Jalankan dari root repo.")
    s = cache.get(f) or open(p, encoding="utf-8").read()
    if new in s: print(f"[skip ] {f}: sudah"); cache[f] = s; continue
    n = s.count(old)
    if n != 1: sys.exit(f"[GAGAL] {f}: anchor {n}x (harus 1x): {old[:60]}")
    cache[f] = s.replace(old, new); print(f"[ok   ] {f}: {old[:48]}...")
for f, s in cache.items():
    open(BASE + f, "w", encoding="utf-8").write(s)
print("selesai.")
