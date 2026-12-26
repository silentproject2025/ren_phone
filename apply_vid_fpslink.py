#!/usr/bin/env python3
# VID_FPSLINK_V1: ganti target fps / putar rotasi menyalakan ulang ffmpeg + cache.
# Selama itu tidak ada frame yang dikirim, jadi jangan dihitung sebagai "link putus".
import sys

P = "firmware/spi_link/vid/vid.c"
s = open(P, encoding="utf-8").read()
if "VID_FPSLINK_V1" in s:
    sys.exit("sudah terpasang")

def sub(old, new):
    global s
    if s.count(old) != 1:
        sys.exit("gagal, bagian ini tidak cocok (tidak ada yang diubah): " + old[:60])
    s = s.replace(old, new)

sub("if ((rise & BTN_UP) && vc_start(ff, file, fps) != 0) vc_fail = 1;",
    "if (rise & BTN_UP) { if (vc_start(ff, file, fps) != 0) vc_fail = 1; t_ok = now_s(); }   // VID_FPSLINK_V1")
sub('printf("target %.3f fps\\n", fps); fflush(stdout);',
    't_ok = now_s();   // VID_FPSLINK_V1\n        printf("target %.3f fps\\n", fps); fflush(stdout);')

open(P, "w", encoding="utf-8").write(s)
print("OK:", P)
