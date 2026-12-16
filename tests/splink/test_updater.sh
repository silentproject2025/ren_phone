#!/bin/sh
# Tes launcher + updater dengan daemon tiruan.  Pakai: sh tests/splink/test_updater.sh
L=$(cd "$(dirname "$0")/../.." && pwd)/firmware/spi_link/luckfox
T=$(mktemp -d)
export BASE=$T ROOT=$T/accretion LOG=$T/log PIDF=$T/pid TICK=1 TRIES=5 WAIT=10
UP=$ROOT/.update
fake() { printf '#!/bin/sh\n# %s\nexec sleep 60\n' "$2" >"$1"; chmod +x "$1"; }
sha()  { sha256sum "$1" | cut -d' ' -f1; }
die()  { echo "GAGAL: $*"; kill $P; kill "$(cat "$PIDF")"; exit 1; }
waitfor() { n=0; while [ $n -lt 25 ]; do grep -q "^$1" "$UP/state" 2>/dev/null && return 0; sleep 1; n=$((n+1)); done; die "tidak pernah: $1"; }
push() { rm -f "$UP/state"; H=${3:-$(sha "$T/new")}; cp "$T/new" "$UP/$1.new"; echo "$1 $H" >"$UP/READY"; }
good() { push "$1"; [ "$2" = doom ] || { waitfor trial; echo "$H" >"$UP/ok"; }; waitfor "ok $1"; }
boot() { sh "$L/S99splfsd" run & P=$!; sleep 3; }
stop() { kill $P; kill "$(cat "$PIDF")"; wait $P 2>/dev/null; }

cp "$L/updater.sh" "$T/updater.sh"; fake "$T/splfsd" v1; boot
fake "$T/new" v2; push splfsd x salah; waitfor badhash; grep -q v1 "$T/splfsd" || die badhash
good splfsd; grep -q v2 "$T/splfsd" || die "splfsd v2"
fake "$T/new" v3; push splfsd; waitfor rollback; grep -q v2 "$T/splfsd" || die "rollback splfsd"
echo "-g 99" >"$T/new"; push conf; waitfor rollback; grep -q 54 "$T/splfsd.conf" || die "rollback conf"
fake "$T/new" doom1; good doom doom; grep -q doom1 "$T/doom" || die doom
{ cat "$L/updater.sh"; echo "# v2"; } >"$T/new"; good updater; grep -q "# v2" "$T/updater.sh" || die "updater v2"
for badscript in 'exit 1' 'exec sleep 60'; do
  echo "$badscript" >"$T/new"; push updater; waitfor rollback; grep -q "# v2" "$T/updater.sh" || die "rollback updater"
  sleep 2
