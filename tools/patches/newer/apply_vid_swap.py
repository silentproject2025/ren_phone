#!/usr/bin/env python3
# VID_SWAP_V1: aktifkan swap 128 MB di SD otomatis tiap Luckfox menyala (supaya ffmpeg tidak dibunuh OOM saat memutar video).
# - File swap: <folder SD>/swapfile (dibuat sekali di latar belakang; kalau sudah ada, dipakai ulang).
# - Hanya jalan kalau SD ter-mount dan ruang kosong >= 256 MB. Gagal = diam saja, tidak mengganggu daemon.
# Jalankan dari root repo ren_phone:  python3 apply_vid_swap.py
import sys, os
F = "firmware/spi_link/luckfox/updater.sh"
if not os.path.isfile(F):
    sys.exit("Jalankan dari root repo ren_phone.")
s = open(F, encoding="utf-8", newline="").read()
if "VID_SWAP_V1" in s:
    sys.exit("Patch sudah terpasang.")
nl = "\r\n" if "\r\n" in s else "\n"

def rep(old, new):
    global s
    old, new = old.replace("\n", nl), new.replace("\n", nl)
    if s.count(old) != 1:
        sys.exit("Tidak cocok (ditemukan %d kali):\n%s" % (s.count(old), old[:200]))
    s = s.replace(old, new)

rep('''trap 'kdoom; halt_d; exit 0' TERM INT
''', '''# VID_SWAP_V1: swap 128 MB di SD, diaktifkan di latar belakang (pembuatan pertama ~1 menit; berikutnya langsung).
swapup() {
  grep -q " $SDDIR " "$MOUNTS" 2>/dev/null || return
  sf=$SDDIR/swapfile
  (
    grep -q "$sf" /proc/swaps 2>/dev/null && exit 0
    if [ ! -f "$sf" ]; then
      [ "$(freekb "$SDDIR")" -ge 262144 ] 2>/dev/null || exit 0
      { dd if=/dev/zero of="$sf.tmp" bs=1M count=128 && mkswap "$sf.tmp" && mv "$sf.tmp" "$sf"; } >/dev/null 2>&1 || { rm -f "$sf.tmp"; exit 0; }
    fi
    swapon "$sf" >/dev/null 2>&1 && echo "swap: aktif 128 MB di $sf" >>"$LOG"
  ) &
}
trap 'kdoom; halt_d; exit 0' TERM INT
''')
rep('''start_d; vers
if [ -f "$SELF.trial" ]; then''', '''start_d; vers
swapup
if [ -f "$SELF.trial" ]; then''')

open(F, "w", encoding="utf-8", newline="").write(s)
print("OK: %s diubah (VID_SWAP_V1)." % F)
