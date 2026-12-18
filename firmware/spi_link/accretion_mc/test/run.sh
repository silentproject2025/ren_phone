#!/bin/sh
# Tes PC untuk mc_core.h. Butuh gcc. Hasil gambar: out/*.ppm
cd "$(dirname "$0")" || exit 1
cmp -s ../mc_core.h ../../../phone/mc_core.h || { echo "GAGAL: firmware/phone/mc_core.h tidak sama dengan accretion_mc/mc_core.h (cp mc_core.h ../../phone/mc_core.h)"; exit 1; }
# MC_STACK_V1: tanpa sanitizer (ASan memperbesar frame). Stack loopTask ESP32-S3 cuma 8 KB: tak ada fungsi inti boleh > 2 KB.
gcc -O2 -c -Werror=frame-larger-than=2048 -Wno-misleading-indentation -Wno-unused-function -o /dev/null mc_pc.c || { echo "GAGAL: ada fungsi mc_core.h dengan frame stack > 2 KB (pindahkan ke static / MC_BSS_ATTR)"; exit 1; }
gcc -O2 -Wall -Wno-misleading-indentation -Wno-unused-function -fsanitize=address,undefined -o mc_pc mc_pc.c -lm || exit 1
./mc_pc
