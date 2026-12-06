#!/usr/bin/env python3
# apply_home_show_theme_backup.py -- HOME_SHOW_V1  (target: firmware/phone/phone.ino)
# Theme dan Backup & Restore sekarang tampil di grid Home secara default (dulu disembunyikan).
# Yang tetap tersembunyi: Atur Home (Home Layout) dan Opsi Developer (ada di Setting > Sistem).
# HP yang sudah punya layout Home tersimpan (NVS "homelay"): sekali saja Theme dan Backup ditampilkan lagi
# (kunci NVS "hmv" = 1 setelah itu, jadi kalau kamu menyembunyikannya sendiri, pilihanmu dihormati).
# Idempotent. Jalankan dari ROOT repo:  python3 tools/patches/ui-and-misc/apply_home_show_theme_backup.py
import os, sys
P = os.path.join("firmware", "phone", "phone.ino")
if not os.path.exists(P): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % P)
s = open(P, encoding="utf-8", newline="").read()
if "HOME_SHOW_V1" in s:
    print("sudah terpasang (HOME_SHOW_V1)"); sys.exit(0)
def rep(old, new):
    global s
    if s.count(old) != 1: sys.exit("GAGAL: anchor tidak ditemukan/ganda:\n" + old[:120])
    s = s.replace(old, new, 1)
# 1) default: hanya Atur Home dan Opsi Developer yang tersembunyi
rep("homeHide[i]=(apps[i].screen==SCR_HOMEEDIT || apps[i].screen==SCR_BACKUP || apps[i].screen==SCR_DEVOPT || apps[i].screen==SCR_THEME); }   // THEME_BUILTIN_V1",
    "homeHide[i]=(apps[i].screen==SCR_HOMEEDIT || apps[i].screen==SCR_DEVOPT); }   // THEME_BUILTIN_V1; HOME_SHOW_V1: Backup & Theme tampil default")
# 2) forward declaration + migrasi satu kali untuk layout yang sudah tersimpan
rep("void homeLayoutLoad(){\n  homeLayoutLoaded=true;",
    "void homeLayoutSave();   // HOME_SHOW_V1\nvoid homeLayoutLoad(){\n  homeLayoutLoaded=true;")
rep("  size_t n=pr.getBytesLength(\"ord\");\n  if(n>0 && n<=64){",
    "  bool homeMig=false;   // HOME_SHOW_V1\n  size_t n=pr.getBytesLength(\"ord\");\n  if(n>0 && n<=64){")
rep("    for(int i=0;i<APP_COUNT;i++) if(!used[i]) homeOrder[w++]=i;   // app baru: ke akhir, aturan default\n  }\n  pr.end();\n  homeLayoutRebuildVis();",
    "    for(int i=0;i<APP_COUNT;i++) if(!used[i]) homeOrder[w++]=i;   // app baru: ke akhir, aturan default\n"
    "    if(pr.getUChar(\"hmv\",0)<1){   // HOME_SHOW_V1: sekali saja, tampilkan Backup & Theme di layout lama\n"
    "      for(int i=0;i<APP_COUNT;i++) if(apps[i].screen==SCR_BACKUP || apps[i].screen==SCR_THEME) homeHide[i]=false;\n"
    "      homeMig=true;\n    }\n  }\n  pr.end();\n  if(homeMig) homeLayoutSave();   // HOME_SHOW_V1 (menulis kunci hmv=1)\n  homeLayoutRebuildVis();")
rep("  pr.putULong64(\"hid\",hid);\n", "  pr.putULong64(\"hid\",hid);\n  pr.putUChar(\"hmv\",1);   // HOME_SHOW_V1\n")
open(P, "w", encoding="utf-8", newline="").write(s)
print("OK: HOME_SHOW_V1 terpasang")
