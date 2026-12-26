#!/usr/bin/env python3
# VID_LINKDIAG_V1: toleransi link 4 -> 12 dtk, dan catat penyebabnya kalau tetap putus.
# Dipasang sesudah apply_vid_lowram.py. Jalankan dari akar repo ren_phone.
import sys

P = "firmware/spi_link/vid/vid.c"
s = open(P, encoding="utf-8").read()
if "VID_LINKDIAG_V1" in s:
    sys.exit("sudah terpasang")

def sub(old, new):
    global s
    if s.count(old) != 1:
        sys.exit("gagal, bagian ini tidak cocok (tidak ada yang diubah): " + old[:60])
    s = s.replace(old, new)

sub("static volatile unsigned sent;\n",
    "static volatile unsigned sent;\nstatic volatile unsigned tx_fail, tx_slow;   // VID_LINKDIAG_V1: gagal kirim; yang >= 0,4 dtk = S3 tidak siap (HS)\n")
sub("    if (vtx_send(s_pix, s_pal) == 0) { t_ok = now_s(); ever_ok = 1; sent++; if (sent % 7 == 1) send_status(); send_audio(); }\n",
    "    const double ts = now_s();\n"
    "    if (vtx_send(s_pix, s_pal) == 0) { t_ok = now_s(); ever_ok = 1; sent++; tx_fail = tx_slow = 0; if (sent % 7 == 1) send_status(); send_audio(); }\n"
    "    else { tx_fail++; if (now_s() - ts >= 0.4) tx_slow++; }\n")
sub('if (!dump && t - t_ok > (ever_ok ? 4.0 : 25.0)) { printf("link ke S3 putus\\n"); break; }',
    'static double t_loop, gap_max;   // VID_LINKDIAG_V1\n'
    '    if (t_loop > 0 && t - t_loop > gap_max) gap_max = t - t_loop;\n'
    '    t_loop = t;\n'
    '    if (!dump && t - t_ok > (ever_ok ? 12.0 : 25.0)) {\n'
    '      printf("link ke S3 putus: %.1f dtk, gagal=%u (S3 tak siap=%u), loop terlama=%.1f dtk, RAM %ld kB, swap %ld kB\\n",\n'
    '             t - t_ok, tx_fail, tx_slow, gap_max, mem_avail_kb(), swap_free_kb());\n'
    '      break;\n'
    '    }')

open(P, "w", encoding="utf-8").write(s)
print("OK:", P)
