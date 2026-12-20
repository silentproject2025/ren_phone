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
# ---- REC_LIVE_V1: rec.h meng-encode H.264 LANGSUNG lewat rechw (palsu) selagi merekam; recmux hanya mengemas
T2=$(mktemp -d); mkdir -p $T2/.bin $T2/.update; cp $T/rechw $T2/.bin/rechw      # tanpa berkas apa pun: live HARUS hidup (bawaan)
REC_ROOT=$T2 $T/gen | tee $T2/gen.log
grep -q "rekam live: .*frame, VENC hardware" $T2/gen.log || { echo "GAGAL: rec.h tidak menulis hasil live"; exit 1; }
ls $T2/.rec/*.live $T2/.rec/*.h264 >/dev/null || { echo "GAGAL: .live/.h264 tidak ada"; exit 1; }
cp $T2/.rec/*.nyxrec $T2/copy_nl.nyxrec
$T/recmux -r $T2 -ff ffmpeg -hw $T2/.bin/rechw -keep $T2/.rec/gen_0001.nyxrec | tee $T2/live.log
grep -q "sudah di-encode live" $T2/live.log || { echo "GAGAL: recmux tidak memakai hasil live"; exit 1; }
ls $T2/.rec/*.live $T2/.rec/*.h264 2>/dev/null && { echo "GAGAL: .live/.h264 harus dibersihkan"; exit 1; }
mv $T2/videos/gen_0001.mp4 $T2/live_result.mp4
ffprobe -v error -select_streams v -show_entries stream=codec_name,width,height,nb_frames -of csv=p=0 $T2/live_result.mp4 | tee $T2/live.probe
ffprobe -v error -select_streams a -show_entries stream=codec_name -of csv=p=0 $T2/live_result.mp4 | grep -q aac || { echo "GAGAL: audio live"; exit 1; }
$T/recmux -r $T2 -ff ffmpeg -hw $T2/.bin/rechw -nolive -keep $T2/copy_nl.nyxrec | tee $T2/nl.log
grep -q "VENC H.264, NV12" $T2/nl.log || { echo "GAGAL: jalur biasa (-nolive)"; exit 1; }
LF=$(ffprobe -v error -select_streams v -show_entries stream=nb_frames -of csv=p=0 $T2/live_result.mp4); NF=$(ffprobe -v error -select_streams v -show_entries stream=nb_frames -of csv=p=0 $T2/videos/copy_nl.mp4)
echo "jumlah frame: live=$LF biasa=$NF"; [ "$LF" = "$NF" ] || { echo "GAGAL: jumlah frame live beda dari jalur biasa"; exit 1; }
for n in 0 30 60 85; do
  ffmpeg -loglevel error -y -i $T2/live_result.mp4 -vf "select=eq(n\\,$n)" -vframes 1 $T2/l_$n.png
  ffmpeg -loglevel error -y -i $T2/videos/copy_nl.mp4 -vf "select=eq(n\\,$n)" -vframes 1 $T2/b_$n.png
  PS=$(ffmpeg -i $T2/l_$n.png -i $T2/b_$n.png -lavfi psnr -f null - 2>&1 | sed -n 's/.*average:\([0-9a-z.]*\).*/\1/p')
  echo "frame $n: PSNR live vs biasa = $PS dB"
  [ "$PS" = "inf" ] || awk -v p="$PS" 'BEGIN{exit !(p+0 >= 35)}' || { echo "GAGAL: isi live beda (frame $n)"; exit 1; }
