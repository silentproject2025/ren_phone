#!/usr/bin/env bash
# Tes PC flight_core.h (butuh g++; tanpa hardware):  cd tests/flight && ./run.sh
set -euo pipefail
cd "$(dirname "$0")"
FW=../../firmware/phone
OUT=${TMPDIR:-/tmp}
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I $FW test_flight.cpp -o $OUT/test_flight
$OUT/test_flight
