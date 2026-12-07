#!/usr/bin/env bash
# Tes PC miner_core.h (butuh g++; tanpa hardware):  cd tests/miner && ./run.sh
set -euo pipefail
cd "$(dirname "$0")"
FW=../../firmware/phone
OUT=${TMPDIR:-/tmp}
g++ -std=c++17 -O2 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I $FW test_miner.cpp -o $OUT/test_miner
$OUT/test_miner
