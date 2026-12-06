#!/usr/bin/env bash
# count_loc.sh - hitung baris kode firmware persis seperti yang tertulis di README (tabel "Code size").
# Jalankan dari root repo:  bash tools/count_loc.sh
# Utama   : firmware/phone/*.ino, *.h, extras/*.cpp   (wc -l)
# Dikecualikan: kode pihak ketiga (stb_image.h, MjpegClass.h) dan tabel data hasil generator
#               (emoji_data.h, kamus_data.h, i18n_dict.h, icons_data.h, boot_logo.h)
# Co-prosesor: semua berkas di firmware/cam_bt_coprocessor/
set -e
[ -d firmware/phone ] || { echo "Jalankan dari root repo"; exit 1; }
EXCL="stb_image.h MjpegClass.h emoji_data.h kamus_data.h i18n_dict.h icons_data.h boot_logo.h"
cd firmware/phone
main=$(ls *.ino *.h extras/*.cpp | grep -vxE "$(echo $EXCL | tr ' ' '|')" | xargs cat | wc -l)
cd ../cam_bt_coprocessor
cam=$(cat * | wc -l)
echo "Firmware utama : $main baris"
echo "Co-prosesor    : $cam baris"
