#!/usr/bin/env python3
"""RAM_PSRAM2: pindahkan sisa buffer .bss yang aman ke PSRAM. Jalankan dari akar repo."""
import pathlib, sys

A = "EXT_RAM_BSS_ATTR "
EDITS = [  # (file, teks lama, teks baru)
    ("musicbt_renphone.ino", "static int16_t tmp[512];", "static " + A + "int16_t tmp[512];"),
    ("agame.h", "static uint8_t rockTx[1024];", "static " + A + "uint8_t rockTx[1024];"),
    ("pdf_renphone.ino", "static struct { String path[PDFL_MAX];", "static " + A + "struct { String path[PDFL_MAX];"),
    ("mc_touch.h", "static uint16_t sgPal[256];", "static " + A + "uint16_t sgPal[256];"),
    ("backup_crypto.h", "static uint8_t sb[256]; static bool ok = false;", "static " + A + "uint8_t sb[256]; static bool ok = false;"),
    ("phone.ino", "static LGFX_Sprite settCache;", "static " + A + "LGFX_Sprite settCache;"),
    ("phone.ino", "static LGFX_Sprite updRing(&display);", "static " + A + "LGFX_Sprite updRing(&display);"),
    ("phone.ino", "static LGFX_Sprite sp(&display);", "static " + A + "LGFX_Sprite sp(&display);"),
]
# backup_crypto.h juga dikompilasi di PC (tests/backup), jadi butuh makro kosong
GUARD = """#ifdef ARDUINO
#include <esp_attr.h>
#endif
#ifndef EXT_RAM_BSS_ATTR
#define EXT_RAM_BSS_ATTR
#endif
"""

root = pathlib.Path("firmware/phone")
files, errors = {}, []
for name, old, new in EDITS:
    s = files.get(name) or (root / name).read_text(encoding="utf-8")
    if new not in s:
        if s.count(old) != 1:
            errors.append(f"{name}: '{old}' ketemu {s.count(old)}x")
        else:
            s = s.replace(old, new)
    files[name] = s
if errors:
    sys.exit("Batal, tidak ada file yang diubah:\n" + "\n".join(errors))

s = files["backup_crypto.h"]
if "#define EXT_RAM_BSS_ATTR" not in s:
    i = s.index("#include")
    files["backup_crypto.h"] = s[:i] + GUARD + s[i:]

for name, s in files.items():
    (root / name).write_text(s, encoding="utf-8")
    print("OK", name)
