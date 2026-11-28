#!/bin/sh
# Pemeriksaan sintaks + tipe theme_renphone.ino terhadap tipe tiruan (tanpa ESP32). Dari akar repo:  sh tests/wallpaper/syntax_theme.sh
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; T="${TMPDIR:-/tmp}/wl_syn.$$"; mkdir -p "$T"
{ echo '#include "stub.h"'; cat "$ROOT/firmware/phone/theme_renphone.ino"; } > "$T/theme.cpp"
g++ -std=c++11 -fsyntax-only -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Wno-misleading-indentation \
    -I"$ROOT/tests/wallpaper/stub" -I"$ROOT/firmware/phone" "$T/theme.cpp"
echo "theme_renphone.ino: sintaks OK"; rm -rf "$T"
