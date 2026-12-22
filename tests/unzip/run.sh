#!/bin/sh
# LFXUNZIP_V1: tes PC (ASan + UBSan). Jalankan: sh tests/unzip/run.sh
set -e
cd "$(dirname "$0")/../.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all firmware/spi_link/unzip/lfxunzip.c -o "$T/lfxunzip"
ASAN_OPTIONS=detect_leaks=0 python3 tests/unzip/test_unzip.py "$T/lfxunzip"
