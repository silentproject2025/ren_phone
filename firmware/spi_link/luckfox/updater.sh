#!/bin/sh
# Updater Luckfox (dijalankan launcher S99splfsd). Bisa diupdate dari HP.
# $ROOT/.update: <nama>.new + READY ("<nama> <sha256>") + ok ("<sha256>") ditulis ESP32;
#                ver.<nama> + state ("trial|ok|rollback|badhash <nama> <sha>") ditulis script ini.
BASE=${BASE:-/userdata}; ROOT=${ROOT:-$BASE/accretion}; UP=$ROOT/.update
LOG=${LOG:-/tmp/splfsd.log}; TICK=${TICK:-2}; TRIES=${TRIES:-45}
SELF=$BASE/updater.sh; BIN=$BASE/splfsd; CONF=$BASE/splfsd.conf
PROG=$BASE   # PROG_SD_V1: folder program besar; pindah ke kartu SD setelah pickroot
PID=

# LFX_ROOT_V1: pilih folder data. Urutan: kartu SD yang ter-mount, pilihan sebelumnya, partisi NAND
# dengan ruang kosong >= MINKB, terakhir /userdata. File lama DISALIN (tidak dihapus).
SDDIR=${SDDIR-/mnt/sdcard}; NANDS=${NANDS-"/root /oem"}; MINKB=${MINKB:-8192}
MOUNTS=${MOUNTS:-/proc/mounts}; SAVED=$BASE/accretion.root
freekb() { df -kP "$1" 2>/dev/null | awk 'NR==2{print $4}'; }
usable() { mkdir -p "$1" 2>/dev/null && : 2>/dev/null >"$1/.w" && rm -f "$1/.w"; }
migrate() {                              # $1 = folder lama, $2 = folder baru
  for f in "$1"/* "$1"/.[!.]*; do
    [ -e "$f" ] || continue
    t=$2/${f##*/}
    [ "${f##*/}" = .update ] && continue
    [ -e "$t" ] && continue
    cp -r "$f" "$t" 2>/dev/null || { rm -rf "$t"; echo "gagal salin $f" >>"$LOG"; }
  done
}
pickroot() {
  old=$(cat "$SAVED" 2>/dev/null); [ -d "$old" ] || old=$ROOT
  new=
  if grep -q " $SDDIR " "$MOUNTS" 2>/dev/null && usable "$SDDIR/accretion"; then
    new=$SDDIR/accretion
  elif [ "$old" != "$ROOT" ] && [ "$old" != "$SDDIR/accretion" ] && usable "$old"; then
    new=$old
  else
    best=$MINKB
    for d in $NANDS; do
      [ -d "$d" ] || continue
      k=$(freekb "$d"); [ -n "$k" ] && [ "$k" -ge "$best" ] && usable "$d/accretion" && { best=$k; new=$d/accretion; }
    done
  fi
  [ -n "$new" ] || new=$ROOT
  if [ "$new" != "$old" ]; then
    mkdir -p "$new/.update"
    rm -f "$new/.update/READY" "$new/.update/ok" "$new/.update/PLAY" "$new/.update/EMU" "$new/.update/MP4" "$new/.update/MC" "$new/.update/state"
    migrate "$old" "$new"; sync
  fi
  echo "$new" >"$SAVED"; ROOT=$new; UP=$ROOT/.update
  echo "folder data: $ROOT ($(freekb "$ROOT") KB kosong)" >>"$LOG"
}

# SAFEWRITE_V1: periksa kartu SD sekali per boot, hanya bila sebelumnya TIDAK shutdown bersih.
# Kartu tidak bisa di-unmount (sedang dipakai) atau alat fsck tidak ada -> dilewati, tidak dipaksa.
sdcheck() {
  seen=${SDSEEN:-/tmp/sdcheck.done}
  [ -e "$seen" ] && return 0
  : >"$seen"
  if [ -e "$BASE/clean" ]; then rm -f "$BASE/clean"; sync; return 0; fi
  set -- $(awk -v m="$SDDIR" '$2==m{print $1, $3, $4; exit}' "$MOUNTS" 2>/dev/null)
  [ $# -eq 3 ] || return 0
  dev=$1; type=$2; opts=$3
  case $type in
    vfat)  tool=$(command -v fsck.fat || command -v fsck.vfat || command -v dosfsck) ;;
    exfat) tool=$(command -v fsck.exfat) ;;
    *)     tool= ;;
  esac
  [ -n "$tool" ] || { echo "fsck: alat untuk $type tidak ada, dilewati" >>"$LOG"; return 0; }
  umount "$SDDIR" 2>>"$LOG" || { echo "fsck: $SDDIR sedang dipakai, dilewati" >>"$LOG"; return 0; }
  "$tool" -a "$dev" >>"$LOG" 2>&1; echo "fsck: $dev selesai (kode $?)" >>"$LOG"
  mount -t "$type" -o "$opts" "$dev" "$SDDIR" >>"$LOG" 2>&1 || mount "$dev" "$SDDIR" >>"$LOG" 2>&1 || echo "fsck: GAGAL mount ulang $dev" >>"$LOG"
}

