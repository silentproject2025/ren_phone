#!/bin/bash
# LFX_SCORE_V1: ambil blok Luckfox Score dari about_renphone.ino, kompilasi di PC bersama server splfsd asli, jalankan
# dua skenario (rga_test ada / tidak ada). Jalankan dari akar repo:  bash tests/lfxscore/run.sh
set -e
cd "$(dirname "$0")/../.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 - "$T" <<'PY'
import sys
s = open("firmware/phone/about_renphone.ino", encoding="utf-8").read()
a = s.index("// =====================================================================\n// LFX_SCORE_V1 (Accretion v3)")
tag = "#endif   // RP_SD_REMOTE (LFX_SCORE_V1)"
b = s.index(tag) + len(tag)
f = s.index("#if RP_SD_REMOTE\n// LFX_SCORE_V1: semua fase Luckfox selesai.")
fe = s.index("#endif\n", f) + len("#endif\n")
open(sys.argv[1] + "/blk.inc", "w").write(s[a:b])
open(sys.argv[1] + "/fin.inc", "w").write(s[f:fe])
PY
cp tests/lfxscore/harness.cpp firmware/phone/splfs_client.h "$T"/
g++ -O1 -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Ifirmware/spi_link/luckfox -I"$T" -o "$T/harness" "$T/harness.cpp"
cd "$T"
./harness       | tail -1
./harness rga   | tail -1
