#!/usr/bin/env python3
# USBKOMBO_V1: flashdisk + keyboard + mouse dipasang sekaligus; flashdisk hanya dibuka/ditutup (tanpa unbind).
import sys
P = "firmware/spi_link/luckfox/usbmode.sh"
s = open(P, encoding="utf-8", newline="").read()
if "USBKOMBO_V1" in s: sys.exit("sudah terpasang")
anchor = 'case "$1" in\n  status)'
if s.count(anchor) != 1: sys.exit("GAGAL, titik sisip tidak ketemu (file tidak diubah)")

blok = r'''# USBKOMBO_V1: melepas USB yang berisi mass_storage membuat RV1103 macet, jadi sekali terpasang tidak dilepas lagi.
LUN=$G/functions/mass_storage.0/lun.0
KP=$RUN/kombo.pid
ada()  { [ -e "$C/mass_storage.0" ] && [ -e "$C/hid.usb1" ]; }
setdisk() {   # 1 = buka flashdisk, 0 = tutup
  if [ "$1" = 1 ]; then
    mkimg || return 1
    [ "$(cat "$LUN/file" 2>/dev/null)" = "$IMG" ] || echo "$IMG" >"$LUN/file" || { say "drive busy"; return 1; }
    echo "msc hid keep" >"$RUN/mode"; say "drive on"
  else
    if [ -e "$LUN/forced_eject" ]; then echo 1 >"$LUN/forced_eject"; else echo "" >"$LUN/file"; fi 2>/dev/null || { say "eject on the computer first"; return 1; }
    echo "hid keep" >"$RUN/mode"; say "drive off"
  fi
}
hids() { hidfn hid.usb0 1 8 "$KBD" && hidfn hid.usb1 2 4 "$MOUSE"; }
kombo() {
  jejak "mulai kombo"
  unbind; drop
  echo 1 >"$LUN/removable"
  if add mass_storage.0 && hids && bind; then setdisk "$(cat "$RUN/want" 2>/dev/null)"
  else say "combo failed, keyboard/mouse only"; unbind; drop; hids && bind || fail "hid"; echo "hid keep" >"$RUN/mode"; fi
  rm -f "$KP"
}
case "$1" in
  kombo) kombo; exit 0 ;;
  off) ada && { setdisk 0; echo "drive off"; exit 0; } ;;
  msc|hid)
    d=0; for m in "$@"; do case $m in msc) d=1 ;; hid|keep) ;; *) d=x ;; esac; done
    if [ "$d" != x ]; then
      p=$(cat "$KP" 2>/dev/null)
      if [ -n "$p" ] && kill -0 "$p" 2>/dev/null; then
        [ $d = 1 ] && echo 1 >"$RUN/want"   # "hid keep" otomatis tidak boleh membatalkan flashdisk
        echo "still applying"
      elif ada; then setdisk $d && echo "ok (no reconnect)"
      else
        stopw; : >"$LOG"; echo $d >"$RUN/want"
        S=; command -v setsid >/dev/null 2>&1 && S=setsid
        $S sh "$0" kombo </dev/null >/dev/null 2>&1 &
        echo $! >"$KP"
        echo "applying: $* (USB reconnects; check with status)"
      fi
      exit 0
    fi ;;
esac
'''
s = s.replace(anchor, blok + anchor)
open(P, "w", encoding="utf-8", newline="").write(s)
print("OK")
