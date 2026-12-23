#!/usr/bin/env python3
"""SDWRITE_V1 -- berhenti menimpa file status kecil di kartu SD tiap boot (penyebab FAT rusak -> kartu jadi read-only).
Jalankan dari akar repo ren_phone:  python3 apply_fix_sdwrites.py     (aman dijalankan dua kali)
  firmware/spi_link/luckfox/updater.sh   galcap/editcap/palcap/vidcap/vers menulis file HANYA bila isinya berubah
  tests/splink/test_sdwrites.sh          tes: boot kedua tidak menyentuh file di /.update"""
import os, sys
ROOT = os.getcwd(); U = 'firmware/spi_link/luckfox/updater.sh'
def rd(p):
    with open(os.path.join(ROOT, p), encoding='utf-8') as f: return f.read()
def wr(p, s, mode=None):
    with open(os.path.join(ROOT, p), 'w', encoding='utf-8', newline='\n') as f: f.write(s)
    if mode: os.chmod(os.path.join(ROOT, p), mode)
if not os.path.exists(os.path.join(ROOT, U)): sys.exit('jalankan dari akar repo ren_phone')
s = rd(U)
if 'SDWRITE_V1' in s: sys.exit('sudah diterapkan. Tidak ada yang diubah.')
def sub(s, old, new, what):
    if s.count(old) != 1: sys.exit(f'GAGAL ({what}): jangkar ditemukan {s.count(old)}x, harusnya 1x. Tidak ada yang diubah.')
    return s.replace(old, new)
s = sub(s, "sha()     { sha256sum \"$1\" | cut -d' ' -f1; }\n",
 "sha()     { sha256sum \"$1\" | cut -d' ' -f1; }\n"
 "# SDWRITE_V1: tulis file status HANYA bila isinya berubah. Menimpa file kecil yang sama di kartu FAT tiap boot (potong + alokasi cluster)\n"
 "# merusak tabel FAT bila daya putus di tengah (chkdsk: \"first allocation unit is not valid\"), lalu kartu jadi read-only di boot berikutnya.\n"
 "put()     { [ \"$(cat \"$1\" 2>/dev/null)\" = \"$2\" ] || printf '%s\\n' \"$2\" >\"$1\"; }\n", 'put')
s = sub(s, 'then echo 1 >"$UP/gal.ok"; else', 'then put "$UP/gal.ok" 1; else', 'gal')
s = sub(s, 'then echo 2 >"$UP/edit.ok"; else', 'then put "$UP/edit.ok" 2; else', 'edit')
s = sub(s, 'then echo 1 >"$UP/pal.ok"; else', 'then put "$UP/pal.ok" 1; else', 'pal')
s = sub(s, 'then echo 1 >"$UP/vid.ok"; else', 'then put "$UP/vid.ok" 1; else', 'vid')
s = sub(s, 'if [ -f "$f" ]; then sha "$f" >"$UP/ver.$n"; else', 'if [ -f "$f" ]; then put "$UP/ver.$n" "$(sha "$f")"; else', 'vers')
wr(U, s)
wr('tests/splink/test_sdwrites.sh', r'''#!/bin/sh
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
''', 0o755)
print('OK. Commit + push, build release-luckfox, "Update Luckfox" di HP.')
