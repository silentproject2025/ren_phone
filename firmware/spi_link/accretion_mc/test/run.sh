#!/bin/sh
# Tes PC untuk mc_core.h. Butuh gcc. Hasil gambar: out/*.ppm
cd "$(dirname "$0")" || exit 1
cmp -s ../mc_core.h ../../../phone/mc_core.h || { echo "GAGAL: firmware/phone/mc_core.h tidak sama dengan accretion_mc/mc_core.h (cp mc_core.h ../../phone/mc_core.h)"; exit 1; }
# MC_STACK_V1: tanpa sanitizer (ASan memperbesar frame). Stack loopTask ESP32-S3 cuma 8 KB: tak ada fungsi inti boleh > 2 KB.
gcc -O2 -c -Werror=frame-larger-than=2048 -Wno-misleading-indentation -Wno-unused-function -o /dev/null mc_pc.c || { echo "GAGAL: ada fungsi mc_core.h dengan frame stack > 2 KB (pindahkan ke static / MC_BSS_ATTR)"; exit 1; }
gcc -O2 -Wall -Wno-misleading-indentation -Wno-unused-function -fsanitize=address,undefined -o mc_pc mc_pc.c -lm || exit 1
./mc_pc
# MC3_V1: inti Minecraft v3 KHUSUS Luckfox (mc3_core.h; mc_core.h v2 tetap untuk mode lokal ESP32-S3). Pengaman supaya berkas baru tidak terlewat:
grep -q "mc3_core.h" ../luckfox/Makefile || { echo "GAGAL: luckfox/Makefile tidak menyebut ../mc3_core.h (dependensi build)"; exit 1; }
grep -q '#include "mc3_core.h"' ../luckfox/mc.c || { echo "GAGAL: luckfox/mc.c tidak meng-include mc3_core.h"; exit 1; }
[ -f ../mc3_core.h ] && [ -f mc3_pc.c ] || { echo "GAGAL: mc3_core.h / test/mc3_pc.c tidak ada"; exit 1; }
gcc -O2 -c -Werror=frame-larger-than=2048 -Wno-misleading-indentation -Wno-unused-function -Wno-unused-result -o /dev/null mc3_pc.c || { echo "GAGAL: fungsi mc3_core.h dengan frame stack > 2 KB"; exit 1; }
gcc -O2 -Wall -Wno-misleading-indentation -Wno-unused-function -Wno-unused-result -fsanitize=address,undefined -o mc3_pc mc3_pc.c -lm || exit 1
./mc3_pc || exit 1
# build yang sama dengan Luckfox (-O3 -ffast-math) harus lulus tes yang sama
gcc -O3 -ffast-math -fno-math-errno -Wno-unused-function -Wno-misleading-indentation -Wno-unused-result -fno-strict-aliasing -o mc3_pc_fast mc3_pc.c -lm || exit 1
./mc3_pc_fast | tail -n 2 || exit 1
