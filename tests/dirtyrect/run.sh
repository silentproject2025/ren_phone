#!/bin/sh
# Uji logika dirty-rectangle (DIRTYRECT_V1) di PC.
set -e
cd "$(dirname "$0")/../.."
g++ -O1 -g -fsanitize=address,undefined -o /tmp/test_dirtyrect tests/dirtyrect/test_dirtyrect.cpp
/tmp/test_dirtyrect
