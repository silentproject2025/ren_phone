#!/usr/bin/env bash
# Tes PC gempa_core.h (butuh g++; tanpa hardware):  cd tests/gempa && ./run.sh
set -euo pipefail
cd "$(dirname "$0")"
FW=../../firmware/phone
OUT=${TMPDIR:-/tmp}
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I $FW test_gempa.cpp -o $OUT/test_gempa
$OUT/test_gempa
