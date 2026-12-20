#!/bin/sh
# NYXWW_MODEL_V1: updater memasang nyxww_emb_h24c.rknn sebagai nyxww_emb.rknn (di sebelah nyxww.bin) hanya bila perlu. Pakai: sh tests/splink/test_wwmodel.sh
L=$(cd "$(dirname "$0")/../.." && pwd)/firmware/spi_link/luckfox
T=$(mktemp -d)
export BASE=$T ROOT=$T/accretion LOG=$T/log PIDF=$T/pid TICK=1 TRIES=5 WAIT=10
fake() { printf '#!/bin/sh\n# %s\nexec sleep 60\n' "$2" >"$1"; chmod +x "$1"; }
die() { echo "GAGAL: $*"; stop; rm -rf "$T"; exit 1; }
boot() { sh "$L/S99splfsd" run & P=$!; sleep 3; }
stop() { kill $P 2>/dev/null; kill "$(cat "$PIDF" 2>/dev/null)" 2>/dev/null; wait $P 2>/dev/null; }
cp "$L/updater.sh" "$T/updater.sh"; fake "$T/splfsd" v1; echo "-g 54" >"$T/splfsd.conf"
mkdir -p "$ROOT"; printf 'H24C-MODEL' >"$ROOT/nyxww_emb_h24c.rknn"; printf 'MODEL-LAMA' >"$ROOT/nyxww_emb.rknn"
# 1. tanpa nyxww.bin: tidak ada yang dipasang
boot; stop
[ "$(cat "$ROOT/nyxww_emb.rknn")" = MODEL-LAMA ] || die "model dipasang padahal nyxww.bin tidak ada"
[ ! -f "$ROOT/nyxww_emb_asli.rknn" ] || die "cadangan dibuat padahal tidak ada yang dipasang"
# 2. ada nyxww.bin: terpasang, model lama dicadangkan, tidak ada sisa .tmp
: >"$ROOT/nyxww.bin"; boot; stop
[ "$(cat "$ROOT/nyxww_emb.rknn")" = H24C-MODEL ] || die "model h24c tidak terpasang"
[ "$(cat "$ROOT/nyxww_emb_asli.rknn")" = MODEL-LAMA ] || die "model lama tidak dicadangkan"
[ ! -f "$ROOT/nyxww_emb.rknn.tmp" ] || die "sisa .tmp"
grep -q "model NPU wake word dipasang" "$LOG" || die "tidak ada catatan di log"
# 3. boot kedua: file tidak disentuh (inode dan waktu sama), cadangan tidak ditimpa
A="$(stat -c '%i %Y' "$ROOT/nyxww_emb.rknn") $(stat -c '%i %Y' "$ROOT/nyxww_emb_asli.rknn")"
sleep 2; boot; stop
B="$(stat -c '%i %Y' "$ROOT/nyxww_emb.rknn") $(stat -c '%i %Y' "$ROOT/nyxww_emb_asli.rknn")"
[ "$A" = "$B" ] || die "boot kedua menulis ulang model: $A -> $B"
# 4. model h24c diganti versi baru: terpasang lagi, cadangan asli tetap yang pertama
printf 'H24C-BARU' >"$ROOT/nyxww_emb_h24c.rknn"; boot; stop
[ "$(cat "$ROOT/nyxww_emb.rknn")" = H24C-BARU ] || die "model baru tidak terpasang"
[ "$(cat "$ROOT/nyxww_emb_asli.rknn")" = MODEL-LAMA ] || die "cadangan asli tertimpa"
# 5. tanpa model lama sama sekali: terpasang, tanpa cadangan
rm -f "$ROOT/nyxww_emb.rknn" "$ROOT/nyxww_emb_asli.rknn"; boot; stop
[ "$(cat "$ROOT/nyxww_emb.rknn")" = H24C-BARU ] || die "tidak terpasang saat model lama tidak ada"
[ ! -f "$ROOT/nyxww_emb_asli.rknn" ] || die "cadangan dari file yang tidak ada"
rm -rf "$T"; echo LULUS
