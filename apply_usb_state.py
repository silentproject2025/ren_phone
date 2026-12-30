#!/usr/bin/env python3
# USBSTATE_V1: deteksi PC dari status USB kernel (/sys/class/udc/*/state), bukan dari laporan HID percobaan.
# FS_HID dengan data kosong = tanya status. Daemon lama membalas FS_EBADOP -> HP memakai cara lama.
# Pakai (dari root repo): python3 apply_usb_state.py
import sys, pathlib

SRV = pathlib.Path("firmware/spi_link/luckfox/splfs_server.h")
TERM = pathlib.Path("firmware/phone/term_renphone.ino")
hasil = {}

def ganti(p, lama, baru):
    s = hasil.get(p) or p.read_text()
    if "USBSTATE_V1" in p.read_text():
        sys.exit("GAGAL: patch sudah pernah dipasang")
    if s.count(lama) != 1:
        sys.exit("GAGAL %s: pola ketemu %d, harusnya 1" % (p, s.count(lama)))
    hasil[p] = s.replace(lama, baru)

ganti(SRV,
'''    if (q.arg > 1 || !q.dlen || q.dlen % sz) r.status = FS_EBADOP;
''',
'''    if (!q.arg && !q.dlen) {                 // USBSTATE_V1: OK = PC sudah mengenali, EIO = belum
      char st[32] = "", p[300];
      DIR* d = opendir("/sys/class/udc");
      struct dirent* e;
      while (d && (e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "/sys/class/udc/%s/state", e->d_name);
        FILE* f = fopen(p, "r");
        if (f) { if (!fgets(st, sizeof st, f)) st[0] = 0; fclose(f); }
        break;
      }
      if (d) closedir(d);
      if (!st[0]) r.status = FS_EBADOP;                      // tak terbaca: HP pakai cara lama
      else if (access("/dev/hidg0", F_OK) != 0) r.status = FS_ENOENT;   // mode HID belum dipasang
      else r.status = strncmp(st, "configured", 10) ? FS_EIO : FS_OK;
    }
    else if (q.arg > 1 || !q.dlen || q.dlen % sz) r.status = FS_EBADOP;
''')

ganti(TERM,
'''  const int st = lfxSD.hid(1, zero, 4);
''',
'''  int st = lfxSD.hid(0, nullptr, 0);               // USBSTATE_V1: tanya status ke kernel
  const bool pasti = st != FS_EBADOP;
  if (!pasti) st = lfxSD.hid(1, zero, 4);          // daemon Luckfox lama
''')

ganti(TERM,
'''    if (ok < 2) ok++;                              // dua kali berturut = benar-benar ada komputer
''',
'''    if (pasti) ok = 2;                             // "configured" cukup sekali
    else if (ok < 2) ok++;                         // cara lama: dua kali berturut
''')

for p, s in hasil.items():
    p.write_text(s)
    print("ok", p)
