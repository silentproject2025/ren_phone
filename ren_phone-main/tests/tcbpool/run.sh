#!/usr/bin/env bash
# Tes PC tcbpool.h (butuh g++; tanpa hardware):  cd tests/tcbpool && ./run.sh
set -euo pipefail
cd "$(dirname "$0")"
FW=../../firmware/phone
OUT=${TMPDIR:-/tmp}
SAN="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
g++ -std=c++17 -O1 -g -Wall -Wextra $SAN -I stub -I $FW test_tcbpool.cpp -o $OUT/test_tcbpool
$OUT/test_tcbpool
