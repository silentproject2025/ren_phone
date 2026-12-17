#!/usr/bin/env python3
# VID_FREERAM_V1: saat memutar video, matikan layanan Luckfox yang tidak dipakai (Samba + telnet) supaya RAM bebas bertambah.
# Layanan itu hidup lagi sendiri setelah Luckfox di-reboot. adbd, getty, dan splfsd tidak disentuh.
# Jalankan dari root repo ren_phone:  python3 apply_vid_freeram.py
import sys, os
F = "firmware/spi_link/luckfox/updater.sh"
if not os.path.isfile(F):
    sys.exit("Jalankan dari root repo ren_phone.")
s = open(F, encoding="utf-8", newline="").read()
if "VID_FREERAM_V1" in s:
    sys.exit("Patch sudah terpasang.")
nl = "\r\n" if "\r\n" in s else "\n"

def rep(old, new):
    global s
    old, new = old.replace("\n", nl), new.replace("\n", nl)
    if s.count(old) != 1:
        sys.exit("Tidak cocok (ditemukan %d kali):\n%s" % (s.count(old), old[:200]))
    s = s.replace(old, new)

rep('''mp4run() {
''', '''# VID_FREERAM_V1: RAM Luckfox cuma ~33 MB; Samba dan telnet tidak dipakai Accretion tapi memakan beberapa MB.
freeram() { killall smbd smbd-notifyd smbd-cleanupd nmbd telnetd >/dev/null 2>&1; echo "freeram: layanan tak terpakai dimatikan, tersedia $(awk '/MemAvailable/{print $2}' /proc/meminfo) kB" >>"$LOG"; }
mp4run() {
''')
rep('''  halt_d
  "$xv" -f "$ROOT/$vf"''', '''  halt_d
  freeram
  "$xv" -f "$ROOT/$vf"''')

open(F, "w", encoding="utf-8", newline="").write(s)
print("OK: %s diubah (VID_FREERAM_V1)." % F)
