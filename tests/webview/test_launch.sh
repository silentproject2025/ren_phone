#!/bin/sh
# WEB_LFX_V1: updater.sh menjalankan webview (bukan mc) bila ada $UP/WEBTEST + .bin/webview. Pakai: sh tests/webview/test_launch.sh
L=$(cd "$(dirname "$0")/../.." && pwd)/firmware/spi_link/luckfox
T=$(mktemp -d)
export BASE=$T ROOT=$T/accretion LOG=$T/log PIDF=$T/pid TICK=1 TRIES=5 WAIT=10
UP=$ROOT/.update
fake() { printf '#!/bin/sh\n# %s\nexec sleep 60\n' "$2" >"$1"; chmod +x "$1"; }
rec()  { printf '#!/bin/sh\necho "%s $*" >>%s/calls\n' "$2" "$T" >"$1"; chmod +x "$1"; }
die()  { echo "GAGAL: $*"; kill $P 2>/dev/null; kill "$(cat "$PIDF" 2>/dev/null)" 2>/dev/null; echo "--- calls:"; cat "$T/calls" 2>/dev/null; echo "--- log:"; tail -5 "$LOG" 2>/dev/null; exit 1; }
waitcall() { n=0; while [ $n -lt 12 ]; do grep -q "$1" "$T/calls" 2>/dev/null && return 0; sleep 1; n=$((n+1)); done; die "tidak pernah dipanggil: $1"; }
cp "$L/updater.sh" "$T/updater.sh"; fake "$T/splfsd" v1; fake "$T/doom" d1; echo "-g 54" >"$T/splfsd.conf"
mkdir -p "$ROOT/.bin"; rec "$ROOT/.bin/mc" mc; rec "$ROOT/.bin/webview" webview
sh "$L/S99splfsd" run & P=$!; sleep 3
echo 2 >"$UP/MC";            waitcall "^mc -scale 2 -hs 54"
sleep 2; echo ".web/x.html" >"$UP/WEBTEST"
echo 2 >"$UP/MC";            waitcall "^webview -f .web/x.html -hs 54"
grep -c "^mc " "$T/calls" | grep -q '^1$' || die "mc dijalankan lagi saat WEBTEST aktif"
sleep 2; : >"$UP/WEBTEST"
echo 2 >"$UP/MC";            waitcall "^webview -f .web/test.html -hs 54"
sleep 2; rm -f "$UP/WEBTEST"
echo 1 >"$UP/MC";            waitcall "^mc -scale 1 -hs 54"
kill $P; kill "$(cat "$PIDF")" 2>/dev/null; wait $P 2>/dev/null
echo "LULUS (mc <-> webview lewat WEBTEST)"; rm -rf "$T"
