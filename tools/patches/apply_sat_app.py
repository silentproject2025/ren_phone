#!/usr/bin/env python3
# apply_sat_app.py -- SAT_APP_V1
# Jalankan dari root repo:  python3 tools/patches/apply_sat_app.py
#
# Memasang app baru "Satelit" (satellite tracker: TLE CelesTrak + SGP4 di perangkat, SCR_SAT, ikon 's') yang kodenya sudah ada di
#   firmware/phone/sat_core.h        (TLE, SGP4, prediksi lintasan; teruji di PC: tests/sat/run.sh)
#   firmware/phone/sat_renphone.ino  (UI + jaringan)
# Yang dikerjakan skrip ini (hanya integrasi):
#   1. phone.ino: enum SCR_SAT, prototipe, entri apps[], APP_COUNT 49 -> 50, ikon 's', dan SCR_SAT ditambahkan ke daftar layar
#      yang menerima event JARI DILEPAS (ketukan diproses saat lepas supaya geser = gulir daftar).
#   2. features_renphone.ino: satPoll() dipanggil dari featuresLoopPoll().
#   3. build-firmware.yml: cp untuk sat_core.h dan sat_renphone.ino.
#   4. Kamus bahasa, CHANGELOG, docs.
# Aman dijalankan ulang (cek penanda). Jika satu pola tidak cocok, TIDAK ADA berkas yang diubah.
import os, re, sys, subprocess

