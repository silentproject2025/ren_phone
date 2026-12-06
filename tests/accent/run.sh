#!/usr/bin/env bash
# Jalankan dari ROOT repo:  bash tests/accent/run.sh   (butuh g++, tanpa ESP32)
set -e
g++ -std=c++11 -Wall -Wextra -O1 -o /tmp/accent_test tests/accent/accent_test.cpp -lm
/tmp/accent_test
