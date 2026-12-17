#!/usr/bin/env python3
# GAL_PROTO_FIX_V1: perbaiki error build Accretion v3 ("'GalDirP' does not name a type") di gallery_renphone.ino.
# Jalankan dari root repo ren_phone:  python3 apply_gal_proto_fix.py
# Edit diperiksa dulu di memori; kalau ada yang tidak cocok, tidak ada file yang diubah.
import sys
F = "firmware/phone/gallery_renphone.ino"
src = open(F, encoding="utf-8", newline="").read()
if "GAL_PROTO_FIX_V1" in src:
    sys.exit("Patch sudah terpasang.")
nl = "\r\n" if "\r\n" in src else "\n"
EDITS = [
    ("static GalDirP galOpendir(const char* p) {",
     "static inline GalDirP galOpendir(const char* p) {   // GAL_PROTO_FIX_V1: inline = arduino-cli tidak membuat prototipe"),
    ("static GalDirent* galReaddir(GalDirP g) {",
     "static inline GalDirent* galReaddir(GalDirP g) {"),
    ("static void galClosedir(GalDirP g) { if (g) { g->f.close(); delete g; } }",
     "static inline void galClosedir(GalDirP g) { if (g) { g->f.close(); delete g; } }"),
]
for old, new in EDITS:
    if src.count(old) != 1:
        sys.exit("Tidak cocok (ditemukan %d kali): %s" % (src.count(old), old))
for old, new in EDITS:
    src = src.replace(old, new)
open(F, "w", encoding="utf-8", newline="").write(src)
print("OK: 3 fungsi galOpendir/galReaddir/galClosedir dibuat inline di", F)