MARK = "SAT_APP_V1"
PH   = os.path.join("firmware", "phone", "phone.ino")
FT   = os.path.join("firmware", "phone", "features_renphone.ino")
SI   = os.path.join("firmware", "phone", "sat_renphone.ino")
SC   = os.path.join("firmware", "phone", "sat_core.h")
WF   = os.path.join(".github", "workflows", "build-firmware.yml")
CL   = "CHANGELOG.md"
DOC  = os.path.join("docs", "features", "system-ui.md")
PAIRS = os.path.join("tools", "i18n_pairs.txt")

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
    for p in (PH, FT, WF, CL, DOC, PAIRS, SI, SC):
        if not os.path.exists(p):
            sys.exit("GAGAL: %s tidak ada. Jalankan dari root repo (dan pastikan sat_core.h + sat_renphone.ino sudah disalin)." % p)
    if MARK in rd(PH):
        print("Sudah diterapkan (%s)." % MARK); return

    # ---------- phone.ino
    p, pnl = norm(rd(PH))
    p = sub(p, "              SCR_FLIGHT };\n",
        "              SCR_FLIGHT,\n"
        "              // Satelit: TLE CelesTrak + SGP4 di perangkat -- lihat sat_renphone.ino + sat_core.h  // SAT_APP_V1\n"
        "              SCR_SAT };\n", "enum")
    p = sub(p,
        "void fltEnter(); void fltExit(); void drawFlt(LGFX_Sprite&); void fltTouch(int,int,bool,bool); void fltPoll();   // FLIGHT_APP_V1\n",
        "void fltEnter(); void fltExit(); void drawFlt(LGFX_Sprite&); void fltTouch(int,int,bool,bool); void fltPoll();   // FLIGHT_APP_V1\n"
        "void satEnter(); void satExit(); void drawSat(LGFX_Sprite&); void satTouch(int,int,bool,bool); void satPoll();   // SAT_APP_V1\n", "proto")
    p = sub(p,
        "  { \"Pesawat\", 'a', 0, fltEnter, fltExit, drawFlt, fltTouch, SCR_FLIGHT },\n};\n",
        "  { \"Pesawat\", 'a', 0, fltEnter, fltExit, drawFlt, fltTouch, SCR_FLIGHT },\n"
        "  // ---- Satelit: posisi + lintasan di atas kota (TLE CelesTrak, SGP4 di perangkat) ----  // SAT_APP_V1\n"
        "  { \"Satelit\", 's', 0, satEnter, satExit, drawSat, satTouch, SCR_SAT },\n};\n", "apps[]")
    p = sub(p, "#define APP_COUNT (49 - RP_NASA_N)", "#define APP_COUNT (50 - RP_NASA_N)", "APP_COUNT")
    p = sub(p, "    case 'a': { // FLIGHT_APP_V1: Pesawat: dilihat dari atas (badan + sayap + ekor)\n",
        "    case 's': { // SAT_APP_V1: Satelit: badan + dua panel surya + antena\n"
        "      int rr=max(8,r-6);\n"
        "      nyxAaRR(s, cx-rr/4, cy-rr/4, rr/2, rr/2, rr/8+1, ic);\n"
        "      s.fillRect(cx-rr, cy-rr/5, rr*3/4, rr*2/5, ic);\n"
        "      s.fillRect(cx+rr/4, cy-rr/5, rr*3/4, rr*2/5, ic);\n"
        "      s.fillRect(cx-1, cy-rr*2/3, 2, rr*5/12, ic);\n"
        "      s.fillCircle(cx, cy-rr*2/3, max(2,rr/8), ic);\n"
        "      break;\n"
        "    }\n"
        "    case 'a': { // FLIGHT_APP_V1: Pesawat: dilihat dari atas (badan + sayap + ekor)\n", "ikon")
    p = sub(p, "curScreen()==SCR_BACKUP || curScreen()==SCR_OWNER || curScreen()==SCR_MUSIC || curScreen()==SCR_DEVOPT){",
        "curScreen()==SCR_BACKUP || curScreen()==SCR_OWNER || curScreen()==SCR_MUSIC || curScreen()==SCR_DEVOPT || curScreen()==SCR_SAT){", "event-lepas")

    # ---------- features_renphone.ino
    f, fnl = norm(rd(FT))
    f = sub(f, "  fltPoll();        // FLIGHT_APP_V1: app Pesawat (flight_renphone.ino)\n",
        "  fltPoll();        // FLIGHT_APP_V1: app Pesawat (flight_renphone.ino)\n"
        "  satPoll();        // SAT_APP_V1: app Satelit (sat_renphone.ino)\n", "featuresLoopPoll")

    # ---------- workflow
    w, wnl = norm(rd(WF))
    m = re.search(r"^( *)cp firmware/phone/flight_renphone\.ino build_sketch/.*$", w, re.M)
    if not m:
        sys.exit("GAGAL: baris cp flight_renphone.ino tidak ketemu di %s. Tidak ada berkas diubah." % WF)
    if "sat_renphone.ino" in w or "sat_core.h" in w:
        sys.exit("GAGAL: sat_* sudah ada di workflow tapi penanda belum. Periksa manual.")
    ind = m.group(1)
    w = (w[:m.end()] + "\n" + ind + "cp firmware/phone/sat_core.h build_sketch/        # SAT_APP_V1: TLE + SGP4 app Satelit"
         + "\n" + ind + "cp firmware/phone/sat_renphone.ino build_sketch/   # SAT_APP_V1: app Satelit" + w[m.end():])

    # ---------- kamus bahasa
    pr, prnl = norm(rd(PAIRS))
    new_pairs = [("Satelit", "Satellites"), ("Stasiun", "Stations"), ("Sains", "Science"), ("Langit", "Sky"), ("Peta", "Map"),
                 ("Lintasan berikutnya", "Next passes"), ("Kini", "Now"), ("di bawah horizon", "below horizon"),
                 ("Menunggu jam (NTP)", "Waiting for clock (NTP)"), ("Memuat satelit...", "Loading satellites..."),
                 ("Ketuk Muat untuk coba lagi", "Tap Load to retry"), ("Data masih baru", "Data is still fresh"),
                 ("Tidak ada lintasan 24 jam", "No passes in 24 h"), ("Menghitung...", "Calculating..."),
                 ("Jarak", "Distance"), ("Tinggi", "Altitude"), ("hari", "days")]
    have = set(l.split(" ::: ")[0] for l in pr.split("\n") if " ::: " in l and not l.startswith("#"))
    add = ["# --- Satelit (SAT_APP_V1) ---"] + ["%s ::: %s" % (k, v) for k, v in new_pairs if k not in have]
    pr = pr.rstrip("\n") + "\n" + "\n".join(add) + "\n"

    # ---------- changelog + docs
    c, cnl = norm(rd(CL))
    c = sub(c, "## Unreleased\n",
        "## Unreleased\n"
        "- New: Satellites app (SAT_APP_V1). *Satelit* tracks low-orbit satellites from CelesTrak TLEs (`gp.php?GROUP=stations|weather|science&FORMAT=tle`, no key, "
        "cached in NVS `sat`, refreshed when the oldest TLE is > 3 days old and never more often than every 2 h as CelesTrak asks). Positions are computed "
        "ON THE DEVICE with SGP4 (`sat_core.h`, WGS-72, near-earth only: orbital period < 225 min, so GPS/GEO are filtered out) using the NTP clock. "
        "The list shows live elevation/azimuth/altitude; tapping a satellite opens a sky radar (azimuth/elevation, north up, east left) or a world map "
        "with the orbit track, footprint and your city, plus the next 6 passes over the Weather-app city (>= 10 deg peak elevation, next 24 h). "
        "Taps are handled on finger release so dragging scrolls the list (`SCR_SAT` added to the release-event list in the touch dispatch). "
        "The SGP4 port is checked against the official test vector (satellite 00005) in `tests/sat/run.sh`. New files `sat_core.h`, `sat_renphone.ino` "
        "(registered in `build-firmware.yml`), new `SCR_SAT` and `apps[]` entry (`APP_COUNT` 49 -> 50), icon symbol `s`, `satPoll()` in `featuresLoopPoll()`. "
        "Not yet compiled on the real build or tested on a device. The map coastlines are a crude hand-made outline, only for orientation.\n", "changelog")
    d, dnl = norm(rd(DOC))
    d = d.rstrip("\n") + (
        "\n\n## Satellites app (SAT_APP_V1) `BETA`\n\n"
        "Not yet compiled on the real build or tested on a device.\n\n"
        "The **Satelit** app lists low-orbit satellites (pill: *Stasiun* = space stations incl. ISS, *Cuaca* = weather, *Sains* = science incl. Hubble) with their live "
        "elevation, compass direction and altitude as seen from the city chosen in the Weather app. Tap a satellite for details: the **Langit** view is a sky chart "
        "(centre = overhead, north up, east on the left) with the path of the next pass; **Peta** is a world map with the ground track (past 10 min grey, next 90 min "
        "coloured), the satellite's visibility footprint and your city. Below it: elevation, azimuth, range, altitude, speed, sub-satellite point and the next passes "
        "(start time, minutes, peak elevation `elNN`, direction of rising > setting; compass letters U/TL/T/TG/S/BD/B/BL). Needs WiFi once to download orbit data and "
        "the NTP clock; afterwards positions keep working offline until the data gets old (accuracy drops after a few days). **Muat** refreshes the orbit data but "
        "refuses if it is younger than 2 hours, as CelesTrak asks. Only low orbits are supported.\n")

    # ---------- tulis semua (hanya setelah semua pola cocok)
    wr(PH, p.replace("\n", pnl)); wr(FT, f.replace("\n", fnl)); wr(WF, w.replace("\n", wnl))
    wr(PAIRS, pr.replace("\n", prnl)); wr(CL, c.replace("\n", cnl)); wr(DOC, d.replace("\n", dnl))
    gen = os.path.join("tools", "gen_i18n.py")
    if os.path.exists(gen):
        subprocess.run([sys.executable, gen], check=False)
    print("OK: %s diterapkan." % MARK)

main()
