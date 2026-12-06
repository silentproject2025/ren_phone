#!/usr/bin/env bash
# Jalankan dari ROOT repo:  bash tests/accent/run.sh   (butuh g++, tanpa ESP32)
# Pakai $TMPDIR (cadangan /tmp) supaya jalan juga di Termux, yang tidak punya /tmp.
set -e
T="${TMPDIR:-/tmp}"
g++ -std=c++11 -Wall -Wextra -O1 -o "$T/accent_test" tests/accent/accent_test.cpp -lm
"$T/accent_test"
