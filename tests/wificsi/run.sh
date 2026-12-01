#!/usr/bin/env bash
# Tes PC wificsi_core.h (butuh g++; tanpa hardware):  cd tests/wificsi && ./run.sh
set -euo pipefail
cd "$(dirname "$0")"
FW=../../firmware/phone
OUT=${TMPDIR:-/tmp}
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I $FW test_wificsi.cpp -o $OUT/test_wificsi -lm
$OUT/test_wificsi
