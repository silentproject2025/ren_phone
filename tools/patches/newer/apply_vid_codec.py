#!/usr/bin/env python3
# VID_CODEC_V1: ffmpeg Luckfox bisa membaca AVI dan decode MJPEG, MPEG-4 (Xvid/DivX), HEVC, selain H.264.
# Jalankan dari root repo ren_phone:  python3 apply_vid_codec.py
import os, re, sys

F = ".github/workflows/release-luckfox.yml"
if not os.path.isfile(F):
    sys.exit("Jalankan dari root repo ren_phone.")
s = open(F, encoding="utf-8", newline="").read()
new = {"demuxer": "mov,matroska,avi", "parser": "h264,hevc,mjpeg,mpeg4video", "decoder": "h264,hevc,mjpeg,mpeg4"}
for k, v in new.items():
    s, n = re.subn(r"--enable-%s=\S+" % k, "--enable-%s=%s" % (k, v), s)
    if n != 1:
        sys.exit("GAGAL: --enable-%s ketemu %dx. Tidak ada file yang diubah." % (k, n))
# H.264 di AVI gagal kalau ffmpeg diberi -ss 0, jadi -ss hanya dikirim saat memang melompat
V = "firmware/spi_link/vid/vid.c"
c = open(V, encoding="utf-8", newline="").read()
if "VID_CODEC_V1" not in c:
    edits = [("-noautorotate -ss %.2f -i", "-noautorotate %s -i"),
             (', ss, file, fps, w, h, w, h);', ', ssarg, file, fps, w, h, w, h);'),
             ("  char cmd[1024];\n  snprintf(cmd, sizeof cmd,\n    \"%s -v error",
              "  char cmd[1024], ssarg[32] = \"\";   // VID_CODEC_V1\n  if (ss > 0.01) snprintf(ssarg, sizeof ssarg, \"-ss %.2f\", ss);\n  snprintf(cmd, sizeof cmd,\n    \"%s -v error")]
    crlf = "\r\n" in c
    c = c.replace("\r\n", "\n")
    for old, rep in edits:
        if c.count(old) != 1:
            sys.exit("GAGAL: anchor vid.c tidak cocok. Tidak ada file yang diubah.")
        c = c.replace(old, rep)
    if crlf:
        c = c.replace("\n", "\r\n")
open(F, "w", encoding="utf-8", newline="").write(s)
open(V, "w", encoding="utf-8", newline="").write(c)
print("OK: VID_CODEC_V1 terpasang.")
