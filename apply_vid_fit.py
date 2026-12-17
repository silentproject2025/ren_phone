#!/usr/bin/env python3
# VID_FIT_V1: video di layar >= 480x320 (Accretion v3 / Luckfox): (1) hitung dan kirim ke layar bergantian-tumpang-tindih
# (tidak lagi menunggu DMA sebelum menghitung potongan berikutnya), (2) tombol ke-6 di HUD: "1:1" <-> "Besar" (diingat).
# Jalankan dari root repo ren_phone:  python3 apply_vid_fit.py
# Semua edit diperiksa dulu; kalau ada yang tidak cocok, tidak ada file yang diubah.
import sys, os

F = "firmware/phone/doom_renphone.ino"
C = "CHANGELOG.md"
for p in (F, C):
    if not os.path.isfile(p):
        sys.exit("Jalankan dari root repo ren_phone (file tidak ada: %s)." % p)

s = open(F, encoding="utf-8", newline="").read()
if "VID_FIT_V1" in s:
    sys.exit("Patch sudah terpasang.")
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")


def sub(old, new):
    global s
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor ketemu %dx: %r\nTidak ada file yang diubah." % (n, old[:70]))
    s = s.replace(old, new)


# 1. variabel global
sub("#define VID_HUD_H 44\n",
    "#define VID_HUD_H 44\nstatic volatile bool vidBigPref = true, vidResize = false;   // VID_FIT_V1: true = diperbesar 1,5x, false = 1:1\n")

# 2. sentuhan: tombol ke-6 hanya di layar besar
sub("  const int i = x * 5 / display.width();\n  if(i == 0){ void navBack(); navBack(); return; }\n",
    "  const int nb = (display.width() >= 480 && display.height() >= 320) ? 6 : 5;   // VID_FIT_V1\n"
    "  const int i = x * nb / display.width();\n"
    "  if(i == 0){ void navBack(); navBack(); return; }\n"
    "  if(i == 5){ vidBigPref = !vidBigPref; vidResize = true; return; }   // VID_FIT_V1: besar <-> 1:1\n")

# 3. vidBig jadi bisa berubah
sub("    const bool vidBig = emuSys == 3 && display.width() >= 480 && display.height() >= 320;   // VID_HUD_V1\n",
    "    const bool vidCap = emuSys == 3 && display.width() >= 480 && display.height() >= 320;   // VID_HUD_V1\n"
    "    if(vidCap){ Preferences pr; if(pr.begin(\"ui\", true)){ vidBigPref = pr.getInt(\"vidbig\", 1) != 0; pr.end(); } }   // VID_FIT_V1\n"
    "    bool vidBig = vidCap && vidBigPref;\n")

# 4. ganti ukuran di tengah putar + HUD 6 tombol
sub("    while(!doomStopRequested){\n      const uint16_t btn = doomLfxButtons();\n      if(emuSys == 3){\n",
    "    while(!doomStopRequested){\n      const uint16_t btn = doomLfxButtons();\n"
    "      if(vidResize){   // VID_FIT_V1: ganti ukuran tampilan video\n"
    "        vidResize = false; vidBig = vidCap && vidBigPref; hudOn = false;\n"
    "        { Preferences pr; if(pr.begin(\"ui\", false)){ pr.putInt(\"vidbig\", vidBigPref ? 1 : 0); pr.end(); } }\n"
    "        display.waitDMA(); display.fillScreen(TFT_BLACK); doomDrawOverlay();\n"
    "      }\n"
    "      if(emuSys == 3){\n")
sub("          const int w = display.width() / 5, hy = display.height() - VID_HUD_H;\n",
    "          const int nb = vidCap ? 6 : 5, w = display.width() / nb, hy = display.height() - VID_HUD_H;   // VID_FIT_V1\n")
sub('            const char* lb[5] = { "Keluar", "-10", hudPause ? "Play" : "Jeda", "+10", "Putar" };\n',
    '            const char* lb[6] = { "Keluar", "-10", hudPause ? "Play" : "Jeda", "+10", "Putar", vidBigPref ? "1:1" : "Besar" };\n')
sub("            for(int i = 0; i < 5; i++){\n              display.fillRoundRect(i * w + 4",
    "            for(int i = 0; i < nb; i++){\n              display.fillRoundRect(i * w + 4")

# 5. tumpang-tindih hitung & DMA (mode besar)
sub("      for(int i = 0; i < n * VF_W; i++) d[i] = palx[src[i]];\n      if(!vidBig){\n",
    "      if(!vidBig) for(int i = 0; i < n * VF_W; i++) d[i] = palx[src[i]];   // VID_FIT_V1: mode besar tidak memakai hasil ini\n      if(!vidBig){\n")
sub("          display.waitDMA();\n          uint16_t* o = dmab[c];\n",
    "          uint16_t* o = dmab[c];   // VID_FIT_V1: tanpa waitDMA di sini; buffer ini bukan yang sedang dikirim, jadi menghitung berjalan sambil DMA potongan sebelumnya\n")
sub("          display.pushImageDMA(ox, dy, 480, h, (const lgfx::swap565_t*)dmab[c]);\n",
    "          display.waitDMA();   // VID_FIT_V1: hanya satu transfer berjalan\n          display.pushImageDMA(ox, dy, 480, h, (const lgfx::swap565_t*)dmab[c]);\n")

# 6. changelog
c = open(C, encoding="utf-8", newline="").read()
cn = "\r\n" if "\r\n" in c else "\n"
c = c.replace("\r\n", "\n")
anchor = "## Unreleased\n\n"
if "VID_FIT_V1" not in c and c.count(anchor) == 1:
    c = c.replace(anchor, anchor + "- Changed: video on screens of 480x320 or larger (Luckfox player) draws faster and can be shown 1:1 (VID_FIT_V1). While one 6-row strip is sent to the display by DMA, the next strip is already being scaled (the CPU no longer waits for the DMA first), and the unused palette copy in the scaled mode is skipped. New sixth button in the video controls, *1:1* / *Besar*: *1:1* draws the 320x200 frame unscaled (about 4.5 times less data per frame), *Besar* is the 1.5x view as before. The choice is kept (NVS `ui` / `vidbig`). Before this the phone showed only about 10 frames per second even when the Luckfox sent 16. Not yet compiled or tested on a device. Script: `apply_vid_fit.py`\n", 1)
    open(C, "w", encoding="utf-8", newline="").write(c.replace("\n", cn))

open(F, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
print("OK: VID_FIT_V1 terpasang. Bangun dan flash firmware HP.")
