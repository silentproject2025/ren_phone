#!/bin/sh
# Tes PC untuk wake word Luckfox. Pakai:  NYXWW_BIN=/path/nyxww.bin tests/nyxww/run.sh [file.wav]
# Tanpa NYXWW_BIN tes dilewati (model hey_nyx milik pengguna, tidak ada di repo).
set -e
cd "$(dirname "$0")/../.."
L=firmware/spi_link/luckfox
[ -n "$NYXWW_BIN" ] && [ -f "$NYXWW_BIN" ] || { echo "SKIP: set NYXWW_BIN=/path/nyxww.bin"; exit 0; }
WAV=${1:-}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cp "$NYXWW_BIN" "$T/nyxww.bin"
if [ -z "$WAV" ]; then   # tanpa wav: 3 dtk noise buatan
  python3 - "$T/n.wav" <<'PY'
import sys,wave,random,struct
w=wave.open(sys.argv[1],'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(16000)
random.seed(1); w.writeframes(b''.join(struct.pack('<h',int(random.gauss(0,700))) for _ in range(48000))); w.close()
PY
  WAV="$T/n.wav"
fi
gcc -O2 -Wall -Wextra -DLFX_WW_V1 -I"$L" -o "$T/t" tests/nyxww/test_ww_rpc.c "$L/nyxww.c" -lm -lpthread
"$T/t" "$T" "$WAV"
