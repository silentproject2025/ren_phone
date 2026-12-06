#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_littlefs_patch.py  (marker LITTLEFS_V1)

Ganti sistem berkas flash internal dari FFat (FatFS) ke LittleFS.

Yang diubah:
  1. firmware/phone/partitions.csv : "ffat, data, fat"  ->  "spiffs, data, spiffs"
     (offset 0x710000 dan ukuran 0x8E0000 TETAP; LittleFS di arduino-esp32 mencari
      partisi bersubtipe spiffs berlabel "spiffs", itu bawaan LittleFS.begin()).
  2. Semua kode  FFat.xxx / #include <FFat.h>  ->  LittleFS.xxx / <LittleFS.h>
     (firmware/phone, third_party, stub tes, workflow, kamus i18n).
  3. Teks UI "FFat" -> "LittleFS"; label sempit ("Files [FFat]", "[FFat]") -> "LFS".
  4. Dokumen (README, docs) + entri CHANGELOG.

Nama variabel/penanda (ffatReady, nesUseFfat, SPK_FFAT_V1, value='ffat') SENGAJA tidak
diubah supaya diff kecil dan patch lama yang mencari penanda itu tetap cocok.

Jalankan dari akar repo:   python3 apply_littlefs_patch.py
Aman dijalankan berulang (idempoten).
"""
import glob
import os
import re
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
MARK = "LITTLEFS_V1"


def p(*a):
    return os.path.join(ROOT, *a)


def read(path):
    with open(path, "r", encoding="utf-8", newline="") as f:
        return f.read()


def write(path, s):
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(s)


if not os.path.isfile(p("firmware", "phone", "partitions.csv")):
    sys.exit("Jalankan dari akar repo (folder yang berisi firmware/phone/partitions.csv).")

changed = []

# ---------------------------------------------------------------- 1. partitions.csv
pc = p("firmware", "phone", "partitions.csv")
s = read(pc)
if MARK not in s:
    old = "ffat,     data, fat,     0x710000, 0x8E0000,"
    new = ("# " + MARK + ": LittleFS (bukan FatFS). Subtipe HARUS spiffs & label \"spiffs\" agar LittleFS.begin() menemukannya.\n"
           "spiffs,   data, spiffs,  0x710000, 0x8E0000,")
    if old not in s:
        sys.exit("partitions.csv: baris ffat tidak ditemukan (sudah diubah manual?).")
    write(pc, s.replace(old, new))
    changed.append("firmware/phone/partitions.csv")

# ---------------------------------------------------------------- 2+3. kode & teks UI
SPECIAL = [
    ('Files [FFat]', 'Files [LFS]'),        # judul File Explorer (sempit)
    ('"[FFat]"', '"[LFS]"'),                # lencana NES di pojok kanan atas (sempit)
]
GENERIC = re.compile(r"\bFFat\b")           # huruf besar-kecil persis; FFAT_V1 dll tidak kena
STUB = re.compile(r"\bFFatT\b")             # struct stub di tests/

code_files = []
for pat in [
    "firmware/phone/*.ino", "firmware/phone/*.h",
    "third_party/esp_doom_core/*.c", "third_party/esp_doom_core/*.cpp", "third_party/esp_doom_core/*.h",
    "third_party/nofrendo_core/*.c", "third_party/nofrendo_core/*.h",
    "tests/**/*.h", "tests/**/*.cpp",
    "tools/i18n_pairs.txt", "examples/native/theme/app.c",
    ".github/workflows/flasher-pages.yml", ".github/workflows/build-firmware.yml",
]:
    code_files += glob.glob(p(*pat.split("/")), recursive=True)

for path in sorted(set(code_files)):
    try:
        s = read(path)
    except UnicodeDecodeError:
        continue
    if "FFat" not in s:
        continue
    o = s
    for a, b in SPECIAL:
        s = s.replace(a, b)
    s = STUB.sub("LittleFST", s)
    s = GENERIC.sub("LittleFS", s)
    if s != o:
        write(path, s)
        changed.append(os.path.relpath(path, ROOT).replace(os.sep, "/"))

# ---------------------------------------------------------------- 4. dokumen
doc_files = [p("README.md")] + glob.glob(p("docs", "*.md")) + glob.glob(p("docs", "features", "*.md"))
for path in doc_files:
    if not os.path.isfile(path):
        continue
    s = read(path)
    o = s
    s = GENERIC.sub("LittleFS", s)
    s = s.replace("| Partition scheme | `app3M_fat9M_16MB` |",
                  "| Partition scheme | `app3M_fat9M_16MB` for the size layout; `firmware/phone/partitions.csv` overrides it and makes the 9 MB data partition LittleFS |")
    if "PartitionScheme=app3M_fat9M_16MB\n   ```" in s and "partitions.csv` in the sketch folder" not in s:
        s = s.replace("PartitionScheme=app3M_fat9M_16MB\n   ```",
                      "PartitionScheme=app3M_fat9M_16MB\n   ```\n\n   Copy `firmware/phone/partitions.csv` into the sketch folder: the `partitions.csv` in the sketch folder overrides the scheme and turns the data partition into LittleFS.", 1)
    if s != o:
        write(path, s)
        changed.append(os.path.relpath(path, ROOT).replace(os.sep, "/"))

cl = p("CHANGELOG.md")
if os.path.isfile(cl):
    s = read(cl)
    if MARK not in s:
        entry = ("- Changed: internal flash storage moved from FFat (FatFS) to LittleFS (" + MARK + "). "
                 "The data partition in `partitions.csv` is now `spiffs, data, spiffs` (same offset `0x710000`, same size `0x8E0000`), "
                 "`FFat.*` calls became `LittleFS.*` and UI texts say LittleFS (tight labels say *LFS*). "
                 "The partition table changes, so flash once over USB (OTA cannot change it). The old FFat contents (wallpaper, WAD, icon packs, "
                 "pin settings, crash log, AI memory) are not readable by LittleFS: the partition is formatted on first boot and those files must be uploaded again. "
                 "LittleFS is case-sensitive (FFat was not). Not yet built or tested on a device.\n")
        s = s.replace("## Unreleased\n", "## Unreleased\n" + entry, 1)
        write(cl, s)
        changed.append("CHANGELOG.md")

print("Selesai (%s). File diubah: %d" % (MARK, len(changed)))
for c in changed:
    print("  -", c)
if not changed:
    print("  (tidak ada perubahan: patch sudah terpasang)")
else:
    print("\nLangkah berikut: build, lalu flash lewat USB (partisi berubah, OTA tidak cukup).")
