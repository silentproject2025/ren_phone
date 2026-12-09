#!/usr/bin/env bash
# Tes PC langit_core.h (butuh g++; tanpa hardware):  cd tests/langit && ./run.sh
set -euo pipefail
cd "$(dirname "$0")"
FW=../../firmware/phone
OUT=${TMPDIR:-/tmp}
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I $FW test_langit.cpp -o $OUT/test_langit
$OUT/test_langit
