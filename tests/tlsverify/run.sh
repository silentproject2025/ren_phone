#!/usr/bin/env bash
# Tes PC TLS_VERIFY_V2: kebijakan (tls_verify.h) + semua PEM root di dalamnya valid dan belum kedaluwarsa.
set -euo pipefail
cd "$(dirname "$0")"
g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/test_tlsv test_tlsv.cpp
/tmp/test_tlsv
python3 - <<'PY'
import re, subprocess, sys
src = open("../../firmware/phone/tls_verify.h", encoding="utf-8").read()
body = src[src.index("RP_GOOGLE_ROOTS[]"):]
body = body[:body.index(";\n")]
pem = "".join(re.findall(r'"([^"]*)\\n"', body)).replace("-----END CERTIFICATE-----", "-----END CERTIFICATE-----\n").replace("-----BEGIN CERTIFICATE-----", "\n-----BEGIN CERTIFICATE-----\n")
# kembalikan baris: setiap baris PEM diakhiri \n pada sumber
pem = "\n".join(l for l in re.findall(r'"([^"]*)\\n"', body))
certs = re.findall(r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----", pem, re.S)
assert len(certs) == 3, "harus 3 sertifikat, dapat %d" % len(certs)
for c in certs:
    r = subprocess.run(["openssl", "x509", "-noout", "-subject", "-checkend", "31536000"], input=c + "\n", capture_output=True, text=True)
    assert r.returncode == 0, "sertifikat rusak/kedaluwarsa <1 tahun: " + r.stdout + r.stderr
    print("OK", r.stdout.splitlines()[0])
print("sertifikat root: valid, >1 tahun tersisa; ukuran", len(src), "byte")
PY
