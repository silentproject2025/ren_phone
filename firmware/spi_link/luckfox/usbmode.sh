#!/bin/sh
# USBMODE_V1: tambah fungsi USB (flashdisk/keyboard/mouse/jaringan) di samping ADB. Hanya runtime; reboot = normal lagi.
# Pakai: usbmode.sh [msc] [hid] [net] | off | status | test
G=${G:-/sys/kernel/config/usb_gadget/rockchip}; UDCDIR=${UDCDIR:-/sys/class/udc}
RUN=${RUN:-/tmp/usbmode}; SD=${SD:-/mnt/sdcard}; IMG=${IMG:-$SD/usbdisk.img}; MB=${MB:-64}
IDLE=${IDLE:-30}; LOG=$RUN/log
mkdir -p "$RUN"
C=$(ls -d "$G"/configs/* 2>/dev/null | head -n 1)
udc()   { ls "$UDCDIR" 2>/dev/null | head -n 1; }
ustate(){ cat "$UDCDIR/$(udc)/state" 2>/dev/null; }
say()   { echo "$*" >>"$LOG"; }
jejak() { echo "$(cut -d' ' -f1 /proc/uptime) $*" >>"${TRACE:-/userdata/usb.trace}"; sync; }   # USBJEJAK_V1
unbind(){ jejak unbind; echo "" >"$G/UDC" 2>/dev/null; sleep 1; jejak unbind-ok; }
bind()  { jejak bind; udc >"$G/UDC" 2>/dev/null; r=$?; jejak "bind-ok $r"; return $r; }
drop()  {   # lepas hanya link yang kita buat
  jejak unlink
  [ -f "$RUN/added" ] && while read -r l; do rm -f "$C/$l"; done <"$RUN/added"
  rm -f "$RUN/added"
  jejak kosongkan-lun
  [ -e "$G/functions/mass_storage.0/lun.0/file" ] && echo "" >"$G/functions/mass_storage.0/lun.0/file" 2>/dev/null
  jejak drop-ok
}
add()   { ln -s "$G/functions/$1" "$C/$1" && echo "$1" >>"$RUN/added"; }
hidfn() {   # $1=nama $2=protocol $3=panjang report $4=descriptor
  d=$G/functions/$1; mkdir -p "$d" || return 1
  echo "$2" >"$d/protocol"; echo 1 >"$d/subclass"; echo "$3" >"$d/report_length"; printf "$4" >"$d/report_desc"
  add "$1"
}
KBD='\x05\x01\x09\x06\xa1\x01\x05\x07\x19\xe0\x29\xe7\x15\x00\x25\x01\x75\x01\x95\x08\x81\x02\x95\x01\x75\x08\x81\x03\x95\x05\x75\x01\x05\x08\x19\x01\x29\x05\x91\x02\x95\x01\x75\x03\x91\x03\x95\x06\x75\x08\x15\x00\x25\x65\x05\x07\x19\x00\x29\x65\x81\x00\xc0'
MOUSE='\x05\x01\x09\x02\xa1\x01\x09\x01\xa1\x00\x05\x09\x19\x01\x29\x03\x15\x00\x25\x01\x95\x03\x75\x01\x81\x02\x95\x01\x75\x05\x81\x03\x05\x01\x09\x30\x09\x31\x09\x38\x15\x81\x25\x7f\x75\x08\x95\x03\x81\x06\xc0\xc0'
# USBAUTO_V1: tanpa VBUS, state tetap "configured" walau dicabut. Tanpa komputer, kiriman HID macet; itu penandanya.
HIDG=${HIDG:-/dev/hidg1}
probe() {
  [ -e "$HIDG" ] || return 0
  ( for i in 1 2 3; do printf '\0\0\0\0' >"$HIDG" || exit 1; done ) >/dev/null 2>&1 & q=$!
  sleep 1
  if kill -0 $q 2>/dev/null; then kill -9 $q 2>/dev/null; wait $q 2>/dev/null; return 1; fi
  wait $q
}
mkimg() {
  [ -f "$IMG" ] && return 0
  [ -d "$SD" ] && { [ -n "$NOMOUNTCHK" ] || grep -q " $SD " /proc/mounts; } || { say "no SD card"; return 1; }
  say "creating ${MB} MB disk image..."
  dd if=/dev/zero of="$IMG.tmp" bs=1M count="$MB" 2>/dev/null || { rm -f "$IMG.tmp"; say "SD full?"; return 1; }
  if command -v mkfs.vfat >/dev/null 2>&1; then mkfs.vfat "$IMG.tmp" >/dev/null 2>&1
  else say "no mkfs.vfat: format the drive once on the laptop"; fi
  mv "$IMG.tmp" "$IMG"
}
stopw() { p=$(cat "$RUN/pid" 2>/dev/null); rm -f "$RUN/pid"; [ -n "$p" ] && [ "$p" != $$ ] && kill "$p" 2>/dev/null; }
off()   { unbind; drop; bind; echo adb >"$RUN/mode"; say "ADB only"; }
fail()  { say "FAILED: $*"; off; rm -f "$RUN/pid"; exit 1; }
work()  {   # $@ = msc hid net
  echo $$ >"$RUN/pid"
  case " $* " in *" msc "*) mkimg || fail "disk image" ;; esac
  jejak "mulai $*"
  unbind; drop
  for m in "$@"; do
    case $m in
      keep) ;;                                    # USBPOP_V1: tanpa mati otomatis
      msc) echo 0 >"$G/functions/mass_storage.0/stall"   # USBSTALL_V1
      echo 1 >"$G/functions/mass_storage.0/lun.0/removable"
           echo "$IMG" >"$G/functions/mass_storage.0/lun.0/file" && add mass_storage.0 || fail msc ;;
      hid) hidfn hid.usb0 1 8 "$KBD" && hidfn hid.usb1 2 4 "$MOUSE" || fail hid ;;
      net) add rndis.gs0 || fail net ;;
    esac
  done
  case " $* " in *" hid "*|*" net "*) ;; *) hidfn hid.usb1 2 4 "$MOUSE" || say "no auto-off probe" ;; esac
  bind || fail "bind (too many functions?)"
  echo "$*" >"$RUN/mode"; say "active: adb $*"
  case " $* " in *" net "*) sleep 1; ifconfig usb0 192.168.77.1 netmask 255.255.255.0 up 2>/dev/null ;; esac
  n=0
  while [ "$(cat "$RUN/pid" 2>/dev/null)" = $$ ]; do
    sleep 2
    case " $* " in *" keep "*) continue ;; esac
    if [ "$(ustate)" = configured ] && probe; then n=0; else n=$((n+3)); fi
    [ $n -ge "$IDLE" ] && { say "no computer for ${IDLE}s"; off; rm -f "$RUN/pid"; break; }
  done
}
[ -n "$C" ] && [ -n "$(udc)" ] || { echo "USB gadget not found"; exit 1; }
# USBKOMBO_V1: melepas USB yang berisi mass_storage membuat RV1103 macet, jadi sekali terpasang tidak dilepas lagi.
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
  echo 0 >"$G/functions/mass_storage.0/stall"   # USBSTALL_V1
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
case "$1" in
  status) echo "mode: $(cat "$RUN/mode" 2>/dev/null || echo adb)"; echo "usb: $(ustate)"; tail -n 8 "$LOG" 2>/dev/null ;;
  off) stopw; off; echo "ADB only" ;;
  test)
    [ -e /dev/hidg0 ] && [ "$(ustate)" = configured ] || { echo "enable keyboard and plug in first"; exit 1; }
    printf '\0\0\4\0\0\0\0\0' >/dev/hidg0; printf '\0\0\0\0\0\0\0\0' >/dev/hidg0
    [ -e /dev/hidg1 ] && printf '\0\062\0\0' >/dev/hidg1
    echo "sent: letter a + mouse move" ;;
  run) shift; work "$@" ;;
  msc|hid|net)
    for m in "$@"; do case $m in msc|hid|net|keep) ;; *) echo "unknown: $m"; exit 1 ;; esac; done
    stopw; : >"$LOG"
    S=; command -v setsid >/dev/null 2>&1 && S=setsid
    $S sh "$0" run "$@" </dev/null >/dev/null 2>&1 &
    echo "applying: $* (USB reconnects; check with status)" ;;
  *) echo "usage: usbmode.sh [msc] [hid] [net] | off | status | test" ;;
esac
