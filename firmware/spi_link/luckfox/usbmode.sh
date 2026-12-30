#!/bin/sh
# USBMODE_V1: tambah fungsi USB (flashdisk/keyboard/mouse/jaringan) di samping ADB. Hanya runtime; reboot = normal lagi.
# Pakai: usbmode.sh [msc] [hid] [net] | off | status | test
G=${G:-/sys/kernel/config/usb_gadget/rockchip}; UDCDIR=${UDCDIR:-/sys/class/udc}
RUN=${RUN:-/tmp/usbmode}; SD=${SD:-/mnt/sdcard}; IMG=${IMG:-$SD/usbdisk.img}; MB=${MB:-64}
LOG=$RUN/log
mkdir -p "$RUN"
C=$(ls -d "$G"/configs/* 2>/dev/null | head -n 1)
udc()   { ls "$UDCDIR" 2>/dev/null | head -n 1; }
ustate(){ cat "$UDCDIR/$(udc)/state" 2>/dev/null; }
say()   { echo "$*" >>"$LOG"; }
jejak() { echo "$(cut -d' ' -f1 /proc/uptime) $*" >>"${TRACE:-/userdata/usb.trace}"; sync; }   # USBJEJAK_V1
unbind(){ jejak unbind; echo "" >"$G/UDC" 2>/dev/null; sleep 1; jejak unbind-ok; }
bind()  { jejak bind; udc >"$G/UDC" 2>/dev/null; r=$?; jejak "bind-ok $r"; return $r; }
add()   { [ -e "$C/$1" ] || ln -s "$G/functions/$1" "$C/$1"; }
hidfn() {   # $1=nama $2=protocol $3=panjang report $4=descriptor
  d=$G/functions/$1; mkdir -p "$d" || return 1
  echo "$2" >"$d/protocol"; echo 1 >"$d/subclass"; echo "$3" >"$d/report_length"; printf "$4" >"$d/report_desc"
  add "$1"
}
KBD='\x05\x01\x09\x06\xa1\x01\x05\x07\x19\xe0\x29\xe7\x15\x00\x25\x01\x75\x01\x95\x08\x81\x02\x95\x01\x75\x08\x81\x03\x95\x05\x75\x01\x05\x08\x19\x01\x29\x05\x91\x02\x95\x01\x75\x03\x91\x03\x95\x06\x75\x08\x15\x00\x25\x65\x05\x07\x19\x00\x29\x65\x81\x00\xc0'
MOUSE='\x05\x01\x09\x02\xa1\x01\x09\x01\xa1\x00\x05\x09\x19\x01\x29\x03\x15\x00\x25\x01\x95\x03\x75\x01\x81\x02\x95\x01\x75\x05\x81\x03\x05\x01\x09\x30\x09\x31\x09\x38\x15\x81\x25\x7f\x75\x08\x95\x03\x81\x06\xc0\xc0'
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
# USBKOMBO_V2: gadget dipasang SEKALI (flashdisk kosong + keyboard + mouse). Flashdisk on/off = isi/kosongkan lun, TANPA unbind.
M=$G/functions/mass_storage.0
ready() { [ -e "$C/mass_storage.0" ] && [ -e "$C/hid.usb0" ] && [ -e "$C/hid.usb1" ] && [ -n "$(cat "$G/UDC" 2>/dev/null | tr -d '\n')" ]; }
eject() {
  jejak eject
  [ -e "$M/lun.0/file" ] || return 0
  [ -e "$M/lun.0/forced_eject" ] && echo 1 >"$M/lun.0/forced_eject" 2>/dev/null
  if echo "" >"$M/lun.0/file" 2>/dev/null; then jejak eject-ok; else jejak eject-gagal; say "eject on the computer first"; return 1; fi
}
setup() {
  ready && return 0
  unbind
  rm -f "$C/mass_storage.0" "$C/hid.usb0" "$C/hid.usb1"
  [ -e "$M/lun.0/file" ] && echo "" >"$M/lun.0/file" 2>/dev/null
  echo 0 >"$M/stall"; echo 1 >"$M/lun.0/removable"   # USBSTALL_V1
  add mass_storage.0 && hidfn hid.usb0 1 8 "$KBD" && hidfn hid.usb1 2 4 "$MOUSE" || { bind; say "FAILED: setup"; return 1; }
  bind || { rm -f "$C/mass_storage.0" "$C/hid.usb0" "$C/hid.usb1"; bind; say "FAILED: bind"; return 1; }
}
work()  {   # $@ = msc hid net
  echo $$ >"$RUN/pid"
  jejak "mulai $*"
  setup || exit 1
  case " $* " in
    *" msc "*) mkimg && echo "$IMG" >"$M/lun.0/file" && jejak isi-lun || { say "FAILED: disk image"; exit 1; } ;;
    *) eject ;;
  esac
  case " $* " in *" net "*) [ -e "$C/rndis.gs0" ] || { unbind; add rndis.gs0; bind; sleep 1; }
    ifconfig usb0 192.168.77.1 netmask 255.255.255.0 up 2>/dev/null ;; esac
  echo "$*" >"$RUN/mode"; say "active: adb $*"
  rm -f "$RUN/pid"
}
[ -n "$C" ] && [ -n "$(udc)" ] || { echo "USB gadget not found"; exit 1; }
case "$1" in
  status) echo "mode: $(cat "$RUN/mode" 2>/dev/null || echo adb)"; echo "usb: $(ustate)"; tail -n 8 "$LOG" 2>/dev/null ;;
  off|eject) stopw; eject && { echo adb >"$RUN/mode"; echo "disk off"; } ;;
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
