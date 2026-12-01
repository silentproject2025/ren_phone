#!/usr/bin/env python3
# apply_wificsi_app.py -- WCSI_V1
# Jalankan dari root repo:  python3 tools/patches/apply_wificsi_app.py
#
# Memasang app baru "WiFi CSI" (SCR_WCSI, ikon 'u') yang kodenya sudah ada di
#   firmware/phone/wificsi_core.h        (pemrosesan sinyal; teruji di PC: tests/wificsi/run.sh)
#   firmware/phone/wificsi_renphone.ino  (capture CSI, ping gateway, UI 5 tab, rekam SD)
# Yang dikerjakan skrip ini (hanya integrasi):
#   1. phone.ino: enum SCR_WCSI, prototipe, entri apps[], APP_COUNT 50 -> 51, ikon 'u', kategori Sistem,
#      dan SCR_WCSI ditambahkan ke daftar layar yang menerima event JARI DILEPAS.
#   2. features_renphone.ino: wcsiPoll() dipanggil dari featuresLoopPoll().
#   3. build-firmware.yml: cp untuk wificsi_core.h dan wificsi_renphone.ino.
#   4. Kamus bahasa, CHANGELOG, docs.
# Aman dijalankan ulang (cek penanda). Jika satu pola tidak cocok, TIDAK ADA berkas yang diubah.
import os, re, sys, subprocess

MARK = "WCSI_V1"
PH   = os.path.join("firmware", "phone", "phone.ino")
FT   = os.path.join("firmware", "phone", "features_renphone.ino")
WI   = os.path.join("firmware", "phone", "wificsi_renphone.ino")
WC   = os.path.join("firmware", "phone", "wificsi_core.h")
WF   = os.path.join(".github", "workflows", "build-firmware.yml")
CL   = "CHANGELOG.md"
DOC  = os.path.join("docs", "features", "system-ui.md")
PAIRS = os.path.join("tools", "i18n_pairs.txt")
TREAD = os.path.join("tests", "README.md")

def rd(p):
    with open(p, encoding="utf-8", newline="") as f:
        return f.read()

def wr(p, s):
    with open(p, "w", encoding="utf-8", newline="") as f:
        f.write(s)

def sub(s, old, new, label):
    n = s.count(old)
    if n != 1:
        sys.exit("GAGAL: pola '%s' cocok %d kali (harus 1). Tidak ada berkas diubah." % (label, n))
    return s.replace(old, new)

def norm(s):
    nl = "\r\n" if "\r\n" in s else "\n"
    return s.replace("\r\n", "\n"), nl

