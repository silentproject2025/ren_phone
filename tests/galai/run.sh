#!/bin/bash
# Tes pelabel foto Galeri (NPU Luckfox) di PC. Butuh g++ dan python3 + Pillow (pip install pillow). Pakai: bash tests/galai/run.sh
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
F="-O2 -Wno-unused-function -Wno-format-truncation -I$R/firmware/phone"
g++ $F "$R/tests/galai/test_core.cpp" -o "$T/test_core" -lm; mkdir -p "$T/core"; "$T/test_core" "$T/core"
python3 "$R/tests/galai/test_cats.py"
g++ $F -DWPP_NO_RGA -DGALAI_MOCK "$R/firmware/spi_link/wpprep/wpprep.cpp" -o "$T/wpp_mock"
g++ $F -DWPP_NO_RGA "$R/firmware/spi_link/wpprep/wpprep.cpp" -o "$T/wpp_none"
# blok GALLB di gallery_renphone.ino (pembaca di HP) dikompilasi apa adanya terhadap berkas nyata buatan wpprep
sed -n '/GALLB_BEGIN/,/GALLB_END/p' "$R/firmware/phone/gallery_renphone.ino" >"$T/gallb.inc"
[ -s "$T/gallb.inc" ] || { echo "GAGAL: blok GALLB tidak ada di gallery_renphone.ino"; exit 1; }
g++ $F -DBLOCK="\"$T/gallb.inc\"" "$R/tests/galai/test_gallb.cpp" -o "$T/test_gallb"
python3 "$R/tests/galai/test_pipeline.py" "$T/wpp_mock" "$T/wpp_none" "$T/test_gallb" "$T"
