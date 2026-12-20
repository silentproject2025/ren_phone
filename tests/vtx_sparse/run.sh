#!/bin/sh
# Menguji logika frame jarang + geser-lihat di firmware/spi_link/accretion_doom/luckfox/vtx.h (butuh gcc di PC Linux).
set -e
cd "$(dirname "$0")/../.."
D=firmware/spi_link/accretion_doom/luckfox
gcc -O1 -g -fsanitize=address,undefined -I"$D" -I"$D/shim" tests/vtx_sparse/sim.c -o /tmp/vtx_sparse_sim -lpthread
/tmp/vtx_sparse_sim
