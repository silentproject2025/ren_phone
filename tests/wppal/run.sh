#!/usr/bin/env bash
# Tes WPPAL_V1 (palet wallpaper + salinan buram kuat). Jalankan dari ROOT repo: bash tests/wppal/run.sh  (butuh g++)
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d "${TMPDIR:-/tmp}/wppal.XXXXXX"); trap 'rm -rf "$T"' EXIT
g++ -std=c++11 -Wall -Wextra -O1 -Wno-unused-function -I"$R/firmware/phone" "$R/tests/wppal/test_wppal.cpp" -o "$T/test_wppal" -lm
"$T/test_wppal"
