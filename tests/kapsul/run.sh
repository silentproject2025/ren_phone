#!/usr/bin/env bash
# Tes PC kapsul_core.h + daycal_core.h (butuh g++; tanpa hardware):  cd tests/kapsul && ./run.sh
set -euo pipefail
cd "$(dirname "$0")"
FW=../../firmware/phone
OUT=${TMPDIR:-/tmp}
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I $FW test_kapsul.cpp -o $OUT/test_kapsul
$OUT/test_kapsul
