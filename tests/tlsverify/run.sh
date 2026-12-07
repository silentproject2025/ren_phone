#!/usr/bin/env bash
# Tes PC kebijakan TLS_VERIFY_V1 (tls_verify.h, bagian murni).
set -euo pipefail
cd "$(dirname "$0")"
g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/test_tlsv test_tlsv.cpp
/tmp/test_tlsv
