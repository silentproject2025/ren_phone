#!/usr/bin/env python3
"""LIBS_BAWIN_V1
Perbaikan build profil hemat-ram (dan wifi_dyn_buf=12 di custom) yang gagal dengan:
  #error "WiFi configuration check: WARNING, WIFI_RX_BA_WIN should not be larger than WIFI_DYNAMIC_RX_BUFFER_NUM!"
Sebab: hemat memakai buffer dinamis WiFi 12, sedangkan CONFIG_ESP_WIFI_RX_BA_WIN bawaan 16.
Perbaikan: bila buffer dinamis < 16, RX_BA_WIN ikut diturunkan sama dengan buffer dinamis.

Pakai (dari root repo):  python3 apply_libs_bawin_fix.py
"""
import sys, pathlib
F = pathlib.Path(".github/workflows/build-arduino-libs.yml")
MARK = "LIBS_BAWIN_V1"
OLD = '                echo "CONFIG_ESP_WIFI_DYNAMIC_TX_BUFFER_NUM=${{ env.EFF_WIFI_DYN }}" ;;\n'
NEW = ('                echo "CONFIG_ESP_WIFI_DYNAMIC_TX_BUFFER_NUM=${{ env.EFF_WIFI_DYN }}"\n'
       '                # ' + MARK + ': RX_BA_WIN (bawaan 16) tidak boleh > DYNAMIC_RX_BUFFER_NUM (cek #error di esp_wifi)\n'
       '                if [ "${{ env.EFF_WIFI_DYN }}" -lt 16 ]; then echo "CONFIG_ESP_WIFI_RX_BA_WIN=${{ env.EFF_WIFI_DYN }}"; fi ;;\n')
if not F.exists(): sys.exit(f"{F} tidak ada -- jalankan dari root repo")
s = F.read_text(encoding="utf-8")
if MARK in s: print("= sudah terpasang, dilewati"); sys.exit(0)
if s.count(OLD) != 1: sys.exit(f"GAGAL: potongan ditemukan {s.count(OLD)}x (harus 1x). Tidak ada file yang diubah.")
F.write_text(s.replace(OLD, NEW), encoding="utf-8"); print("+ patched", F)