def main():
    for p in (PH, FT, WF, CL, DOC, PAIRS, TREAD, WI, WC):
        if not os.path.exists(p):
            sys.exit("GAGAL: %s tidak ada. Jalankan dari root repo (dan pastikan wificsi_core.h + wificsi_renphone.ino sudah disalin)." % p)
    if MARK in rd(PH):
        print("Sudah diterapkan (%s)." % MARK); return

    # ---------- phone.ino
    p, pnl = norm(rd(PH))
    p = sub(p, "              SCR_SAT };\n",
        "              SCR_SAT,\n"
        "              // WiFi CSI: amplitudo/fase/waterfall + gerak/kehadiran/napas -- lihat wificsi_renphone.ino + wificsi_core.h  // WCSI_V1\n"
        "              SCR_WCSI };\n", "enum")
    p = sub(p,
        "void satEnter(); void satExit(); void drawSat(LGFX_Sprite&); void satTouch(int,int,bool,bool); void satPoll();   // SAT_APP_V1\n",
        "void satEnter(); void satExit(); void drawSat(LGFX_Sprite&); void satTouch(int,int,bool,bool); void satPoll();   // SAT_APP_V1\n"
        "void wcsiEnter(); void wcsiExit(); void drawWcsi(LGFX_Sprite&); void wcsiTouch(int,int,bool,bool); void wcsiPoll();   // WCSI_V1\n", "proto")
    p = sub(p,
        "  { \"Satelit\", 's', 0, satEnter, satExit, drawSat, satTouch, SCR_SAT },\n};\n",
        "  { \"Satelit\", 's', 0, satEnter, satExit, drawSat, satTouch, SCR_SAT },\n"
        "  // ---- WiFi CSI: amplitudo, fase, waterfall, deteksi gerak/napas, rekam ke SD ----  // WCSI_V1\n"
        "  { \"WiFi CSI\", 'u', 0, wcsiEnter, wcsiExit, drawWcsi, wcsiTouch, SCR_WCSI },\n};\n", "apps[]")
    p = sub(p, "#define APP_COUNT (50 - RP_NASA_N)", "#define APP_COUNT (51 - RP_NASA_N)", "APP_COUNT")
    p = sub(p, "    case 's': { // SAT_APP_V1: Satelit: badan + dua panel surya + antena\n",
        "    case 'u': { // WCSI_V1: WiFi CSI: tiga busur sinyal + titik\n"
        "      int rr=max(8,r-6); int by=cy+rr/2;\n"
        "      for(int k=1;k<=3;k++){ int ro=rr*k/3+1, ri=ro-max(2,rr/8); s.fillArc(cx,by,ri,ro,225.0f,315.0f,ic); }\n"
        "      nyxAaCircle(s, cx,by,max(2,rr/8),ic);\n"
        "      break;\n"
        "    }\n"
        "    case 's': { // SAT_APP_V1: Satelit: badan + dua panel surya + antena\n", "ikon")
    p = sub(p, "curScreen()==SCR_BACKUP || curScreen()==SCR_OWNER || curScreen()==SCR_MUSIC || curScreen()==SCR_DEVOPT || curScreen()==SCR_SAT){",
        "curScreen()==SCR_BACKUP || curScreen()==SCR_OWNER || curScreen()==SCR_MUSIC || curScreen()==SCR_DEVOPT || curScreen()==SCR_SAT || curScreen()==SCR_WCSI){", "event-lepas")
    p = sub(p, "    case SCR_ABOUT: case SCR_OWNER: case SCR_HOMEEDIT: case SCR_REMOTE: case SCR_BACKUP: case SCR_DEVOPT:\n      return 5; // Sistem",
        "    case SCR_ABOUT: case SCR_OWNER: case SCR_HOMEEDIT: case SCR_REMOTE: case SCR_BACKUP: case SCR_DEVOPT: case SCR_WCSI:\n      return 5; // Sistem", "kategori")

    # ---------- features_renphone.ino
    f, fnl = norm(rd(FT))
    f = sub(f, "  satPoll();        // SAT_APP_V1: app Satelit (sat_renphone.ino)\n",
        "  satPoll();        // SAT_APP_V1: app Satelit (sat_renphone.ino)\n"
        "  wcsiPoll();       // WCSI_V1: app WiFi CSI (wificsi_renphone.ino)\n", "featuresLoopPoll")

    # ---------- workflow
    w, wnl = norm(rd(WF))
    m = re.search(r"^( *)cp firmware/phone/sat_renphone\.ino build_sketch/.*$", w, re.M)
    if not m:
        sys.exit("GAGAL: baris cp sat_renphone.ino tidak ketemu di %s. Tidak ada berkas diubah." % WF)
    if "wificsi_renphone.ino" in w or "wificsi_core.h" in w:
        sys.exit("GAGAL: wificsi_* sudah ada di workflow tapi penanda belum. Periksa manual.")
    ind = m.group(1)
    w = (w[:m.end()] + "\n" + ind + "cp firmware/phone/wificsi_core.h build_sketch/        # WCSI_V1: pemrosesan sinyal app WiFi CSI"
         + "\n" + ind + "cp firmware/phone/wificsi_renphone.ino build_sketch/   # WCSI_V1: app WiFi CSI" + w[m.end():])

    # ---------- kamus bahasa
    pr, prnl = norm(rd(PAIRS))
    new_pairs = [("Mulai", "Start"), ("Henti", "Stop"), ("Rek", "Rec"), ("JEDA", "PAUSED"),
                 ("Ketuk Mulai", "Tap Start"), ("Menunggu paket CSI...", "Waiting for CSI packets..."),
                 ("fase (rad)", "phase (rad)"), ("Ada gerak", "Motion"), ("Baru ada gerak", "Just moved"),
                 ("Ada orang (diam)", "Person (still)"), ("Kosong", "Empty"), ("Menganalisis...", "Analysing..."),
                 ("Menunggu paket", "Waiting for packets"), ("Ketuk Mulai untuk membaca CSI", "Tap Start to read CSI"),
                 ("Aktifkan wifi_csi di Build Arduino Libs", "Enable wifi_csi in Build Arduino Libs"),
                 ("Sambungkan WiFi dulu", "Connect to WiFi first"), ("Gerak", "Motion"), ("Napas", "Breathing"),
                 ("diam", "still"), ("Batal", "Cancel"), ("Kalibrasi", "Calibrate"), ("Sens", "Sens"),
                 ("Kalibrasi saat ruangan kosong", "Calibrate while the room is empty"),
                 ("Gerak 30 dtk", "Motion 30 s"), ("Spektrum napas", "Breathing spectrum"),
                 ("Kanal", "Channel"), ("Paket/dtk", "Packets/s"), ("Paket", "Packets"),
                 ("mati (hanya beacon)", "off (beacons only)"), ("Sumber", "Source"), ("hanya router", "router only"),
                 ("semua pengirim", "all senders"), ("Filter CSI", "CSI filter"), ("halus (aktif)", "smooth (on)"),
                 ("mentah", "raw"), ("baris", "rows"), ("SD tidak ada", "No SD card"), ("SD gagal menulis", "SD write failed"),
                 ("Mulai dulu", "Start first"), ("Rekaman disimpan", "Recording saved"),
                 ("Kosongkan ruangan 15 dtk", "Keep the room empty for 15 s"), ("Kalibrasi tersimpan", "Calibration saved"),
                 ("WiFi belum terhubung", "WiFi not connected"), ("WiFi terputus", "WiFi disconnected"),
                 ("CSI belum aktif di build ini", "CSI is not enabled in this build"), ("Ping gateway gagal", "Gateway ping failed")]
    have = set(l.split(" ::: ")[0] for l in pr.split("\n") if " ::: " in l and not l.startswith("#"))
    add = ["# --- WiFi CSI (WCSI_V1) ---"] + ["%s ::: %s" % (k, v) for k, v in new_pairs if k not in have]
    pr = pr.rstrip("\n") + "\n" + "\n".join(add) + "\n"

    # ---------- changelog + docs + tests README
    c, cnl = norm(rd(CL))
    c = sub(c, "## Unreleased\n",
        "## Unreleased\n"
        "- New: WiFi CSI app (WCSI_V1). *WiFi CSI* (System category, icon `u`) reads the Channel State Information of the packets your router sends to the phone and shows it in five tabs: "
        "**Amp** (amplitude of the 52 LLTF subcarriers with a 3 s min/max envelope), **Heat** (waterfall subcarrier x time, *Delta* = difference from each subcarrier's mean or *Abs*), "
        "**Fase** (sanitised phase: unwrapped, linear slope and offset removed, plus a moving average), **Orang** (motion / presence / breathing: 15 s calibration saved per router, "
        "sensitivity 1-5, adaptive threshold, 30 s motion graph, 0.10-0.50 Hz breathing spectrum) and **Info** (SSID, BSSID, channel and width, PHY class, RSSI, noise, packets per second, counters, settings). "
        "Also: **Rek** records the raw I/Q of all 52 subcarriers to `/csi/csi_*.csv` on the SD card, tapping a graph pauses it, a raw lwIP ICMP socket pings the gateway (off / 10 / 25 / 50 / 100 ms) so packets arrive steadily, "
        "packets can be limited to the router (source MAC = BSSID), and the CSI channel filter can be switched on. "
        "The WiFi callback only copies the buffer into a 64-slot queue in PSRAM; all computing runs in the main loop. The motion score uses the RMS of the bin-to-bin difference (not the standard deviation) "
        "so slow breathing does not count as motion. Signal processing is in `wificsi_core.h` and checked on a PC with synthetic signals (`tests/wificsi/run.sh`). "
        "New files `wificsi_core.h`, `wificsi_renphone.ino` (registered in `build-firmware.yml`), new `SCR_WCSI` and `apps[]` entry (`APP_COUNT` 50 -> 51), icon symbol `u`, `wcsiPoll()` in `featuresLoopPoll()`. "
        "Needs `CONFIG_ESP_WIFI_CSI_ENABLED` in the custom core libraries (input `wifi_csi` of Build Arduino Libs); without it the app shows a message. "
        "Not yet compiled on the real build or tested on a device.\n", "changelog")
    d, dnl = norm(rd(DOC))
    d = d.rstrip("\n") + (
        "\n\n## WiFi CSI app (WCSI_V1) `BETA`\n\n"
        "Not yet compiled on the real build or tested on a device. The signal processing is tested on a PC with synthetic signals (`tests/wificsi/run.sh`).\n\n"
        "The **WiFi CSI** app (System category) shows what the WiFi radio measures about the channel between your router and the phone. It needs WiFi in station mode and the custom core libraries built with `wifi_csi` on "
        "(see [Building](../building.md)). It starts by itself when you open it; **Mulai/Henti** starts and stops it. Tabs:\n\n"
        "| Tab | Shows |\n|---|---|\n"
        "| **Amp** | Amplitude of the 52 subcarriers (-26 ... +26). Bright line = now, dim lines = min/max of the last ~3 s. Tap the graph to pause / resume. |\n"
        "| **Heat** | Waterfall, newest row on top. **Delta** (default) colours each cell by its difference from that subcarrier's mean, so movement shows as colour changes; **Abs** uses absolute amplitude. |\n"
        "| **Fase** | Phase per subcarrier after unwrapping and removing the linear slope and offset (these come from timing and frequency offsets, not from the room). |\n"
        "| **Orang** | State (empty / motion / just moved / person still / analysing / waiting for packets), motion score as a multiple of the threshold, breathing rate, 30 s motion graph and the breathing spectrum. **Kalibrasi** needs about 15 s with the room empty and is remembered per router; **-** / **+** set the sensitivity 1-5. Breathing is only calculated after 20 s without motion. |\n"
        "| **Info** | SSID, BSSID, channel, width, PHY class, RSSI, noise, packet rate and counters (used / dropped by the filter / dropped by the queue). Tap **Ping** to change the gateway ping interval, **Sumber** to switch between router-only and all senders, **Filter CSI** to switch the hardware channel filter (restarts capture). |\n\n"
        "**Rek** records every accepted packet as one CSV row (`ms,rssi,noise,sig,cwb,ch,len`, then `re,im` for each of the 52 subcarriers, order -26 ... -1, +1 ... +26) to `/csi/csi_YYYYMMDD_HHMMSS.csv` on the SD card, so amplitude and phase can be computed offline. "
        "Recording stops when you leave the app. Expect roughly 15-20 KB/s at 50 packets per second.\n\n"
        "**Limits.** Only the legacy long training field (LLTF, 20 MHz) is used. Motion and presence need a calibration in your room and depend on the router distance; breathing needs the phone to stay still, one person within about 1-3 m who stays still for 30 s. "
        "It does not show pose or position and cannot see through walls. Recording and the pings add load; if internal RAM gets tight, turn the ping off in *Info*.\n")
    t, tnl = norm(rd(TREAD))
    t = sub(t, "| WiFi Sensing | `tests/wifisense/` |",
        "| WiFi CSI | `tests/wificsi/` | `wificsi_core.h` on synthetic CSI: parsing, phase sanitising, calibration, motion, breathing rate, packet filter |\n"
        "| WiFi Sensing | `tests/wifisense/` |", "tests-tabel")
    t = sub(t, "# WiFi Sensing (uses $TMPDIR; needs g++)\n",
        "# WiFi CSI (uses $TMPDIR; needs g++)\nsh tests/wificsi/run.sh\n\n# WiFi Sensing (uses $TMPDIR; needs g++)\n", "tests-perintah")

    # ---------- tulis semua (hanya setelah semua pola cocok)
    wr(PH, p.replace("\n", pnl)); wr(FT, f.replace("\n", fnl)); wr(WF, w.replace("\n", wnl))
    wr(PAIRS, pr.replace("\n", prnl)); wr(CL, c.replace("\n", cnl)); wr(DOC, d.replace("\n", dnl)); wr(TREAD, t.replace("\n", tnl))
    gen = os.path.join("tools", "gen_i18n.py")
    if os.path.exists(gen):
        subprocess.run([sys.executable, gen], check=False)
    print("OK: %s diterapkan." % MARK)

main()
