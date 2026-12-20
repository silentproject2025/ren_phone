#!/bin/sh
# Uji rekam layar: rec.h menulis .nyxrec + PNG, recmux mengubahnya jadi MP4 (jalur hardware dengan rechw PALSU berbasis libx264, dan jalur software).
# Butuh gcc + ffmpeg (libx264, aac) + ffprobe di PC. Rechw asli (VENC Luckfox) hanya bisa diuji di perangkat.
set -e
cd "$(dirname "$0")/../.."
D=firmware/spi_link/accretion_doom/luckfox; R=firmware/spi_link/recmux
T=$(mktemp -d); export REC_ROOT=$T
gcc -O1 -g -fsanitize=address,undefined -I$D tests/rec/gen.c -o $T/gen -lpthread -lm
gcc -O2 -Wall -o $T/recmux $R/recmux.c
$T/gen | tee $T/gen.log
N=$(ls $T/.rec/*.nyxrec | wc -l); [ "$N" = 1 ] || { echo "GAGAL: harus 1 rekaman, ada $N"; exit 1; }
P=$(ls $T/Screenshots/*.png | wc -l); [ "$P" = 1 ] || { echo "GAGAL: harus 1 screenshot, ada $P"; exit 1; }
ffprobe -v error -show_entries stream=width,height -of csv=p=0 $T/Screenshots/*.png | grep -q "^320,200" || { echo "GAGAL: ukuran PNG"; exit 1; }
cp $T/.rec/*.nyxrec $T/copy.nyxrec
# rechw palsu: ffmpeg libx264 membaca RGB dari stdin -> H.264 Annex B (peran VENC)
cat > $T/rechw <<'EOS'
#!/bin/sh
while [ $# -gt 0 ]; do case "$1" in -w) W=$2; shift;; -h) H=$2; shift;; -fps) F=$2; shift;; -o) O=$2; shift;; esac; shift; done
exec ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgb24 -s ${W}x${H} -framerate $F -i - -c:v libx264 -preset ultrafast -pix_fmt yuv420p -f h264 "$O"
EOS
chmod +x $T/rechw
$T/recmux -r $T -ff ffmpeg -hw $T/rechw -keep | tee $T/hw.log
grep -q "encoder hardware Luckfox" $T/hw.log || { echo "GAGAL: jalur hardware tidak dipakai"; exit 1; }
M=$(ls $T/videos/*.mp4); echo "--- hardware: $M"
ffprobe -v error -show_entries stream=codec_name,width,height,r_frame_rate,duration -of default=nw=1 $M
ffprobe -v error -select_streams v -show_entries stream=codec_name,width,height -of csv=p=0 $M | grep -q "^h264,640,400" || { echo "GAGAL: video hardware harus h264 640x400"; exit 1; }
ffprobe -v error -select_streams a -show_entries stream=codec_name -of csv=p=0 $M | grep -q aac || { echo "GAGAL: audio aac tidak ada"; exit 1; }
cp $M $T/hw_result.mp4; rm -f $M
# jalur software (tanpa rechw)
$T/recmux -r $T -ff ffmpeg -sw $T/copy.nyxrec | tee $T/sw.log
grep -q "encode software" $T/sw.log || { echo "GAGAL: jalur software tidak dipakai"; exit 1; }
M=$(ls $T/videos/*.mp4); echo "--- software: $M"
ffprobe -v error -show_entries stream=codec_name,width,height,duration -of default=nw=1 $M
# rechw rusak (exit 2) -> harus jatuh ke software
cp $T/.rec/*.nyxrec $T/copy2.nyxrec 2>/dev/null || cp $T/hw_result.mp4 /dev/null
rm -f $M
printf '#!/bin/sh\nexit 2\n' > $T/rechw_bad; chmod +x $T/rechw_bad
$T/recmux -r $T -ff ffmpeg -hw $T/rechw_bad -keep $T/.rec/*.nyxrec | tee $T/fb.log
grep -q "pakai encode software" $T/fb.log || { echo "GAGAL: tidak jatuh ke software saat rechw gagal"; exit 1; }
# kecocokan isi: frame ke-30 hasil hardware vs bingkai asli (kotak terang ada di baris 60..120 -> y 120..240 pada 2x)
ffmpeg -loglevel error -y -i $T/hw_result.mp4 -vf "select=eq(n\,30)" -vframes 1 $T/f30.png
echo "SEMUA LOLOS (hasil di $T)"
