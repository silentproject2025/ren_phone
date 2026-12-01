#!/usr/bin/env bash
# Tes PC sat_core.h (butuh g++; tanpa hardware):  cd tests/sat && ./run.sh
set -euo pipefail
cd "$(dirname "$0")"
FW=../../firmware/phone
OUT=${TMPDIR:-/tmp}
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I $FW test_sat.cpp -o $OUT/test_sat -lm
$OUT/test_sat
