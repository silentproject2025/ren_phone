#!/bin/sh
# Uji iconpack_core.h (ASan + UBSan). Dari akar repo:  sh tests/iconpack/run.sh
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
T="${TMPDIR:-/tmp}/icp_test.$$"; mkdir -p "$T"
g++ -std=c++11 -Wall -Wextra -O1 -fsanitize=address,undefined -I"$ROOT/firmware/phone" -o "$T/t_icp" "$ROOT/tests/iconpack/test_iconpack.cpp"
"$T/t_icp"
rm -rf "$T"