done
fake "$T/new" v4; good splfsd                # masih sehat setelah rollback
# DOOM_PLAY_V1: ESP32 menulis PLAY -> daemon file berhenti, doom jalan dengan argumen benar, daemon kembali
printf '#!/bin/sh\necho "$@" >"%s/doom.args"\nsleep 3\n' "$T" >"$T/doom"; chmod +x "$T/doom"
echo "-g 54 -a 55 -s 20000000" >"$T/splfsd.conf"
touch "$ROOT/doom1.wad"
n=0; while [ ! -f "$UP/play.ok" ] && [ $n -lt 10 ]; do sleep 1; n=$((n+1)); done
[ -f "$UP/play.ok" ] || die "play.ok tidak muncul"
rm -f "$UP/state"; echo doom1.wad >"$UP/PLAY"; waitfor playing
grep -q -- "-iwad $ROOT/doom1.wad -hs 54 -spihz 20000000" "$T/doom.args" || die "argumen doom: $(cat "$T/doom.args")"
waitfor play-ended
[ ! -f "$UP/PLAY" ] || die "PLAY tidak dihapus"
rm -f "$UP/state"; echo '../x;rm' >"$UP/PLAY"; waitfor playerr
rm -f "$UP/state"; echo nope.wad >"$UP/PLAY"; waitfor playerr
# VID_LFX_V1: ESP32 menulis MP4 (path video + detik mulai) -> daemon berhenti, vid jalan dengan argumen benar, daemon kembali
mkdir -p "$ROOT/.bin"; printf '#!/bin/sh\necho "$@" >"%s/vid.args"\nsleep 2\n' "$T" >"$ROOT/.bin/vid"; printf '#!/bin/sh\nexit 0\n' >"$ROOT/.bin/ffmpeg"; chmod +x "$ROOT/.bin/vid" "$ROOT/.bin/ffmpeg"
touch "$ROOT/film.mp4"; n=0; while [ ! -f "$UP/mp4.ok" ] && [ $n -lt 10 ]; do sleep 1; n=$((n+1)); done
[ -f "$UP/mp4.ok" ] || die "mp4.ok tidak muncul"
rm -f "$UP/state"; printf 'film.mp4\n30\n' >"$UP/MP4"; waitfor playing
grep -q -- "-f $ROOT/film.mp4 -ff $ROOT/.bin/ffmpeg -ss 30 -hs 54 -spihz 20000000" "$T/vid.args" || die "argumen vid: $(cat "$T/vid.args")"
waitfor play-ended; [ ! -f "$UP/MP4" ] || die "MP4 tidak dihapus"
rm -f "$UP/state"; printf '../x;rm\n' >"$UP/MP4"; waitfor playerr
rm -f "$UP/state"; printf 'a b.mp4\n' >"$UP/MP4"; waitfor playerr
rm -f "$UP/state"; printf 'nope.mp4\n' >"$UP/MP4"; waitfor playerr
# NOEXEC_SD_V1: program di .bin TANPA izin eksekusi (seperti SD FAT) tetap dianggap siap (emu.ok) dan dijalankan lewat salinan di /tmp
printf '#!/bin/sh\necho "$@" >"%s/emu.args"\nsleep 2\n' "$T" >"$ROOT/.bin/emunes"; chmod -x "$ROOT/.bin/emunes"; touch "$ROOT/game.nes"
n=0; while [ ! -f "$UP/emu.ok" ] && [ $n -lt 10 ]; do sleep 1; n=$((n+1)); done
[ -f "$UP/emu.ok" ] || die "emu.ok tidak muncul untuk emunes tanpa izin eksekusi"
rm -f "$UP/state"; printf 'nes\ngame.nes\n' >"$UP/EMU"; waitfor playing
grep -q -- "-rom $ROOT/game.nes -hs 54 -spihz 20000000" "$T/emu.args" || die "argumen emu: $(cat "$T/emu.args" 2>/dev/null)"
waitfor play-ended
# WPPREP_V1: wpprep terpasang lewat OTA (tanpa uji coba, seperti doom); ESP32 menulis WPPREP -> jalan sekali di latar dgn argumen benar
printf '#!/bin/sh\necho "$@" >>"%s/wpp.args"\nsleep 4\n' "$T" >"$T/new"; good wpprep doom; [ -x "$T/wpprep" ] || die "wpprep tidak terpasang"
n=0; while [ ! -f "$UP/wpp.ok" ] && [ $n -lt 10 ]; do sleep 1; n=$((n+1)); done
[ -f "$UP/wpp.ok" ] || die "wpp.ok tidak muncul"
echo "480 320" >"$UP/WPPREP"; n=0; while [ ! -f "$T/wpp.args" ] && [ $n -lt 10 ]; do sleep 1; n=$((n+1)); done
grep -q -- "-r $ROOT -w 480 -h 320" "$T/wpp.args" || die "argumen wpprep: $(cat "$T/wpp.args" 2>/dev/null)"
[ -f "$UP/wpp.run" ] || die "kunci wpp.run tidak ada saat wpprep jalan"
echo "480 320" >"$UP/WPPREP"; sleep 2                      # permintaan kedua saat masih jalan: dibuang, tidak menjalankan dua proses
[ ! -f "$UP/WPPREP" ] || die "WPPREP tidak dihapus"
[ "$(wc -l <"$T/wpp.args")" = 1 ] || die "wpprep jalan dua kali sekaligus"
n=0; while [ -f "$UP/wpp.run" ] && [ $n -lt 12 ]; do sleep 1; n=$((n+1)); done
[ ! -f "$UP/wpp.run" ] || die "wpp.run tidak dilepas"
echo '48x 320' >"$UP/WPPREP"; sleep 3                       # ukuran tak valid ditolak
[ "$(wc -l <"$T/wpp.args")" = 1 ] || die "ukuran tak valid seharusnya ditolak"
fake "$T/new" v5; good splfsd                # daemon file hidup lagi dan updater tetap sehat
# AUTOFREE_V1: ruang cukup -> program lama dibiarkan; ruang kurang -> dihapus; splfsd tidak pernah dihapus
freeq() { echo "$1" >"$UP/FREE"; n=0; while [ -f "$UP/FREE" ] && [ $n -lt 10 ]; do sleep 1; n=$((n+1)); done; [ ! -f "$UP/FREE" ] || die "FREE tidak diproses"; }
freeq "wpprep 1000"; [ -f "$T/wpprep" ] || die "wpprep dihapus padahal ruang cukup"
freeq "splfsd 999999999999"; [ -f "$T/splfsd" ] || die "splfsd tidak boleh dihapus"
freeq "wpprep 999999999999"; [ ! -f "$T/wpprep" ] || die "wpprep lama seharusnya dihapus"
[ ! -f "$UP/ver.wpprep" ] || die "ver.wpprep seharusnya hilang"
stop
fake "$T/splfsd" rusak; fake "$T/splfsd.old" v4; echo x >"$T/splfsd.trial"
echo rusak >"$T/updater.sh"; cp "$L/updater.sh" "$T/updater.sh.old"; echo x >"$T/updater.sh.trial"; boot
grep -q v4 "$T/splfsd" || die "pemulihan boot splfsd"
cmp -s "$L/updater.sh" "$T/updater.sh" || die "pemulihan boot updater"
sh "$L/S99splfsd" stop; sleep 3; kill -0 "$(cat "$PIDF")" 2>/dev/null && die "stop tidak mematikan updater"
rm -rf "$T"; echo LULUS