done
# rechw V1 (tanpa -caps) -> live dilewati, .nyxrec tetap ada dan dikonversi biasa
T3=$(mktemp -d); mkdir -p $T3/.bin $T3/.update; cp $T/rechw_v1 $T3/.bin/rechw
REC_ROOT=$T3 $T/gen | tee $T3/gen.log
grep -q "rechw bukan V2" $T3/gen.log || { echo "GAGAL: live harus dilewati untuk rechw V1"; exit 1; }
[ -f $T3/.rec/gen_0001.nyxrec ] && ! ls $T3/.rec/*.live >/dev/null 2>&1 || { echo "GAGAL: .nyxrec harus tetap ada tanpa .live"; exit 1; }
# rechw mati di tengah rekaman live (EPIPE): game tidak boleh mati, tidak ada .live, recmux jatuh ke jalur biasa dan rekaman tetap jadi MP4
T4=$(mktemp -d); mkdir -p $T4/.bin $T4/.update
cat > $T4/.bin/rechw <<'EOS'
#!/bin/sh
for a in "$@"; do [ "$a" = "-caps" ] && { echo "REC_HW_V2 rgb nv12"; exit 0; }; done
head -c 700000 >/dev/null; exit 3
EOS
chmod +x $T4/.bin/rechw
REC_ROOT=$T4 $T/gen | tee $T4/gen.log
grep -q "rekam live: gagal" $T4/gen.log || { echo "GAGAL: kegagalan live harus tercatat"; exit 1; }
ls $T4/.rec/*.live >/dev/null 2>&1 && { echo "GAGAL: .live tidak boleh ada saat rechw mati"; exit 1; }
$T/recmux -r $T4 -ff ffmpeg -hw $T/rechw | tee $T4/fb.log
ls $T4/videos/gen_0001.mp4 >/dev/null || { echo "GAGAL: rekaman hilang saat live gagal"; exit 1; }
# reclive_off dan REC_LIVE=0 mematikan live: tidak ada rechw yang dijalankan, .nyxrec tetap jadi MP4 lewat jalur biasa
T5=$(mktemp -d); mkdir -p $T5/.bin $T5/.update; cp $T/rechw $T5/.bin/rechw; : > $T5/.update/reclive_off
REC_ROOT=$T5 $T/gen | tee $T5/gen.log
grep -q "rekam live" $T5/gen.log && { echo "GAGAL: reclive_off harus mematikan live"; exit 1; }
rm -f $T5/.update/reclive_off; REC_LIVE=0 REC_ROOT=$T5 $T/gen | tee $T5/gen2.log
grep -q "rekam live" $T5/gen2.log && { echo "GAGAL: REC_LIVE=0 harus mematikan live"; exit 1; }
# ---- REC_EXIT_V1: game KELUAR tepat setelah STOP (1) / saat masih merekam (2) / dibunuh SIGTERM (3) dengan encoder LAMBAT: rec.h harus menunggu encode live selesai, lalu recmux hanya mengemas
gcc -O1 -g -I$D tests/rec/gen_exit.c -o $T/gen_exit -lpthread -lm
T6=$(mktemp -d); mkdir -p $T6/.bin $T6/.update
sed 's|^exec ffmpeg \(.*\)$|ffmpeg \1; sleep 2|' $T/rechw > $T6/.bin/rechw; chmod +x $T6/.bin/rechw
for m in 1 2 3; do
  rm -rf $T6/.rec $T6/videos
  if [ $m = 3 ]; then ( REC_ROOT=$T6 $T/gen_exit 2 >/dev/null & P=$!; sleep 1; kill -TERM $P; wait $P || true ) 2>/dev/null; else REC_ROOT=$T6 $T/gen_exit $m >/dev/null; fi
  ls $T6/.rec/*.live >/dev/null 2>&1 || { echo "GAGAL: keluar game mode $m: .live tidak ditulis"; exit 1; }
  $T/recmux -r $T6 -ff ffmpeg -hw $T6/.bin/rechw $T6/.rec/gen_exit_0001.nyxrec | tee $T6/x$m.log
  grep -q "sudah di-encode live" $T6/x$m.log || { echo "GAGAL: keluar game mode $m: recmux tidak memakai hasil live"; exit 1; }
  ffprobe -v error -select_streams v -show_entries stream=codec_name -of csv=p=0 $T6/videos/gen_exit_0001.mp4 | grep -q h264 || { echo "GAGAL: keluar game mode $m: bukan h264"; exit 1; }
done
# ---- REC_NOW_V1: STOP ditekan, game MASIH berjalan -> MP4 (H.264 + AAC) harus sudah ada di videos/ SEBELUM game keluar
gcc -O1 -g -I$D tests/rec/gen_exit.c -o $T/gen_exit -lpthread -lm
T7=$(mktemp -d); mkdir -p $T7/.bin $T7/.update; cp $T/recmux $T7/.bin/recmux; ln -s "$(command -v ffmpeg)" $T7/.bin/ffmpeg; cp $T/rechw $T7/.bin/rechw
( REC_ROOT=$T7 $T/gen_exit 4 >$T7/game.log 2>&1 & echo $! >$T7/pid; wait )&
sleep 1; GP=$(cat $T7/pid); OKN=0
for i in $(seq 1 60); do [ -f $T7/videos/gen_exit_0001.mp4 ] && { OKN=1; break; }; sleep 0.2; done
kill -0 $GP 2>/dev/null || { echo "GAGAL: REC_NOW: game sudah keluar sebelum MP4 ada"; exit 1; }
[ $OKN = 1 ] || { echo "GAGAL: REC_NOW: MP4 tidak muncul selagi game masih jalan"; cat $T7/game.log; exit 1; }
echo "REC_NOW: MP4 sudah ada selagi game masih jalan"; wait
ffprobe -v error -select_streams v -show_entries stream=codec_name -of csv=p=0 $T7/videos/gen_exit_0001.mp4 | grep -q h264 || { echo "GAGAL: REC_NOW bukan h264"; exit 1; }
ffprobe -v error -select_streams a -show_entries stream=codec_name -of csv=p=0 $T7/videos/gen_exit_0001.mp4 | grep -q aac || { echo "GAGAL: REC_NOW tanpa audio"; exit 1; }
[ ! -f $T7/.rec/gen_exit_0001.nyxrec ] || { echo "GAGAL: REC_NOW: .nyxrec harus dibuang"; exit 1; }
# recnow_off: alur lama (tidak mengemas sendiri)
T8=$(mktemp -d); mkdir -p $T8/.bin $T8/.update; cp $T/recmux $T8/.bin/recmux; ln -s "$(command -v ffmpeg)" $T8/.bin/ffmpeg; cp $T/rechw $T8/.bin/rechw; : > $T8/.update/recnow_off
REC_ROOT=$T8 $T/gen_exit 1 >/dev/null; sleep 2
[ ! -f $T8/videos/gen_exit_0001.mp4 ] && [ -f $T8/.rec/gen_exit_0001.nyxrec ] || { echo "GAGAL: recnow_off harus mematikan pengemasan langsung"; exit 1; }
# ---- ffmpeg KECIL tanpa demuxer s16le (seperti di perangkat: "Unknown input format: 's16le'"): MP4 tetap harus jadi, tanpa suara, di jalur live / hardware / software
REAL=$(command -v ffmpeg); T9=$(mktemp -d); mkdir -p $T9/.bin $T9/.update; cp $T/rechw $T9/.bin/rechw
cat > $T9/ffmpeg_nopcm <<EOS
#!/bin/sh
prev=""; for a in "\$@"; do [ "\$prev" = "-f" ] && [ "\$a" = s16le ] && { echo "Unknown input format: 's16le'" >&2; exit 1; }; prev=\$a; done
exec $REAL "\$@"
EOS
chmod +x $T9/ffmpeg_nopcm
REC_ROOT=$T9 $T/gen >/dev/null; cp $T9/.rec/gen_0001.nyxrec $T9/copy_hw.nyxrec; cp $T9/.rec/gen_0001.nyxrec $T9/copy_sw.nyxrec
$T/recmux -r $T9 -ff $T9/ffmpeg_nopcm -hw $T9/.bin/rechw $T9/.rec/gen_0001.nyxrec | tee $T9/a.log
grep -q "TANPA suara" $T9/a.log && [ -f $T9/videos/gen_0001.mp4 ] || { echo "GAGAL: jalur live harus menghasilkan MP4 tanpa suara"; exit 1; }
$T/recmux -r $T9 -ff $T9/ffmpeg_nopcm -hw $T9/.bin/rechw -nolive $T9/copy_hw.nyxrec | tee $T9/b.log
[ -f $T9/videos/copy_hw.mp4 ] || { echo "GAGAL: jalur hardware harus menghasilkan MP4 tanpa suara"; exit 1; }
$T/recmux -r $T9 -ff $T9/ffmpeg_nopcm -sw $T9/copy_sw.nyxrec | tee $T9/c.log
grep -q "TANPA suara" $T9/c.log && [ -f $T9/videos/copy_sw.mp4 ] || { echo "GAGAL: jalur software harus menghasilkan MP4 tanpa suara"; exit 1; }
echo "SEMUA LOLOS (hasil di $T)"
