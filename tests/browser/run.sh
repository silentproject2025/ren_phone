#!/bin/sh
# Uji logika murni app Browser dengan ASan/UBSan.
set -e
cd "$(dirname "$0")"
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra -Wno-unused-function -o /tmp/test_browser test_browser.cpp
/tmp/test_browser
