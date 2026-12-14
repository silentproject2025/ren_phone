#!/bin/sh
# Tes PC: wpprep -E (tanpa RGA) menghasilkan JPEG yang benar. Butuh g++, python3, pillow.
set -e
cd "$(dirname "$0")/../.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
g++ -O2 -Wall -DWPP_NO_RGA -Ifirmware/phone firmware/spi_link/wpprep/wpprep.cpp -o "$T/wpprep"
python3 tests/galedit/test_galedit.py "$T"