path_of() {
  case "$1" in
    updater) echo "$SELF" ;; lfxguard) echo "$BASE/lfxguard" ;; usbmode) echo "$BASE/usbmode.sh" ;; splfsd) echo "$BIN" ;; conf) echo "$CONF" ;; doom) echo "$PROG/doom" ;; rgatest) echo "$PROG/rga_test" ;; wpprep) echo "$PROG/wpprep" ;; mapsrender) echo "$PROG/mapsrender" ;; wikiprep) echo "$ROOT/.bin/wikiprep" ;;
    emugba|emunes|emuj2me|emups1|vid|ffmpeg|mc|agpu|webview|recmux|rechw|lfxunzip|mutool) echo "$ROOT/.bin/$1" ;;   # REC_LFX_V1   # WEB_PHONE_V1   # MC_LFX_V1:   # EMU_LFX_V1: di kartu SD, /userdata sempit
    *) return 1 ;;
  esac
}
sha()     { sha256sum "$1" | cut -d' ' -f1; }
# SDWRITE_V1: tulis file status HANYA bila isinya berubah. Menimpa file kecil yang sama di kartu FAT tiap boot (potong + alokasi cluster)
# merusak tabel FAT bila daya putus di tengah (chkdsk: "first allocation unit is not valid"), lalu kartu jadi read-only di boot berikutnya.
put()     { [ "$(cat "$1" 2>/dev/null)" = "$2" ] || printf '%s\n' "$2" >"$1"; }
galcap()  { if w=$(xbin "$PROG/wpprep") && grep -q GALRGA_V1 "$w" 2>/dev/null; then put "$UP/gal.ok" 1; else rm -f "$UP/gal.ok"; fi; }
editcap() { if w=$(xbin "$PROG/wpprep") && grep -q GALEDIT_V2 "$w" 2>/dev/null; then put "$UP/edit.ok" 2; else rm -f "$UP/edit.ok"; fi; }
palcap()  { if w=$(xbin "$PROG/wpprep") && grep -q WPPAL_V1 "$w" 2>/dev/null; then put "$UP/pal.ok" 1; else rm -f "$UP/pal.ok"; fi; }   # WPPAL_V1: wpprep membuat .wpx (palet + blur kuat)
vidcap()  { if w=$(xbin "$PROG/wpprep") && grep -q VIDTH_V1 "$w" 2>/dev/null; then put "$UP/vid.ok" 1; else rm -f "$UP/vid.ok"; fi; }
vers()    { palcap; vidcap; galcap; editcap; for n in updater usbmode lfxguard splfsd conf doom mc agpu webview rgatest wpprep mapsrender emugba emunes emuj2me emups1 vid ffmpeg recmux rechw lfxunzip mutool wikiprep; do f=$(path_of $n); if [ -f "$f" ]; then put "$UP/ver.$n" "$(sha "$f")"; else rm -f "$UP/ver.$n"; fi; done; }
start_d() { $BIN $(tr -d '\r' <"$CONF" | grep -v '^#' | head -n 1) -r "$ROOT" >>"$LOG" 2>&1 & PID=$!; }
halt_d()  { [ -n "$PID" ] && kill $PID 2>/dev/null && wait $PID 2>/dev/null; PID=; }
guardrun() { [ -x "$BASE/lfxguard" ] || return 0; pidof lfxguard >/dev/null 2>&1 || "$BASE/lfxguard"; }   # LFXGUARD_V1
# LFX_TWEAK_V1: pengaturan sysfs dari Opsi Developer. Hanya perintah dalam daftar ini. Semua kembali normal setelah reboot.
TZ0=${TZ0:-/sys/class/thermal/thermal_zone0}; CPUF=${CPUF:-/sys/devices/system/cpu/cpu0/cpufreq}
sysw() { echo "$2" 2>/dev/null >"$1"; }
tstat() {
  echo "$(cat $TZ0/temp 2>/dev/null || echo 0) $(cat $TZ0/mode 2>/dev/null || echo -) $(cat $TZ0/trip_point_0_temp 2>/dev/null || echo 0) $(cat $CPUF/scaling_governor 2>/dev/null || echo -) $(cat $CPUF/scaling_cur_freq 2>/dev/null || echo 0)" >"$UP/tweakst.tmp" && mv -f "$UP/tweakst.tmp" "$UP/tweakst"
}
trips() { sysw $TZ0/trip_point_1_temp "$2"; sysw $TZ0/trip_point_0_temp "$1"; }   # titik kritis (trip 2) tidak disentuh
tweak() {
  c=; v=; read -r c v <"$UP/TWEAK"; rm -f "$UP/TWEAK"; v=$(printf %s "$v" | tr -d '\r')
  case "$c $v" in
    "thermal off") sysw $TZ0/mode disabled ;;
    "thermal on")  sysw $TZ0/mode enabled ;;
    "trip 75") trips 75000 85000 ;;
    "trip 90") trips 90000 100000 ;;
    "trip 100") trips 100000 110000 ;;
    "gov ondemand"|"gov performance") sysw $CPUF/scaling_governor "$v" ;;
    "freq 408000"|"freq 600000"|"freq 816000"|"freq 1104000") sysw $CPUF/scaling_governor userspace; sysw $CPUF/scaling_setspeed "$v" ;;
    "reset 1") sysw $TZ0/mode enabled; trips 75000 85000; sysw $CPUF/scaling_governor ondemand ;;
  esac
  [ "$c" = stat ] || echo "tweak: $c $v" >>"$LOG"
  tstat
}
alive()   { [ -n "$PID" ] && kill -0 $PID 2>/dev/null; }
kdoom()   { [ -n "$DP" ] && kill $DP 2>/dev/null; }
# DOOM_PLAY_V1: tanda untuk ESP32 bahwa "main DOOM dari HP" siap (updater ini + program doom terpasang).
# Ditulis hanya saat berubah, supaya flash tidak ditulis tiap TICK.
playcap() {
  if [ -f "$PROG/doom" ]; then [ -f "$UP/play.ok" ] || echo 1 >"$UP/play.ok"; else rm -f "$UP/play.ok"; fi
}
# WPPREP_V1: tanda utk ESP32 bahwa program wpprep terpasang (/.update/wpp.ok), sama seperti playcap utk doom.
wppcap() {
  if [ -f "$PROG/wpprep" ]; then [ -f "$UP/wpp.ok" ] || echo 1 >"$UP/wpp.ok"; else rm -f "$UP/wpp.ok"; fi
}
# ESP32 menulis $UP/WPPREP (isi: "<lebar> <tinggi>" layar). wpprep menyiapkan cache wallpaper ($ROOT/.wpc) di latar dgn prioritas
# terendah dan TIDAK menghentikan daemon file. Satu proses pada satu waktu (kunci $UP/wpp.run). Double fork supaya tak ada zombie.
wppre() {
  read -r tw th <"$UP/WPPREP"; rm -f "$UP/WPPREP"
  case "$tw$th" in ''|*[!0-9]*) return ;; esac
  w=$(xbin "$PROG/wpprep") || return
  [ -f "$UP/wpp.run" ] && return
  touch "$UP/wpp.run"
  N=; command -v nice >/dev/null 2>&1 && N="nice -n 19"
  ( ( $N "$w" -r "$ROOT" -w "$tw" -h "$th"; rm -f "$UP/wpp.run" ) >>"$LOG" 2>&1 & )
}
# WIKI_APP_V1: $UP/WIKIPREP = "<hash> <lebar> <tinggi>". wikiprep mengubah gambar unduhan HP jadi RGB565.
wikicap() { if [ -f "$ROOT/.bin/wikiprep" ]; then put "$UP/wiki.ok" 1; else rm -f "$UP/wiki.ok"; fi; }
wikire() {
  [ -f "$UP/wiki.run" ] && return      # tunggu yang berjalan; permintaan tetap ada
  read -r wh tw th <"$UP/WIKIPREP"; rm -f "$UP/WIKIPREP"
  case "$wh" in ''|*[!0-9a-f]*) return ;; esac
  case "$tw$th" in ''|*[!0-9]*) return ;; esac
  wx=$(xbin "$ROOT/.bin/wikiprep") || return
  touch "$UP/wiki.run"
  ( ( "$wx" -d "$ROOT/wiki/$wh" -w "$tw" -h "$th"; rm -f "$UP/wiki.run" ) >>"$LOG" 2>&1 & )
}
# GALRGA_V1: $UP/GALPREP = "<lebar> <tinggi>"; $UP/GALZOOM = baris 1 "<lebar> <tinggi>", baris 2 path foto.
galre() {
  [ -f "$UP/wpp.run" ] && return        # tunggu wallpaper selesai; permintaan tetap ada
  [ -f "$UP/gal.run" ] && return
  read -r tw th <"$UP/GALPREP"; rm -f "$UP/GALPREP"
  case "$tw$th" in ''|*[!0-9]*) return ;; esac
  [ -f "$UP/gal.ok" ] || return
  touch "$UP/gal.run"
  N=; command -v nice >/dev/null 2>&1 && N="nice -n 19"
  ( ( $N "$(xbin "$PROG/wpprep")" -g -r "$ROOT" -w "$tw" -h "$th"; rm -f "$UP/gal.run" ) >>"$LOG" 2>&1 & )
}
galzoom() {
  { read -r tw th; IFS= read -r zp; } <"$UP/GALZOOM"; rm -f "$UP/GALZOOM"
  case "$tw$th" in ''|*[!0-9]*) return ;; esac
  case "$zp" in /*) ;; *) return ;; esac
  case "$zp" in *..*) return ;; esac
  [ -f "$UP/gal.ok" ] || return
  ( "$(xbin "$PROG/wpprep")" -z "$zp" -r "$ROOT" -w "$tw" -h "$th" >>"$LOG" 2>&1 & )
}
# GALEDIT_V1: $UP/GALEDIT = permintaan edit foto (format: galedit_core.h). Hasil ditulis ke $UP/gedit.res.
galedit() {
  [ -f "$UP/gedit.run" ] && return
  [ -f "$UP/edit.ok" ] || { rm -f "$UP/GALEDIT"; return; }
  mv -f "$UP/GALEDIT" "$UP/gedit.job" || return
  touch "$UP/gedit.run"
  ( ( "$(xbin "$PROG/wpprep")" -E "$UP/gedit.job" -r "$ROOT"
      read -r id rest <"$UP/gedit.job"
      grep -q "^$id " "$UP/gedit.res" 2>/dev/null || echo "$id ERR proses" >"$UP/gedit.res"   # wpprep crash / dibunuh OOM
      rm -f "$UP/gedit.run" ) >>"$LOG" 2>&1 & )
}
# ESP32 menulis $UP/PLAY (isi: nama file WAD di $ROOT). Daemon file berhenti, doom memakai SPI yang sama,
# lalu daemon file hidup lagi begitu doom selesai (HP keluar dari app, tombol keluar, atau link putus).
# VID_STOPPREP_V1: wpprep latar (thumbnail) + ffmpeg anaknya dimatikan supaya RAM lega; edit (-E) dan zoom (-z) dibiarkan.
PREP_W=; PREP_G=
stop_prep() {
  [ -f "$UP/wpp.run" ] || [ -f "$UP/gal.run" ] || return 0
  w=$(xbin "$PROG/wpprep") || return
  for c in $(grep -l "$w" /proc/[0-9]*/cmdline 2>/dev/null); do
    a=$(tr '\0' ' ' 2>/dev/null <"$c")
    case "$a" in "$w "*) ;; *) continue ;; esac
    case "$a" in *" -E "*|*" -z "*) continue ;; esac
    p=${c#/proc/}; p=${p%/cmdline}
    sz=$(echo "$a" | sed -n 's/.* -w \([0-9]*\) -h \([0-9]*\).*/\1 \2/p')
    case "$a" in *" -g "*) PREP_G=$sz ;; *) PREP_W=$sz ;; esac
    all=$p
    for k in $(grep -l "^PPid:[[:space:]]*$p\$" /proc/[0-9]*/status 2>/dev/null); do k=${k#/proc/}; all="$all ${k%/status}"; done
    kill $all 2>/dev/null
    for k in $all; do kill -0 $k 2>/dev/null && { sleep 1; kill -9 $all 2>/dev/null; break; }; done
    rm -f /tmp/wpprep.ffmpeg.$p
    echo "stopprep: wpprep $p dihentikan" >>"$LOG"
  done
}
resume_prep() {
  if [ -n "$PREP_W" ]; then [ -f "$UP/WPPREP" ] || echo "$PREP_W" >"$UP/WPPREP"; PREP_W=; fi
  if [ -n "$PREP_G" ]; then [ -f "$UP/GALPREP" ] || echo "$PREP_G" >"$UP/GALPREP"; PREP_G=; fi
}
# LFX_PERF_V1: clock CPU ditahan tinggi selama video/Doom/emulator (Minecraft sudah mengatur sendiri).
GOV=/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
GOV_OLD=
perf_on() {
  [ -w "$GOV" ] || return 0
  GOV_OLD=$(cat "$GOV" 2>/dev/null)
  echo performance 2>/dev/null >"$GOV"
  echo "perf: governor $GOV_OLD -> $(cat "$GOV" 2>/dev/null)" >>"$LOG"
}
perf_off() {
  [ -n "$GOV_OLD" ] && echo "$GOV_OLD" 2>/dev/null >"$GOV"
  GOV_OLD=
}
play() {
  wad=$(tr -d '\r' <"$UP/PLAY" | head -n 1); rm -f "$UP/PLAY"
  case "$wad" in ''|*[!A-Za-z0-9._-]*) state playerr badname; return ;; esac
  d=$(xbin "$(path_of doom)") || d=   # NOEXEC_SD_V1: doom di kartu SD disalin ke /tmp
  if [ -z "$d" ] || [ ! -f "$ROOT/$wad" ]; then state playerr nofile "$wad"; return; fi
  cl=$(tr -d '\r' <"$CONF" | grep -v '^#' | head -n 1)
  hs=$(echo "$cl" | sed -n 's/.*-g *\([0-9][0-9]*\).*/\1/p'); [ -n "$hs" ] || hs=54
  sp=$(echo "$cl" | sed -n 's/.*-s *\([0-9][0-9]*\).*/\1/p')
  stop_prep
  halt_d
  perf_on
  ( cd "$ROOT" && exec "$d" -iwad "$ROOT/$wad" -hs "$hs" ${sp:+-spihz $sp} ) >>"$LOG" 2>&1 &
  DP=$!
  state playing "$wad"
  wait $DP; DP=
  perf_off
  state play-ended "$wad"
  start_d
  recpost   # REC_LFX_V1
}
# NOEXEC_SD_V1: kartu SD (FAT) sering di-mount tanpa izin eksekusi (-rw-r--r--, chmod tak berefek), jadi [ -x ] salah dan
# program di $ROOT/.bin tak pernah jalan. xbin mencetak path yang BISA dijalankan: aslinya kalau sudah executable, kalau tidak
# disalin ke /tmp (RAM) lalu chmod +x. Kembali 1 kalau file tidak ada / tak bisa disiapkan.
xbin() {
  [ -x "$1" ] && { echo "$1"; return 0; }
  [ -f "$1" ] || return 1
  # FFMPEG_NAND_V1: program di /tmp memakan RAM. Simpan di flash, salin ulang hanya kalau isinya berubah.
  if :; then   # XBIN_NAND_V1: semua program, bukan cuma ffmpeg; gagal (flash penuh) -> /tmp
    n=${XDIR:-/opt/ren}/${1##*/}
    cmp -s "$1" "$n" && [ -x "$n" ] && { echo "$n"; return 0; }
    mkdir -p "${n%/*}" 2>/dev/null && cp "$1" "$n.new" 2>/dev/null && chmod +x "$n.new" 2>/dev/null \
      && mv -f "$n.new" "$n" 2>/dev/null && [ -x "$n" ] && { echo "$n"; return 0; }
    rm -f "$n.new"
  fi
  t=${TMPX:-/tmp}/x.${1##*/}
  rm -f "$t"; cp "$1" "$t" 2>/dev/null && chmod +x "$t" 2>/dev/null && [ -x "$t" ] || { rm -f "$t"; return 1; }
  echo "$t"
}
# XBIN_NAND_V1: hapus hanya salinan sementara; yang di kartu SD dan cache flash dibiarkan
xfree() { case "$1" in ""|"$ROOT"/.bin/*|"${XDIR:-/opt/ren}"/*) ;; *) rm -f "$1" ;; esac; }
# EMU_LFX_V1: ESP32 menulis $UP/EMU (baris 1 "gba"/"nes", baris 2 path ROM relatif). Polanya sama dgn play().
emucap() {
  if [ -f "$ROOT/.bin/emugba" ] || [ -f "$ROOT/.bin/emunes" ] || [ -f "$ROOT/.bin/emuj2me" ] || [ -f "$ROOT/.bin/emups1" ]; then [ -f "$UP/emu.ok" ] || echo 1 >"$UP/emu.ok"; else rm -f "$UP/emu.ok"; fi
}
emurun() {
  { IFS= read -r sys; IFS= read -r rom; } <"$UP/EMU"; rm -f "$UP/EMU"
  case "$sys" in gba|nes|j2me|ps1) ;; *) state playerr badname; return ;; esac
  case "$rom" in ''|/*|*..*) state playerr badname; return ;; esac
  d=$ROOT/.bin/emu$sys
  if [ ! -f "$d" ] || [ ! -f "$ROOT/$rom" ]; then state playerr nofile "$rom"; return; fi
  x=$(xbin "$d") || { state playerr noexec "$rom"; return; }
  cl=$(tr -d '\r' <"$CONF" | grep -v '^#' | head -n 1)
  hs=$(echo "$cl" | sed -n 's/.*-g *\([0-9][0-9]*\).*/\1/p'); [ -n "$hs" ] || hs=54
  sp=$(echo "$cl" | sed -n 's/.*-s *\([0-9][0-9]*\).*/\1/p')
  stop_prep
  halt_d
  [ "$sys" = ps1 ] && freeram
  perf_on
  "$x" -rom "$ROOT/$rom" -hs "$hs" ${sp:+-spihz $sp} >>"$LOG" 2>&1 &
  DP=$!
  state playing "$rom"
  wait $DP; DP=
  perf_off
  xfree "$x"
  state play-ended "$rom"
  start_d
  recpost   # REC_LFX_V1
}
# VID_LFX_V1: ESP32 menulis $UP/MP4 (baris 1 path video relatif ke $ROOT, baris 2 detik mulai, opsional). Butuh $ROOT/.bin/vid + ffmpeg.
mp4cap() {
  if [ -f "$ROOT/.bin/vid" ] && [ -f "$ROOT/.bin/ffmpeg" ]; then [ -f "$UP/mp4.ok" ] || echo 1 >"$UP/mp4.ok"; else rm -f "$UP/mp4.ok"; fi
}
# VID_FREERAM_V1: RAM Luckfox cuma ~33 MB; Samba dan telnet tidak dipakai Accretion tapi memakan beberapa MB.
freeram() { killall smbd smbd-notifyd smbd-cleanupd nmbd telnetd >/dev/null 2>&1; echo "freeram: layanan tak terpakai dimatikan, tersedia $(awk '/MemAvailable/{print $2}' /proc/meminfo) kB" >>"$LOG"; }
# VIDBG_V1: sesudah keluar dari video, cache diteruskan di latar (nice). Dihentikan saat ada permintaan lain, dilanjutkan sesudahnya.
BGV=; BGP=; BGX=; BGF=; BGM=; BGR=
# VIDBG_V3: RGB565 bawaan aktif (.update/norgb565 = matikan). Saat diputar, pakai cache yang sudah ada: 565 dulu, lalu 256.
pick_rgb() {
  [ -e "$UP/norgb565" ] && return 0
  for c in "$1".r*.f*.565.vc "$1".r*.f*.565.vc.tmp; do [ -f "$c" ] && { echo 1; return 0; }; done
  for c in "$1".r*.f*.vc "$1".r*.f*.vc.tmp; do [ -f "$c" ] && return 0; done
  echo 1
}
# VIDBG_V2: HP menulis $UP/VCACHE (path video); status ditulis ke $UP/vidbg: "run|done|fail|wait <persen> <path>".
bg_stat() { echo "$1 $2 ${BGV#$ROOT/}" >"$UP/vidbg"; }
bg_take() {
  [ -f "$UP/VCACHE" ] || return 0
  vm=; { IFS= read -r vq; IFS= read -r vm; } <"$UP/VCACHE"; rm -f "$UP/VCACHE"; vq=$(printf %s "$vq" | tr -d '\r')
  case "$vq" in ''|/*|*..*|*[!A-Za-z0-9._/\ \(\)-]*) return 0 ;; esac
  [ -f "$ROOT/$vq" ] || return 0
  # VIDBG_V4: "stop" = hentikan job aktif (.tmp disimpan); "hapus" = buang cache belum selesai milik video ini
  case "$vm" in
    stop*) bg_stop   # kalau ternyata sudah tuntas, bg_stop menulis "done" dan mengosongkan BGV
           [ -n "$BGV" ] && bg_stat stop 0
           BGV=; BGM=; return 0 ;;
    hapus*) if [ "$BGV" = "$ROOT/$vq" ]; then bg_stop; BGV=; BGM=; fi
            rm -f "$ROOT/$vq".r*.f*.vc.tmp*
            echo "hapus 0 $vq" >"$UP/vidbg"; return 0 ;;
  esac
  bg_stop; BGV=$ROOT/$vq; BGM=1; bg_stat wait 0
  case "$vm" in 256*) BGR= ;; *) BGR=1 ;; esac   # VIDBG_V3: mode dari menu HP
}
bg_cap() { if grep -q VIDBG_V2 "$ROOT/.bin/vid" 2>/dev/null && [ -f "$ROOT/.bin/ffmpeg" ]; then [ "$(cat "$UP/vcache.ok" 2>/dev/null)" = 4 ] || echo 4 >"$UP/vcache.ok"; else rm -f "$UP/vcache.ok"; fi; }
bg_clean() { xfree "$BGX"; xfree "$BGF"; BGX=; BGF=; }
bg_stop() {
  [ -n "$BGP" ] || return 0
  kill "$BGP" 2>/dev/null
  if wait "$BGP" 2>/dev/null; then bg_stat done 100; BGV=; BGM=; else echo "vidbg: jeda" >>"$LOG"; fi   # VIDBG_DONE_V1: sudah selesai = tidak diulang
  BGP=; bg_clean; perf_off   # VIDBG_PERF_V1
}
bg_poll() {
  if [ -n "$BGP" ]; then
    kill -0 "$BGP" 2>/dev/null && return 0
    if wait "$BGP" 2>/dev/null; then bg_stat done 100; else bg_stat fail 0; fi
    BGP=; BGV=; BGM=; bg_clean; perf_off; return 0   # selesai atau gagal: tidak diulang
  fi
  [ -n "$BGV" ] && [ -f "$BGV" ] || return 0
  for r in wpp gal gedit wiki; do [ -f "$UP/$r.run" ] && return 0; done   # VIDBG_WAIT_V1: CPU/RAM bergantian dgn wpprep
  grep -q VIDBG_V2 "$ROOT/.bin/vid" 2>/dev/null || { BGV=; return 0; }   # vid lama akan membuka SPI
  pidof recmux >/dev/null 2>&1 && return 0
  BGX=$(xbin "$ROOT/.bin/vid") && BGF=$(xbin "$ROOT/.bin/ffmpeg") || { BGV=; return 0; }
  perf_on   # VIDBG_PERF_V1
  ( cd "$ROOT" && exec nice -n 10 "$BGX" -f "${BGV#$ROOT/}" -ff "$BGF" -cacheonly 1 -prog "$UP/vidbg" ${BGR:+-rgb565 1} ) >>"$LOG" 2>&1 &   # path relatif: sama dgn daftar di HP
  BGP=$!
  echo "vidbg: cache latar $BGV" >>"$LOG"
}
bg_req() { for r in PLAY EMU MP4 MC FREE READY WPPREP GALZOOM GALPREP GALEDIT WIKIPREP; do [ -f "$UP/$r" ] && return 0; done; return 1; }
mp4run() {
  vm=; { IFS= read -r vf; IFS= read -r ss; IFS= read -r vm; } <"$UP/MP4"; rm -f "$UP/MP4"
  vf=$(printf %s "$vf" | tr -d '\r'); ss=$(printf %s "$ss" | tr -d '\r')
  case "$vf" in ''|/*|*..*|*[!A-Za-z0-9._/\ \(\)-]*) state playerr badname; return ;; esac
  case "$ss" in ''|*[!0-9]*) ss=0 ;; esac
  if [ ! -f "$ROOT/.bin/vid" ] || [ ! -f "$ROOT/.bin/ffmpeg" ] || [ ! -f "$ROOT/$vf" ]; then state playerr nofile "$vf"; return; fi
  xv=$(xbin "$ROOT/.bin/vid") && xf=$(xbin "$ROOT/.bin/ffmpeg") || { state playerr noexec "$vf"; return; }
  cl=$(tr -d '\r' <"$CONF" | grep -v '^#' | head -n 1)
  hs=$(echo "$cl" | sed -n 's/.*-g *\([0-9][0-9]*\).*/\1/p'); [ -n "$hs" ] || hs=54
  sp=$(echo "$cl" | sed -n 's/.*-s *\([0-9][0-9]*\).*/\1/p')
  stop_prep
  halt_d
  freeram
  perf_on
  case "$vm" in   # VID_SWITCH_V1: pilihan dari tombol di pemutar
    256*) rgb= ;;
    565*) rgb=1 ;;
    *) rgb=$(pick_rgb "$ROOT/$vf") ;;   # VID_RGB565_V1 / VIDBG_V3
  esac
  "$xv" -f "$ROOT/$vf" -ff "$xf" -ss "$ss" -hs "$hs" ${sp:+-spihz $sp} ${rgb:+-rgb565 1} >>"$LOG" 2>&1 &
  DP=$!
  state playing "$vf"
  wait $DP; DP=
  perf_off
  xfree "$xv"; xfree "$xf"
  state play-ended "$vf"
  start_d
  [ -n "$BGM" ] || { BGV=$ROOT/$vf; BGR=$rgb; }   # VIDBG_V1: permintaan dari HP diutamakan
}
# MC_APP_V1: ESP32 menulis $UP/MC (baris 1: skala render 1 = tajam, 2 = ringan). Program $ROOT/.bin/mc, dunia disimpan di
# $ROOT/.savegame/mcworld.dat (mc dijalankan dari $ROOT).
mccap() {
  if [ -f "$ROOT/.bin/mc" ]; then [ -f "$UP/mc.ok" ] || echo 1 >"$UP/mc.ok"; else rm -f "$UP/mc.ok"; fi
}
# AGPU_APP_V1
agpucap() {
  [ -f "$ROOT/.bin/agpu" ] && rm -f "$ROOT/.bin/sgpu" "$UP/sgpu.ok" "$UP/ver.sgpu"   # AGPU_RENAME_V1: buang program lama
  if [ -f "$ROOT/.bin/agpu" ]; then [ -f "$UP/agpu.ok" ] || echo 1 >"$UP/agpu.ok"; else rm -f "$UP/agpu.ok"; fi
}
agpurun() {
  m=$(head -n 1 "$UP/AGPU" | tr -d '\r'); case "$m" in :*) ;; *) [ -f "$ROOT/$m" ] || m= ;; esac   # AGPU_PICK_V1 | AGPU_V6
  rm -f "$UP/AGPU"
  x=$(xbin "$ROOT/.bin/agpu") || { state playerr noexec mc; return; }
  cl=$(tr -d '\r' <"$CONF" | grep -v '^#' | head -n 1)
  hs=$(echo "$cl" | sed -n 's/.*-g *\([0-9][0-9]*\).*/\1/p'); [ -n "$hs" ] || hs=54
  sp=$(echo "$cl" | sed -n 's/.*-s *\([0-9][0-9]*\).*/\1/p')
  stop_prep
  halt_d
  mkdir -p "$ROOT/3D"
  ( cd "$ROOT" && exec "$x" -hs "$hs" ${sp:+-spihz $sp} ${m:+-obj "$m"} ) >>"$LOG" 2>&1 &
  DP=$!
  state playing mc
  wait $DP; DP=
  xfree "$x"
  state play-ended mc
  start_d
  recpost
}
# WEB_PHONE_V1: $UP/web.ok ada bila $ROOT/.bin/webview terpasang (HP memeriksanya sebelum tombol "Web (uji)" jalan).
webcap() {
  if [ -f "$ROOT/.bin/webview" ]; then [ -f "$UP/web.ok" ] || echo 1 >"$UP/web.ok"; else rm -f "$UP/web.ok"; fi
}
mcrun() {
  { IFS= read -r sc; } <"$UP/MC"; rm -f "$UP/MC"
  sc=$(printf %s "$sc" | tr -d '\r')
  case "$sc" in 1|2) ;; *) sc=2 ;; esac
  d=$ROOT/.bin/mc; wt=; wu=   # WEB_S3_V1
  # WEB_LFX_V1 (uji): ada $UP/WEBTEST dan $ROOT/.bin/webview -> tombol Minecraft menjalankan webview. Baris 1 WEBTEST = berkas HTML
  # (relatif ke $ROOT, bawaan .web/test.html). WEBTEST dibuat/dihapus manual (adb), updater tidak pernah menulisnya.
  if [ -f "$UP/WEBTEST" ] && [ -f "$ROOT/.bin/webview" ]; then
    d=$ROOT/.bin/webview; { IFS= read -r wt; } <"$UP/WEBTEST"; wt=$(printf %s "$wt" | tr -d '\r'); [ -n "$wt" ] || wt=.web/test.html
  fi
  # WEB_PHONE_V1: HP menulis $UP/WEB (baris 1 = .web/<nama>.html) lalu $UP/MC. Sekali pakai: langsung dihapus. Nama di luar .web/ ditolak.
  if [ -f "$UP/WEB" ]; then
    { IFS= read -r ww; } <"$UP/WEB"; rm -f "$UP/WEB"; ww=$(printf %s "$ww" | tr -d '\r')
    # WEB_S3_V1: baris 1 boleh berupa alamat http(s):// (dari app Browser di HP): webview dijalankan dengan -u dan S3 yang mengunduh.
    # Hanya karakter URL aman yang diterima; alamat selalu dipakai sebagai SATU argumen berkutip (tidak pernah lewat eval).
    case "$ww" in http://*|https://*) if [ "${#ww}" -le 1000 ] && printf %s "$ww" | grep -Eq '^https?://[A-Za-z0-9._~:/?#@!$&()*+,;=%-]+$'; then wu=$ww; fi; ww= ;; esac
    case "$ww" in .web/*..*|.web/*/*) ww= ;; .web/*.html|.web/*.htm) ;; *) ww= ;; esac
    [ -n "$ww" ] || [ -n "$wu" ] || ww=.web/test.html
    if [ -f "$ROOT/.bin/webview" ]; then d=$ROOT/.bin/webview; wt=$ww; else wu=; fi
  fi
  if [ ! -f "$d" ]; then state playerr nofile mc; return; fi
  x=$(xbin "$d") || { state playerr noexec mc; return; }
  cl=$(tr -d '\r' <"$CONF" | grep -v '^#' | head -n 1)
  hs=$(echo "$cl" | sed -n 's/.*-g *\([0-9][0-9]*\).*/\1/p'); [ -n "$hs" ] || hs=54
  sp=$(echo "$cl" | sed -n 's/.*-s *\([0-9][0-9]*\).*/\1/p')
  stop_prep
  halt_d
  if [ -n "$wu" ]; then   # WEB_S3_V1
    ( cd "$ROOT" && exec "$x" -u "$wu" -hs "$hs" ${sp:+-spihz $sp} ) >>"$LOG" 2>&1 &
  elif [ -n "$wt" ]; then
    ( cd "$ROOT" && exec "$x" -f "$wt" -hs "$hs" ${sp:+-spihz $sp} ) >>"$LOG" 2>&1 &
  else
    ( cd "$ROOT" && exec "$x" -scale "$sc" -hs "$hs" ${sp:+-spihz $sp} ) >>"$LOG" 2>&1 &
  fi
  DP=$!
  state playing mc
  wait $DP; DP=
  xfree "$x"
  state play-ended mc
  start_d
  recpost   # REC_LFX_V1
}
# REC_LFX_V1: rekaman layar (.nyxrec; dibuat doom/emu/mc saat tombol REC di HP ditekan) diubah jadi MP4 di latar belakang SESUDAH game keluar.
# recmux memakai ENCODER VIDEO HARDWARE Luckfox (rechw = RK_MPI_VENC H.264) bila terpasang, kalau tidak ffmpeg software; ffmpeg hanya mengemas ke MP4.
# Prioritas terendah, satu proses (flock di recmux), daemon file tetap hidup. Hasil: $ROOT/videos/<app>_NNNN.mp4. REC_ROOT (diekspor di bawah) = folder data.
recpost() {
  ls "$ROOT"/.rec/*.nyxrec >/dev/null 2>&1 || return 0
  [ -f "$ROOT/.bin/recmux" ] && [ -f "$ROOT/.bin/ffmpeg" ] || return 0
  xr=$(xbin "$ROOT/.bin/recmux") && xf=$(xbin "$ROOT/.bin/ffmpeg") || return 0
  ( ( "$xr" -r "$ROOT" -ff "$xf" -hw "$ROOT/.bin/rechw"; xfree "$xr"; xfree "$xf" ) >>"$LOG" 2>&1 & )
}
# NYXWW_MODEL_V1: model NPU wake word permanen (H24, hasil build-nyxww-npu) = $ROOT/nyxww_emb_h24c.rknn. nyxww.c mencari model di sebelah
# nyxww.bin dengan nama nyxww_emb.rknn, jadi saat boot file itu dipasang sebagai nyxww_emb.rknn. Hanya bila nyxww.bin ada, dan hanya bila
# isinya beda (SDWRITE_V1: tidak menulis ulang kartu FAT tiap boot). Model lama disimpan sekali di nyxww_emb_asli.rknn. Salin ke .tmp lalu
# mv supaya listrik mati tidak meninggalkan model setengah. Kalau NPU atau uji-dirinya gagal, nyxww.c otomatis memakai CPU.
wwmodel() {
  s=$ROOT/nyxww_emb_h24c.rknn; d=$ROOT/nyxww_emb.rknn
  [ -f "$s" ] && [ -f "$ROOT/nyxww.bin" ] || return 0
  [ "$(sha "$s")" = "$(sha "$d" 2>/dev/null)" ] && return 0
  [ -f "$d" ] && [ ! -f "$ROOT/nyxww_emb_asli.rknn" ] && cp "$d" "$ROOT/nyxww_emb_asli.rknn"
  if cp "$s" "$d.tmp" 2>/dev/null && [ "$(sha "$s")" = "$(sha "$d.tmp")" ] && mv -f "$d.tmp" "$d"; then
    sync; echo "model NPU wake word dipasang: $d" >>"$LOG"
  else rm -f "$d.tmp"; echo "gagal memasang model NPU wake word" >>"$LOG"; fi
  return 0
}
# SPACE_SD_V1: cadangan splfsd di SD (UP); /userdata cuma cukup untuk satu salinan tambahan.
bak() { if [ "$1" = "$BIN" ]; then echo "$UP/splfsd.old"; else echo "$1.old"; fi; }
restore() {
  o=$(bak "$1"); [ -f "$o" ] || o=$1.old   # .old = cadangan dari updater lama
  if [ -f "$o" ]; then rm -f "$1"; cp "$o" "$1" && chmod +x "$1" || return 1; rm -f "$o"; fi
  rm -f "$1.trial"; sync
}
state()   { echo "$*" >"$UP/state"; }
confirm() {
  i=0
  while [ $i -lt $TRIES ] && alive; do
    [ "$(cat "$UP/ok" 2>/dev/null)" = "$1" ] && return 0
    sleep $TICK; i=$((i+1))
  done
  return 1
}

# AUTOFREE_V1: ESP32 menulis $UP/FREE ("<nama> <byte>") sebelum mengunggah. Bila ruang kurang, program LAMA bernama itu dihapus.
# Hanya program tanpa rollback (doom, wpprep, rgatest, mapsrender); splfsd, conf, dan updater tidak pernah dihapus.
mkroom() {
  read -r n sz <"$UP/FREE"
  case "$n" in
    doom|mc|agpu|webview|wpprep|rgatest|mapsrender|emugba|emunes|emuj2me|emups1|vid|ffmpeg|recmux|rechw|lfxunzip|mutool|wikiprep)   # MC_LFX_V1 + REC_LFX_V1
      case "$sz" in ''|*[!0-9]*) ;; *)
        need=$((sz / 1024 + 64))
        for d in "$UP" "$BASE"; do
          k=$(freekb "$d")
          if [ -n "$k" ] && [ "$k" -lt "$need" ]; then
            rm -f "$(path_of "$n")"; sync; vers; echo "ruang kurang: $n lama dihapus" >>"$LOG"; break
          fi
        done ;;
      esac ;;
  esac
  rm -f "$UP/FREE"
}

apply() {
  read -r name want <"$UP/READY"; rm -f "$UP/READY" "$UP/ok"
  new=$UP/$name.new
  dst=$(path_of "$name") || { state badhash "$name" "$want"; return; }
  if [ ! -f "$new" ] || [ "$(sha "$new")" != "$want" ] || { [ "$name" = updater ] && ! sh -n "$new"; }; then
    state badhash "$name" "$want"; return
  fi
  # SPACE_V1: partisi /userdata cuma ~4.5 MB. <nama>.new DIPINDAH (rename, tanpa salinan kedua) jadi <nama>.next,
  # cadangan <nama>.old cuma untuk yang punya uji coba+rollback (splfsd, conf, updater) dan dibuang setelah terbukti sehat.
  mkdir -p "${dst%/*}"
  rm -f "$dst.next" "$dst.old" "$(bak "$dst")"
  if ! { mv -f "$new" "$dst.next" 2>/dev/null || cp "$new" "$dst.next"; } || { ! chmod +x "$dst.next" && [ ! -x "$dst.next" ]; }; then
    rm -f "$dst.next" "$new"; state nospace "$name" "$want"; return
  fi
  rm -f "$new"
  case "$name" in
    splfsd|conf|updater)
      if [ -f "$dst" ] && ! cp "$dst" "$(bak "$dst")"; then
        rm -f "$dst.next" "$(bak "$dst")"; state nospace "$name" "$want"; return
      fi ;;
  esac
  if [ "$name" = doom ] || [ "$name" = mc ] || [ "$name" = agpu ] || [ "$name" = wpprep ] || [ "$name" = mapsrender ] || [ "$name" = emugba ] || [ "$name" = emunes ] || [ "$name" = emuj2me ] || [ "$name" = emups1 ] || [ "$name" = vid ] || [ "$name" = ffmpeg ] || [ "$name" = webview ] || [ "$name" = recmux ] || [ "$name" = rechw ] || [ "$name" = lfxunzip ] || [ "$name" = mutool ] || [ "$name" = wikiprep ] || [ "$name" = usbmode ]; then   # MAPS_LFX_V1   # program manual: tidak ada uji coba dan tidak ada cadangan
    mv -f "$dst.next" "$dst"; sync; vers; state ok "$name" "$want"; return
  fi
  if [ "$name" = lfxguard ]; then        # LFXGUARD_V1: ganti penjaga lalu langsung nyalakan
    killall lfxguard 2>/dev/null; mv -f "$dst.next" "$dst"; sync; guardrun; vers; state ok "$name" "$want"; return
  fi
  if [ "$name" = rgatest ]; then         # RGA_OTA_V1: pasang, jalankan sekali, hasil terbaca di HP
    mv -f "$dst.next" "$dst"; sync; vers; state ok "$name" "$want"
    "$dst" >"$ROOT/rga_test.txt" 2>&1 &
    return
  fi
  echo "$want" >"$dst.trial"; sync
  sleep $TICK                            # beri waktu balasan terakhir sampai ke ESP32
  halt_d; mv -f "$dst.next" "$dst"
  [ "$name" = updater ] && exit 0        # launcher menjalankan updater baru dan mengawasinya
  start_d; vers; state trial "$name" "$want"
  if confirm "$want"; then
    rm -f "$dst.trial" "$(bak "$dst")" "$UP/ok"; sync; state ok "$name" "$want"
  else
    halt_d; restore "$dst"; start_d; vers; state rollback "$name" "$want"
  fi
}

[ "$BASE" = /userdata ] && sdcheck    # SAFEWRITE_V1: sebelum folder data dipilih & swap dipakai
{ [ "$BASE" = /userdata ] || [ -n "${PICK:-}" ]; } && pickroot
REC_ROOT=$ROOT; export REC_ROOT   # REC_LFX_V1: folder data untuk rekaman/screenshot (doom/emu/mc mewarisinya)
# PROG_SD_V1: /userdata di sebagian image NAND cuma ~900 KB. Bila folder data ada di kartu SD, program besar
# disimpan di sana, dan sisa salinan di NAND dipindah supaya ruangnya kosong.
if [ "$ROOT" = "$SDDIR/accretion" ] && mkdir -p "$ROOT/.bin"; then
  PROG=$ROOT/.bin
  for n in doom wpprep mapsrender rga_test; do
    [ -f "$BASE/$n" ] || continue
    if [ -f "$PROG/$n" ] || { cp "$BASE/$n" "$PROG/$n.tmp" && mv -f "$PROG/$n.tmp" "$PROG/$n"; }; then
      chmod +x "$PROG/$n" 2>/dev/null; rm -f "$BASE/$n"
    else rm -f "$PROG/$n.tmp"; fi
  done
  sync
fi
LD_LIBRARY_PATH=/oem/usr/lib:/usr/lib:/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}; export LD_LIBRARY_PATH   # REC_LIB_V1: rechw dinamis terhadap librockit.so (bukan statis); tanpa ini "can't load library librockit.so"
mkdir -p "$UP"
rm -f "$UP/wiki.run" "$UP/WIKIPREP" "$UP/wpp.run" "$UP/gal.run" "$UP/gedit.run" "$UP/GALEDIT" "$UP/GALZOOM" "$UP/TWEAK" "$UP/tweakst" # WPPREP_V1: sisa kunci bila listrik mati saat wpprep jalan
[ -f "$CONF" ] || echo "-g 54 -a 55" >"$CONF"
[ -f "$BIN.trial" ] && restore "$BIN"    # listrik mati di tengah uji coba
[ -f "$CONF.trial" ] && restore "$CONF"
# SPACE_V1: bersihkan sisa lama supaya /userdata tidak penuh: *.next yang gagal, unggahan *.new tanpa READY,
# dan cadangan *.old yang sudah tidak dipakai rollback (hanya bila tidak sedang uji coba).
for f in "$BASE"/*.next; do [ -e "$f" ] && rm -f "$f"; done
[ -f "$UP/READY" ] || rm -f "$UP"/*.new
for f in "$SELF" "$BIN" "$CONF" "$PROG/doom" "$PROG/rga_test" "$PROG/wpprep" "$PROG/mapsrender"; do
  [ -f "$f.trial" ] || rm -f "$f.old"
done
# VID_SWAP_V1: swap 128 MB di SD, diaktifkan di latar belakang (pembuatan pertama ~1 menit; berikutnya langsung).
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
trap 'kdoom; bg_stop; perf_off; halt_d; exit 0' TERM INT
# CODEC_KO_V1: modul kernel encoder hardware (VENC) dimuat tiap boot. Tanpa ini /dev/mpi tidak ada dan rechw gagal.
# Urutan penting. rga3/rve/rknpu sudah ter-load sistem ("File exists" tidak apa-apa). KO bisa diganti: KO=/lokasi/ko
codecmods() {
  ko=${KO:-/oem/usr/ko}
  [ -e /dev/mpi/venc ] && return 0
  [ -d "$ko" ] || { echo "codec: folder $ko tidak ada" >>"$LOG"; return 0; }
  for m in rk_dvbm mpp_vcodec video_rkcif video_rkisp rockit; do
    [ -f "$ko/$m.ko" ] || { echo "codec: $m.ko tidak ada" >>"$LOG"; continue; }
    insmod "$ko/$m.ko" >>"$LOG" 2>&1 || echo "codec: insmod $m gagal (kode $?)" >>"$LOG"
  done
  n=0; while [ ! -e /dev/mpi/venc ] && [ $n -lt 10 ]; do sleep 1; n=$((n+1)); done   # node muncul sesaat sesudah rockit
  if [ -e /dev/mpi/venc ]; then echo "codec: /dev/mpi/venc siap" >>"$LOG"; else echo "codec: /dev/mpi/venc TIDAK muncul (cek dmesg | tail)" >>"$LOG"; fi
}
codecmods   # CODEC_KO_V1: sebelum daemon/recmux jalan
wwmodel   # NYXWW_MODEL_V1: sebelum daemon jalan (model dibaca saat FS_WWFEED pertama)
start_d; vers
swapup
if [ -f "$SELF.trial" ]; then            # kita versi baru yang sedang diuji
  want=$(cat "$SELF.trial")
  state trial updater "$want"
  if confirm "$want"; then rm -f "$SELF.trial" "$SELF.old" "$UP/ok"; sync; state ok updater "$want"
  else halt_d; exit 1; fi
fi
while true; do
  sleep $TICK
  alive || start_d
  guardrun
  playcap
  emucap
  mp4cap
  mccap
  agpucap
  webcap
  wppcap
  wikicap
  bg_cap; bg_take   # VIDBG_V2
  bg_req && bg_stop   # VIDBG_V1
  [ -f "$UP/TWEAK" ] && tweak
  [ -f "$UP/PLAY" ] && play
  [ -f "$UP/EMU" ] && emurun
  [ -f "$UP/MP4" ] && mp4run
  [ -f "$UP/MC" ] && mcrun
  [ -f "$UP/AGPU" ] && agpurun
  resume_prep
  [ -f "$UP/FREE" ] && mkroom
  [ -f "$UP/READY" ] && apply
  [ -f "$UP/WPPREP" ] && wppre
  [ -f "$UP/GALZOOM" ] && galzoom
  [ -f "$UP/GALPREP" ] && galre
  [ -f "$UP/GALEDIT" ] && galedit
  [ -f "$UP/WIKIPREP" ] && wikire
  bg_req || bg_poll   # VIDBG_V1
done
