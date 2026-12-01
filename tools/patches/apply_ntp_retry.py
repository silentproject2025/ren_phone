#!/usr/bin/env python3
# apply_ntp_retry.py -- NTP_RETRY_V1
# Jalankan dari root repo:  python3 tools/patches/apply_ntp_retry.py
#
# Masalah: sinkronisasi NTP dicoba SEKALI (budget 5 detik) tepat setelah WiFi tersambung. Kalau DNS/UDP lambat atau pool.ntp.org
# tidak menjawab dalam 5 detik, kode menyerah dan ntpSynced tetap false SELAMANYA (sampai WiFi disambung ulang), walaupun SNTP di
# latar belakang akhirnya berhasil -- tidak ada yang mengecek lagi. Akibatnya jam Home "--:--" dan app Satelit menunggu terus.
# Perbaikan: (1) tiga server sekaligus (pool.ntp.org, time.google.com, time.cloudflare.com); (2) selama WiFi tersambung dan
# belum sinkron, dicek ulang dengan jeda 10/20/40/60 detik dan SNTP dinyalakan ulang. Aman dijalankan ulang.
import os, sys

MARK = "NTP_RETRY_V1"
PH = os.path.join("firmware", "phone", "phone.ino")
CL = "CHANGELOG.md"

def rd(p):
    with open(p, encoding="utf-8", newline="") as f: return f.read()
def wr(p, s):
    with open(p, "w", encoding="utf-8", newline="") as f: f.write(s)
def sub(s, old, new, label):
    n = s.count(old)
    if n != 1: sys.exit("GAGAL: pola '%s' cocok %d kali (harus 1). Tidak ada berkas diubah." % (label, n))
    return s.replace(old, new)

def main():
    for p in (PH, CL):
        if not os.path.exists(p): sys.exit("GAGAL: %s tidak ada. Jalankan dari root repo." % p)
    raw = rd(PH)
    if MARK in raw: print("Sudah diterapkan (%s)." % MARK); return
    nl = "\r\n" if "\r\n" in raw else "\n"
    p = raw.replace("\r\n", "\n")
    p = sub(p, "bool wifiConnecting=false, ntpSyncing=false, wifiAnnounceResult=false;\n",
        "bool wifiConnecting=false, ntpSyncing=false, wifiAnnounceResult=false;\n"
        "unsigned long ntpRetryMs=0; uint8_t ntpTries=0;   // NTP_RETRY_V1: coba ulang sinkron NTP bila gagal\n", "deklarasi")
    p = sub(p, "      configTime(GMT_OFFSET,DST_OFFSET,NTP_SERVER); // async jg (cuma nyalain SNTP di background, gak nunggu)\n"
               "      ntpSyncing=true; ntpSyncStartMs=millis();\n",
        "      configTime(GMT_OFFSET,DST_OFFSET,NTP_SERVER,\"time.google.com\",\"time.cloudflare.com\"); // async jg (cuma nyalain SNTP di background, gak nunggu)  // NTP_RETRY_V1: 3 server\n"
        "      ntpSyncing=true; ntpSyncStartMs=millis(); ntpTries=0;\n", "configTime awal")
    p = sub(p, "    if(getLocalTime(&tmChk,5)){\n      ntpSynced=true; ntpSyncing=false;\n"
               "    } else if(millis()-ntpSyncStartMs>5000){ // budget sama kaya versi lama\n"
               "      ntpSyncing=false; // nyerah -- ntpSynced tetap false, jam di Home cuma nampilin \"--:--\"\n    }\n  }\n}\n",
        "    if(getLocalTime(&tmChk,5)){\n      ntpSynced=true; ntpSyncing=false; ntpTries=0;\n"
        "    } else if(millis()-ntpSyncStartMs>5000){ // budget sama kaya versi lama\n"
        "      ntpSyncing=false; // menyerah utk SEKARANG -- dicoba lagi di bawah (NTP_RETRY_V1), jam Home \"--:--\" sementara\n"
        "      ntpRetryMs=millis();\n    }\n  }\n"
        "  // NTP_RETRY_V1: WiFi tersambung tapi belum sinkron -> cek ulang (SNTP latar belakang mungkin sudah berhasil) lalu nyalakan ulang\n"
        "  if(wifiConnected && !ntpSynced && !ntpSyncing){\n"
        "    unsigned long gap = ntpTries<3 ? (10000UL<<ntpTries) : 60000UL;     // 10s, 20s, 40s, lalu tiap 60s\n"
        "    if(millis()-ntpRetryMs>gap){\n"
        "      struct tm tmRe;\n"
        "      if(getLocalTime(&tmRe,5)){ ntpSynced=true; ntpTries=0; }\n"
        "      else {\n"
        "        configTime(GMT_OFFSET,DST_OFFSET,NTP_SERVER,\"time.google.com\",\"time.cloudflare.com\");\n"
        "        ntpSyncing=true; ntpSyncStartMs=millis();\n"
        "        if(ntpTries<250) ntpTries++;\n"
        "      }\n"
        "      ntpRetryMs=millis();\n"
        "    }\n  }\n}\n", "loop sinkron")
    c = rd(CL); cnl = "\r\n" if "\r\n" in c else "\n"; c = c.replace("\r\n", "\n")
    c = sub(c, "## Unreleased\n",
        "## Unreleased\n"
        "- Fix: NTP clock sometimes never appeared (NTP_RETRY_V1). Time sync was attempted once, 5 s after WiFi connected; if the pool did not answer in time the code gave up "
        "and `ntpSynced` stayed false until the next WiFi reconnect, even if background SNTP succeeded later (Home clock `--:--`, Satellites app waiting for the clock). "
        "Now three servers are configured (`pool.ntp.org`, `time.google.com`, `time.cloudflare.com`) and, while WiFi is connected and the clock is not synced, "
        "`wifiConnectStep()` re-checks and restarts SNTP after 10 / 20 / 40 s and then every 60 s.\n", "changelog")
    wr(PH, p.replace("\n", nl)); wr(CL, c.replace("\n", cnl))
    print("OK: %s diterapkan." % MARK)
main()
