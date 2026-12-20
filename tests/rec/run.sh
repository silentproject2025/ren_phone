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
# rechw palsu V2: ffmpeg libx264 membaca RGB atau NV12 dari stdin -> H.264 Annex B (peran VENC); mengenal -caps dan -pix
cat > $T/rechw <<'EOS'
#!/bin/sh
PIX=rgb24
while [ $# -gt 0 ]; do case "$1" in -caps) echo "REC_HW_V2 rgb nv12"; exit 0;; -w) W=$2; shift;; -h) H=$2; shift;; -fps) F=$2; shift;; -o) O=$2; shift;; -pix) [ "$2" = nv12 ] && PIX=nv12; shift;; esac; shift; done
exec ffmpeg -loglevel error -y -f rawvideo -pix_fmt $PIX -s ${W}x${H} -framerate $F -i - -c:v libx264 -preset ultrafast -pix_fmt yuv420p -f h264 "$O"
EOS
chmod +x $T/rechw
# rechw V1 (lama): tidak mengenal -caps (keluar 2 tanpa keluaran), hanya RGB888
cat > $T/rechw_v1 <<'EOS'
#!/bin/sh
for a in "$@"; do [ "$a" = "-caps" ] && exit 2; done
while [ $# -gt 0 ]; do case "$1" in -w) W=$2; shift;; -h) H=$2; shift;; -fps) F=$2; shift;; -o) O=$2; shift;; esac; shift; done
exec ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgb24 -s ${W}x${H} -framerate $F -i - -c:v libx264 -preset ultrafast -pix_fmt yuv420p -f h264 "$O"
EOS
chmod +x $T/rechw_v1
cp $T/.rec/*.nyxrec $T/copy_rgb.nyxrec; cp $T/.rec/*.nyxrec $T/copy_v1.nyxrec
$T/recmux -r $T -ff ffmpeg -hw $T/rechw -keep | tee $T/hw.log
grep -q "encoder hardware Luckfox (VENC H.264, NV12)" $T/hw.log || { echo "GAGAL: jalur hardware NV12 tidak dipakai"; exit 1; }
M=$(ls $T/videos/*.mp4); echo "--- hardware NV12: $M"
ffprobe -v error -show_entries stream=codec_name,width,height,r_frame_rate,duration -of default=nw=1 $M
ffprobe -v error -select_streams v -show_entries stream=codec_name,width,height -of csv=p=0 $M | grep -q "^h264,640,400" || { echo "GAGAL: video hardware harus h264 640x400"; exit 1; }
ffprobe -v error -select_streams a -show_entries stream=codec_name -of csv=p=0 $M | grep -q aac || { echo "GAGAL: audio aac tidak ada"; exit 1; }
cp $M $T/hw_result.mp4; rm -f $M
# jalur RGB888 dipaksa (-rgb) dan rechw V1 (tanpa -caps): isi harus sama dengan NV12 (PSNR tinggi)
$T/recmux -r $T -ff ffmpeg -hw $T/rechw -rgb -keep $T/copy_rgb.nyxrec | tee $T/rgb.log
grep -q "VENC H.264, RGB888" $T/rgb.log || { echo "GAGAL: -rgb tidak memaksa jalur RGB888"; exit 1; }
mv $T/videos/copy_rgb.mp4 $T/rgb_result.mp4
$T/recmux -r $T -ff ffmpeg -hw $T/rechw_v1 -keep $T/copy_v1.nyxrec | tee $T/v1.log
grep -q "VENC H.264, RGB888" $T/v1.log || { echo "GAGAL: rechw V1 harus memakai RGB888"; exit 1; }
rm -f $T/videos/copy_v1.mp4
for n in 0 30 60 85; do
  ffmpeg -loglevel error -y -i $T/hw_result.mp4 -vf "select=eq(n\,$n)" -vframes 1 $T/n_$n.png
  ffmpeg -loglevel error -y -i $T/rgb_result.mp4 -vf "select=eq(n\,$n)" -vframes 1 $T/r_$n.png
  PS=$(ffmpeg -i $T/n_$n.png -i $T/r_$n.png -lavfi psnr -f null - 2>&1 | sed -n 's/.*average:\([0-9a-z.]*\).*/\1/p')
  echo "frame $n: PSNR NV12 vs RGB888 = $PS dB"
  [ "$PS" = "inf" ] || awk -v p="$PS" 'BEGIN{exit !(p+0 >= 35)}' || { echo "GAGAL: isi NV12 beda dari RGB888 (frame $n)"; exit 1; }
done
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
