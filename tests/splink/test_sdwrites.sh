#!/bin/sh
# SDWRITE_V1: boot kedua tidak boleh menulis ulang file status di /.update (isinya sama). Pakai: sh tests/splink/test_sdwrites.sh
L=$(cd "$(dirname "$0")/../.." && pwd)/firmware/spi_link/luckfox
T=$(mktemp -d)
export BASE=$T ROOT=$T/accretion LOG=$T/log PIDF=$T/pid TICK=1 TRIES=5 WAIT=10
UP=$ROOT/.update
fake() { printf '#!/bin/sh\n# %s\nexec sleep 60\n' "$2" >"$1"; chmod +x "$1"; }
cp "$L/updater.sh" "$T/updater.sh"; fake "$T/splfsd" v1; fake "$T/doom" d1; fake "$T/wpprep" "GALEDIT_V2 WPPAL_V1 VIDTH_V1 GALRGA_V1"
echo "-g 54" >"$T/splfsd.conf"
boot() { sh "$L/S99splfsd" run & P=$!; sleep 3; }
stop() { kill $P; kill "$(cat "$PIDF")" 2>/dev/null; wait $P 2>/dev/null; }
snap() { ( cd "$UP" && for f in ver.* *.ok; do [ -f "$f" ] && echo "$f $(stat -c '%i %Y' "$f") $(cat "$f")"; done ) | sort; }
boot; A=$(snap); stop
[ -n "$A" ] || { echo "GAGAL: tidak ada file status setelah boot pertama"; exit 1; }
sleep 2
boot; B=$(snap); stop
[ "$A" = "$B" ] || { echo "GAGAL: boot kedua menyentuh file status"; echo "$A" >$T/a; echo "$B" >$T/b; diff $T/a $T/b; exit 1; }
# isi berubah -> harus ditulis
echo "salah" >"$UP/ver.splfsd"; sleep 1; boot; C=$(cat "$UP/ver.splfsd"); stop
[ "$C" != "salah" ] || { echo "GAGAL: ver.splfsd tidak diperbarui saat isinya beda"; exit 1; }
echo "LULUS ($(echo "$A" | wc -l) file status tidak disentuh di boot kedua)"
rm -rf "$T"
