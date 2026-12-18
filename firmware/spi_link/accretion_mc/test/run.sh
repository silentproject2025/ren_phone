#!/bin/sh
# Tes PC untuk mc_core.h. Butuh gcc. Hasil gambar: out/*.ppm
cd "$(dirname "$0")" || exit 1
cmp -s ../mc_core.h ../../../phone/mc_core.h || { echo "GAGAL: firmware/phone/mc_core.h tidak sama dengan accretion_mc/mc_core.h (cp mc_core.h ../../phone/mc_core.h)"; exit 1; }
gcc -O2 -Wall -Wno-misleading-indentation -Wno-unused-function -fsanitize=address,undefined -o mc_pc mc_pc.c -lm || exit 1
./mc_pc
