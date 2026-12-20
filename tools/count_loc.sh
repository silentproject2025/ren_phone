#!/usr/bin/env bash
# count_loc.sh - hitung baris kode persis seperti yang tertulis di README (tabel "Code size").
# Jalankan dari root repo:  bash tools/count_loc.sh
# Utama   : firmware/phone/*.ino, *.h, extras/*.cpp   (wc -l)
# Dikecualikan: kode pihak ketiga (stb_image.h, MjpegClass.h) dan tabel data hasil generator
#               (emoji_data.h, kamus_data.h, i18n_dict.h, icons_data.h, boot_logo.h)
# Co-prosesor: semua berkas di firmware/cam_bt_coprocessor/
# Dua baris pertama tidak berubah; sisanya (LOC_TOTAL_V1) menghitung bagian repo yang lain.
# Berkas kode untuk bagian lain: *.c *.h *.cpp *.ino *.S *.py *.sh *.ts *.sql *.yml *.js *.html Makefile *.mk
# Tidak dihitung (pihak ketiga yang di-vendor): third_party/ dan salinan inti DOOM di
# firmware/spi_link/accretion_doom/luckfox/core/. Dokumentasi (*.md) dan data bukan kode.
set -e
[ -d firmware/phone ] || { echo "Jalankan dari root repo"; exit 1; }
ROOT=$(pwd)
EXCL="stb_image.h MjpegClass.h emoji_data.h kamus_data.h i18n_dict.h icons_data.h boot_logo.h"
cd firmware/phone
main=$(ls *.ino *.h extras/*.cpp | grep -vxE "$(echo $EXCL | tr ' ' '|')" | xargs cat | wc -l)
cd ../cam_bt_coprocessor
cam=$(cat * | wc -l)
cd "$ROOT"
echo "Firmware utama : $main baris"
echo "Co-prosesor    : $cam baris"

# jumlah baris semua berkas kode di bawah direktori yang diberikan (argumen 1..n adalah -not -path ...)
code() { # code <dir> [find-args...]
  d=$1; shift
  find "$d" -type f "$@" \( -name '*.c' -o -name '*.h' -o -name '*.cpp' -o -name '*.ino' -o -name '*.S' \
    -o -name '*.py' -o -name '*.sh' -o -name '*.ts' -o -name '*.sql' -o -name '*.yml' -o -name '*.js' \
    -o -name '*.html' -o -name Makefile -o -name '*.mk' \) -print0 | xargs -0 cat | wc -l
}
lfx=$(code firmware/spi_link -not -path 'firmware/spi_link/accretion_doom/luckfox/core/*')
cardp=$(code firmware/cardputer_adv)
tst=$(code tests)
tls=$(code tools -not -path 'tools/patches/*' -not -path 'tools/legacy-patches/*')
pat=$( { find tools/patches tools/legacy-patches -type f \( -name '*.py' -o -name '*.sh' \) -print0; \
         find . -maxdepth 1 -type f -name 'apply_*.py' -print0; } | xargs -0 cat | wc -l)
ci=$(code .github)
oth=$(( $(code supabase) + $(code yt_server) + $(code examples) + $(code experimental) ))
tot=$(( main + cam + lfx + cardp + tst + tls + pat + ci + oth ))
echo "Luckfox + SPI  : $lfx baris (firmware/spi_link, tanpa inti DOOM salinan)"
echo "Cardputer ADV  : $cardp baris"
echo "Tes PC         : $tst baris (tests/)"
echo "Alat           : $tls baris (tools/, tanpa skrip patch)"
echo "Skrip patch    : $pat baris (tools/patches, tools/legacy-patches, apply_*.py di root)"
echo "CI             : $ci baris (.github)"
echo "Lainnya        : $oth baris (supabase, yt_server, examples, experimental)"
echo "TOTAL          : $tot baris kode tulisan sendiri ($((tot - pat)) tanpa skrip patch)"
vend=$(( $(code third_party) + $(code firmware/spi_link/accretion_doom/luckfox/core) ))
echo "Pihak ketiga   : $vend baris (third_party/ dan salinan inti DOOM; tidak dihitung)"
