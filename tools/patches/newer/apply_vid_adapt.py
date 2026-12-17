#!/usr/bin/env python3
# VID_ADAPT_V1: kecepatan putar pemutar video Luckfox mengikuti kecepatan decode (tidak berhenti-isi-ulang tiap detik).
# Syarat: apply_vid_buffer.py (VID_BUF_V1) sudah terpasang.
# Jalankan dari root repo ren_phone:  python3 apply_vid_adapt.py
# Semua edit diperiksa dulu; kalau ada yang tidak cocok, tidak ada file yang diubah.
import sys, os

F = "firmware/spi_link/vid/vid.c"
R = "firmware/spi_link/vid/README.md"
C = "CHANGELOG-accretion-v3.md"
for p in (F, R, C):
    if not os.path.isfile(p):
        sys.exit("Jalankan dari root repo ren_phone (file tidak ada: %s)." % p)

s = open(F, encoding="utf-8", newline="").read()
if "VID_ADAPT_V1" in s:
    sys.exit("Patch sudah terpasang.")
if "VID_BUF_V1" not in s:
    sys.exit("Pasang dulu apply_vid_buffer.py (VID_BUF_V1).")
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")


def sub(old, new):
    global s
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: anchor ketemu %dx: %r\nTidak ada file yang diubah." % (n, old[:70]))
    s = s.replace(old, new)


# opsi -adapt (default 1; 0 = laju tetap seperti sebelumnya)
sub("double ss = 0, fps = 0, fillmax = VB_FILL_S;", "double ss = 0, fps = 0, fillmax = VB_FILL_S; int adapt = 1;   // VID_ADAPT_V1")
sub('else if (!strcmp(argv[i], "-fill")) fillmax = atof(argv[i + 1]);',
    'else if (!strcmp(argv[i], "-fill")) fillmax = atof(argv[i + 1]);\n    else if (!strcmp(argv[i], "-adapt")) adapt = atoi(argv[i + 1]);')

# selang waktu video (step) dan selang waktu nyata (wstep) dipisah
sub("  const double step = 1.0 / fps;\n",
    "  const double step = 1.0 / fps;                       // selang waktu VIDEO per frame\n"
    "  double wstep = step, dr = fps, twin = 0, pb0 = 0;    // VID_ADAPT_V1: selang waktu NYATA per frame; dr = laju decode terukur\n"
    "  unsigned pd0 = 0; int dr_ok = 0;\n")

# ukur laju decode di akhir pengisian awal
sub("        buffering = 0; initial = 0; next = now_s();\n",
    "        buffering = 0; initial = 0; next = now_s();\n"
    "        if (p_busy > 0.2 && p_done > 0) { dr = p_done / p_busy; dr_ok = 1; }                // VID_ADAPT_V1\n"
    "        pb0 = p_busy; pd0 = p_done; twin = next;\n")

# pengendali laju per frame
sub("    got = 1; frames++; pos += step; next += step;\n",
    "    if (adapt) {                                        // VID_ADAPT_V1: laju putar mengikuti laju decode\n"
    "      if (t - twin >= 1.0) {                            // laju decode = frame jadi / waktu KERJA thread decode (bukan waktu menunggu ring)\n"
    "        const double db = p_busy - pb0; const unsigned dn = p_done - pd0;\n"
    "        if (db > 0.25 && dn > 0) { const double m = dn / db; dr = dr_ok ? 0.6 * dr + 0.4 * m : m; dr_ok = 1; pb0 = p_busy; pd0 = p_done; twin = t; }\n"
    "      }\n"
    "      double cur = dr * (0.8 + 0.4 * (double)cnt / ring_n);   // ring hampir kosong: lebih pelan; hampir penuh: lebih cepat\n"
    "      if (cur > fps) cur = fps;\n"
    "      if (cur < fps * 0.2) cur = fps * 0.2;\n"
    "      wstep = 1.0 / cur;\n"
    "    }\n"
    "    got = 1; frames++; pos += step; next += wstep;\n")

# pengukuran waktu kerja thread decode
sub("static volatile unsigned p_made;", "static volatile unsigned p_made, p_done;   // VID_ADAPT_V1: p_done = frame selesai diproses, p_busy = detik kerja decode\nstatic volatile double p_busy;")
sub("    if (!dec || fread(buf, 1, SRC_BYTES, dec) != SRC_BYTES) {", "    const double tb = now_s();\n    if (!dec || fread(buf, 1, SRC_BYTES, dec) != SRC_BYTES) {")
sub("    convert(turned);\n    pthread_mutex_lock(&rmu);", "    convert(turned);\n    p_busy += now_s() - tb; p_done++;\n    pthread_mutex_lock(&rmu);")

# log
sub('isi_ulang=%u\\n", pos,', 'isi_ulang=%u  laju=%.1f\\n", pos,')
sub("c2, ring_n, rebufs); fflush(stdout);", "c2, ring_n, rebufs, 1.0 / wstep); fflush(stdout);")

# README + changelog
r = open(R, encoding="utf-8", newline="").read()
rn = "\r\n" if "\r\n" in r else "\n"
r = r.replace("\r\n", "\n")
if "VID_ADAPT_V1" not in r:
    r = r.rstrip("\n") + (
        "\n\n## Laju mengikuti decode `VID_ADAPT_V1`\n"
        "Pemutar mengukur laju decode dan mengatur kecepatan putar (`laju=` di log) antara 20% dan 100% fps target, sehingga ring tetap ~separuh\n"
        "dan video jalan terus tanpa berhenti-isi-ulang. Kalau decode lebih lambat dari video, gerakan jadi lebih lambat dari aslinya (tanpa suara,\n"
        "jadi tidak ada yang tak sinkron). `-adapt 0` mengembalikan laju tetap.\n")
    open(R, "w", encoding="utf-8", newline="").write(r.replace("\n", rn))
c = open(C, encoding="utf-8", newline="").read()
cn = "\r\n" if "\r\n" in c else "\n"
c = c.replace("\r\n", "\n")
anchor = "## Unreleased\n"
if "VID_ADAPT_V1" not in c and c.count(anchor) == 1:
    c = c.replace(anchor, anchor + "- Changed: the Luckfox video player matches its playback speed to the measured decode speed (VID_ADAPT_V1) instead of playing a burst and stopping to refill. Slow decode (for example 1080p on the Cortex-A7) now gives smooth slow motion; the 5 s log shows `laju=`. `-adapt 0` turns it off. Needs VID_BUF_V1. Not yet tested on a device. Script: `apply_vid_adapt.py`\n", 1)
    open(C, "w", encoding="utf-8", newline="").write(c.replace("\n", cn))

open(F, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
print("OK: VID_ADAPT_V1 terpasang. Bangun ulang `vid` dan salin ke .bin/ di Luckfox.")
