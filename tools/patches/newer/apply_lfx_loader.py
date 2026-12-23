#!/usr/bin/env python3
# apply_lfx_loader.py (LFX_LOADER_V1): loading "Menjalankan di Luckfox..." (DOOM, GBA, NES, Minecraft) memakai loader boot
# (3 komet berputar, boot_loader_core.h), sama seperti loading video yang sudah ada (VID_HALUS_V1).
# Sebelumnya hanya video (emuSys == 3) yang pakai komet; yang lain tulisan besar + 8 titik berputar.
# Sekarang semua pakai komet; ikon play hanya untuk video; keterangan kecil di bawah cincin.
# Tidak ada berkas baru (hanya doom_renphone.ino + CHANGELOG-accretion-v3.md), jadi workflow build tidak perlu diubah.
#
# Jalankan dari root repo:  python3 apply_lfx_loader.py
import sys, os

MARK = "LFX_LOADER_V1"
INO = "firmware/phone/doom_renphone.ino"
CHLOG = "CHANGELOG-accretion-v3.md"

def rd(p): return open(p, encoding="utf-8").read()
def wr(p, s): open(p, "w", encoding="utf-8", newline="\n").write(s)

def once(s, old, new, path):
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL %s: potongan ditemukan %d kali (harus 1):\n%s" % (path, n, old[:200]))
    return s.replace(old, new)

for f in (INO, CHLOG):
    if not os.path.exists(f):
        sys.exit("berkas tidak ada: %s (jalankan dari root repo)" % f)

s = rd(INO)
if MARK in s:
    print("lewati (sudah dipatch):", INO)
else:
    # 1) ikon play hanya kalau diminta
    s = once(s, "static void vidLoaderDraw(LGFX_Sprite& g, float t){",
                "static void vidLoaderDraw(LGFX_Sprite& g, float t, bool play = true){   // LFX_LOADER_V1: play = false -> cincin komet saja", INO)
    s = once(s, "  g.fillTriangle(BL_EXT - 3, BL_EXT - 5, BL_EXT - 3, BL_EXT + 5, BL_EXT + 5, BL_EXT, lerpColor565(0x0000, 0xFFFF, fade));\n}",
                "  if(play) g.fillTriangle(BL_EXT - 3, BL_EXT - 5, BL_EXT - 3, BL_EXT + 5, BL_EXT + 5, BL_EXT, lerpColor565(0x0000, 0xFFFF, fade));\n}", INO)
    # 2) sprite komet untuk semua program Luckfox, bukan hanya video
    s = once(s, "    if(emuSys == 3){ vidSpr.setPsram(true); vidSpr.setColorDepth(16); vidSprOk = vidSpr.createSprite(2 * BL_EXT + 1, 2 * BL_EXT + 1) != nullptr; }",
                "    { vidSpr.setPsram(true); vidSpr.setColorDepth(16); vidSprOk = vidSpr.createSprite(2 * BL_EXT + 1, 2 * BL_EXT + 1) != nullptr; }   // LFX_LOADER_V1: semua program, bukan hanya video", INO)
    # 3) keterangan kecil di bawah cincin
    s = once(s,
        "      display.setTextSize(1);\n"
        "      display.setCursor((display.width() - 12 * 6) / 2, display.height() / 2 + BL_EXT + 14); display.print(\"Memuat video\");\n",
        "      display.setTextSize(1);\n"
        "      { const char* cap = emuSys == 3 ? \"Memuat video\" : \"Menjalankan di Luckfox\";   // LFX_LOADER_V1\n"
        "        display.setCursor((display.width() - display.textWidth(cap)) / 2, display.height() / 2 + BL_EXT + 14); display.print(cap); }\n",
        INO)
    # 4) pemanggil: ikon play hanya untuk video
    s = once(s, "vidLoaderDraw(vidSpr, (float)(ldAt - t0) / 1000.0f);",
                "vidLoaderDraw(vidSpr, (float)(ldAt - t0) / 1000.0f, emuSys == 3);   // LFX_LOADER_V1", INO)
    wr(INO, s)
    print("ok:", INO)

c = rd(CHLOG)
if MARK in c:
    print("lewati (sudah dipatch):", CHLOG)
else:
    entry = ("- Changed: the \"Menjalankan di Luckfox...\" loading screen (DOOM, GBA, NES, Minecraft) now uses the boot loader, three turning comets "
             "(LFX_LOADER_V1). Only video had it before (VID_HALUS_V1); the others showed large text and eight dots. The play icon in the "
             "middle stays for video only, and a small caption sits under the ring (\"Menjalankan di Luckfox\" or \"Memuat video\"). "
             "If the 49x49 sprite cannot be allocated, the old dots are used. Script: `apply_lfx_loader.py`\n")
    c = once(c, "## Unreleased\n", "## Unreleased\n" + entry, CHLOG)
    wr(CHLOG, c)
    print("ok:", CHLOG)

print("selesai. Cek: git diff --stat   (harus 2 berkas: doom_renphone.ino, CHANGELOG-accretion-v3.md)")
