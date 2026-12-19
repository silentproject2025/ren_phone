#!/bin/sh
# Tes webtext.h/webdraw.h dan logika penampil webview.c (mode -nospi, tanpa perangkat). Jalankan dari akar repo: sh tests/webview/run.sh
set -e
D=$(cd "$(dirname "$0")" && pwd); R=$(cd "$D/../.." && pwd); T=${TMPDIR:-/tmp}/wvtest.$$; mkdir -p "$T"; trap 'rm -rf "$T"' EXIT
W="$R/firmware/spi_link/webview"
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -I"$W" -o "$T/tw" "$D/test_webtext.c"
"$T/tw"
make -C "$W" clean >/dev/null; make -C "$W" CFLAGS="-O1 -g -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined -I../accretion_doom/luckfox -I../luckfox -I." LDFLAGS="-fsanitize=address,undefined" >/dev/null
trace() { WV_TRACE=1 "$W/webview" -nospi -pages "$D/pages" -u https://site.test/ -keys "$1" 2>&1; }
fail=0
chk() { if ! echo "$2" | grep -q "$3"; then echo "GAGAL: $1 (cari: $3)"; echo "$2" | tail -3; fail=$((fail+1)); fi; }
# 1. pilih tautan, ikuti, kembali
o=$(trace "n.n.o..b..")
chk "muat beranda" "$o" "f0 .*url=https://site.test/ "
chk "tautan 1 dipilih" "$o" "sel=1"
chk "tautan 2 dipilih" "$o" "sel=2"
chk "ikuti tautan 2 (relatif 'two')" "$o" "url=https://site.test/two"
chk "kembali ke beranda" "$o" "url=https://site.test/ msg=.*" 
n=$(echo "$o" | grep -c "url=https://site.test/two"); [ "$n" -ge 1 ] || { echo "GAGAL: halaman two tidak pernah tampil"; fail=$((fail+1)); }
last=$(echo "$o" | tail -1); echo "$last" | grep -q "url=https://site.test/ " || { echo "GAGAL: setelah kembali harus di beranda: $last"; fail=$((fail+1)); }
# 2. tautan luar (https://ext.org/a/three) dan tautan yang ditolak (#anchor, mailto)
o=$(trace "nnn.o..")
chk "tautan luar" "$o" "url=https://ext.org/a/three"
o=$(trace "nnnno.")
chk "anchor ditolak" "$o" "msg=tautan tidak bisa dibuka"
o=$(trace "nnnnno.")
chk "mailto ditolak" "$o" "msg=tautan tidak bisa dibuka"
# 3. gulir
o=$(WV_TRACE=1 "$W/webview" -nospi -pages "$D/pages" -u https://site.test/long.html -keys ".dddd" 2>&1)
chk "turun 4 baris" "$o" "top=4 "
o=$(WV_TRACE=1 "$W/webview" -nospi -pages "$D/pages" -u https://site.test/long.html -keys ".ff" 2>&1)
chk "halaman turun x2" "$o" "top=34 "
o=$(WV_TRACE=1 "$W/webview" -nospi -pages "$D/pages" -u https://site.test/long.html -keys ".ffffffffffu" 2>&1)
chk "batas bawah tidak melewati akhir" "$o" "lines=\([0-9]*\) "
mx=$(echo "$o" | head -1 | sed 's/.*lines=\([0-9]*\) .*/\1/'); mx=$((mx-19)); echo "$o" | tail -2 | head -1 | grep -q "top=$mx " || { echo "GAGAL: top harus berhenti di $mx"; echo "$o" | tail -3; fail=$((fail+1)); }
o=$(WV_TRACE=1 "$W/webview" -nospi -pages "$D/pages" -u https://site.test/long.html -keys ".uuugg" 2>&1)
chk "tidak lewat atas" "$o" "top=0 "
# 4. tautan di luar layar: n menggulir ke sana
o=$(WV_TRACE=1 "$W/webview" -nospi -pages "$D/pages" -u https://site.test/long.html -keys ".ffnnnnnnnnnnnn" 2>&1)
echo "$o" | tail -1 | grep -qv "top=34 " || { echo "GAGAL: pindah tautan harus memastikan tautan terlihat"; fail=$((fail+1)); }
# 5. halaman tidak ada -> galat, tetap di halaman lama
o=$(trace ".n.o..")
chk "tautan ke halaman hilang tidak menghapus halaman" "$o" "url=https://site.test/"
# 6. render ke gambar (opsional): sh run.sh /folder
if [ -n "$1" ]; then WV_DUMP_EACH= "$W/webview" -nospi -pages "$D/pages" -u https://site.test/ -keys ".nn" -dump "$1/webview_index.ppm" >/dev/null; fi
make -C "$W" clean >/dev/null
[ $fail -eq 0 ] && echo "SEMUA LULUS" || { echo "$fail KEGAGALAN"; exit 1; }
