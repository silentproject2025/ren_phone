#!/usr/bin/env python3
# apply_flight_app.py -- FLIGHT_APP_V1
# Jalankan dari root repo:  python3 tools/patches/apply_flight_app.py
#
# Memasang app baru "Pesawat" (flight tracker, SCR_FLIGHT, ikon 'a') yang kodenya sudah ada di
#   firmware/phone/flight_core.h        (parser JSON readsb; teruji di PC: tests/flight/run.sh)
#   firmware/phone/flight_renphone.ino  (UI + jaringan)
# Yang dikerjakan skrip ini (hanya integrasi):
#   1. phone.ino: enum SCR_FLIGHT, prototipe, entri apps[], APP_COUNT 48 -> 49, ikon 'a'.
#   2. features_renphone.ino: fltPoll() dipanggil dari featuresLoopPoll().
#   3. build-firmware.yml: cp untuk flight_core.h dan flight_renphone.ino.
#   4. Kamus bahasa (9 pasangan), CHANGELOG, docs.
# Aman dijalankan ulang (cek penanda). Jika satu pola tidak cocok, TIDAK ADA berkas yang diubah.
import os, re, sys, subprocess

MARK = "FLIGHT_APP_V1"
PH   = os.path.join("firmware", "phone", "phone.ino")
FT   = os.path.join("firmware", "phone", "features_renphone.ino")
FI   = os.path.join("firmware", "phone", "flight_renphone.ino")
FC   = os.path.join("firmware", "phone", "flight_core.h")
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
    for p in (PH, FT, WF, CL, DOC, PAIRS, FI, FC):
        if not os.path.exists(p):
            sys.exit("GAGAL: %s tidak ada. Jalankan dari root repo (dan pastikan flight_core.h + flight_renphone.ino sudah disalin)." % p)
    if MARK in rd(PH):
        print("Sudah diterapkan (%s)." % MARK); return

    # ---------- phone.ino: enum, prototipe, apps[], APP_COUNT, ikon
    p, pnl = norm(rd(PH))
    p = sub(p, "              SCR_WEATHER };\n",
        "              SCR_WEATHER,\n"
        "              // Pesawat: radar ADS-B di sekitar kota Cuaca -- lihat flight_renphone.ino + flight_core.h  // FLIGHT_APP_V1\n"
        "              SCR_FLIGHT };\n", "enum")
    p = sub(p,
        "void wxaEnter(); void wxaExit(); void drawWxa(LGFX_Sprite&); void wxaTouch(int,int,bool,bool);   // WEATHER_APP_V1\n",
        "void wxaEnter(); void wxaExit(); void drawWxa(LGFX_Sprite&); void wxaTouch(int,int,bool,bool);   // WEATHER_APP_V1\n"
        "void fltEnter(); void fltExit(); void drawFlt(LGFX_Sprite&); void fltTouch(int,int,bool,bool); void fltPoll();   // FLIGHT_APP_V1\n", "proto")
    p = sub(p,
        "  { \"Cuaca\", 'x', 0, wxaEnter, wxaExit, drawWxa, wxaTouch, SCR_WEATHER },\n};\n",
        "  { \"Cuaca\", 'x', 0, wxaEnter, wxaExit, drawWxa, wxaTouch, SCR_WEATHER },\n"
        "  // ---- Pesawat: radar ADS-B di sekitar kota Cuaca (airplanes.live) ----  // FLIGHT_APP_V1\n"
        "  { \"Pesawat\", 'a', 0, fltEnter, fltExit, drawFlt, fltTouch, SCR_FLIGHT },\n};\n", "apps[]")
    p = sub(p, "#define APP_COUNT (48 - RP_NASA_N)", "#define APP_COUNT (49 - RP_NASA_N)", "APP_COUNT")
    p = sub(p, "    case 'x': { // WEATHER_APP_V1: Cuaca: matahari di belakang awan\n",
        "    case 'a': { // FLIGHT_APP_V1: Pesawat: dilihat dari atas (badan + sayap + ekor)\n"
        "      int rr=max(8,r-6);\n"
        "      nyxAaRR(s, cx-rr/6, cy-rr, rr/3+1, rr*2, rr/6+1, ic);\n"
        "      s.fillTriangle(cx, cy-rr/4, cx-rr, cy+rr/3, cx-rr/6, cy+rr/6, ic);\n"
        "      s.fillTriangle(cx, cy-rr/4, cx+rr, cy+rr/3, cx+rr/6, cy+rr/6, ic);\n"
        "      s.fillTriangle(cx, cy+rr*2/3, cx-rr/2, cy+rr, cx-rr/12, cy+rr/2, ic);\n"
        "      s.fillTriangle(cx, cy+rr*2/3, cx+rr/2, cy+rr, cx+rr/12, cy+rr/2, ic);\n"
        "      break;\n"
        "    }\n"
        "    case 'x': { // WEATHER_APP_V1: Cuaca: matahari di belakang awan\n", "ikon")

    # ---------- features_renphone.ino: polling
    f, fnl = norm(rd(FT))
    f = sub(f, "  weatherPoll();\n  sysMusDiPoll();",
        "  weatherPoll();\n  fltPoll();        // FLIGHT_APP_V1: app Pesawat (flight_renphone.ino)\n  sysMusDiPoll();", "featuresLoopPoll")

    # ---------- workflow
    w, wnl = norm(rd(WF))
    m = re.search(r"^( *)cp firmware/phone/weather_renphone\.ino build_sketch/.*$", w, re.M)
    if not m:
        sys.exit("GAGAL: baris cp weather_renphone.ino tidak ketemu di %s. Tidak ada berkas diubah." % WF)
    if "flight_renphone.ino" in w or "flight_core.h" in w:
        sys.exit("GAGAL: flight_* sudah ada di workflow tapi penanda belum. Periksa manual.")
    ind = m.group(1)
    w = (w[:m.end()] + "\n" + ind + "cp firmware/phone/flight_core.h build_sketch/        # FLIGHT_APP_V1: parser app Pesawat"
         + "\n" + ind + "cp firmware/phone/flight_renphone.ino build_sketch/   # FLIGHT_APP_V1: app Pesawat" + w[m.end():])

    # ---------- kamus bahasa
    pr, prnl = norm(rd(PAIRS))
    new_pairs = [("Pesawat", "Flights"), ("Muat", "Load"), ("Memuat pesawat...", "Loading flights..."),
                 ("Tidak ada pesawat", "No aircraft nearby"), ("Data tidak dikenali", "Unrecognized data"),
                 ("Gagal konek", "Connection failed"), ("Gagal memuat", "Failed to load"),
                 ("pesawat", "aircraft"), ("lalu", "ago")]
    have = set(l.split(" ::: ")[0] for l in pr.split("\n") if " ::: " in l and not l.startswith("#"))
    add = ["# --- Pesawat (FLIGHT_APP_V1) ---"] + ["%s ::: %s" % (k, v) for k, v in new_pairs if k not in have]
    pr = pr.rstrip("\n") + "\n" + "\n".join(add) + "\n"

    # ---------- changelog + docs
    c, cnl = norm(rd(CL))
    c = sub(c, "## Unreleased\n",
        "## Unreleased\n"
        "- New: Flights app (FLIGHT_APP_V1). *Pesawat* shows a radar of the aircraft around the same city as the Weather app (NVS `wx`), "
        "north up, with rings at 1/3, 2/3 and the full radius (25 / 50 / 100 nautical miles, saved in NVS `flt`). Arrows point along the track; "
        "red = emergency squawk (7500/7600/7700), grey = on the ground. A list sorted by distance (nearest 40) shows callsign, type, altitude/FL, "
        "ground speed, heading and distance; tap a row or an aircraft on the radar to open registration, squawk, vertical rate and km. Refreshes "
        "every 15 s while the app is open. Data: airplanes.live `/v2/point/LAT/LON/NM` (no key, 1 request/s, non-commercial), fallback adsb.fi. "
        "The parser is `flight_core.h` (PC test: `tests/flight/run.sh`). New files `flight_core.h`, `flight_renphone.ino` (registered in `build-firmware.yml`), "
        "new `SCR_FLIGHT` and `apps[]` entry (`APP_COUNT` 48 -> 49), icon symbol `a`, `fltPoll()` in `featuresLoopPoll()`, 9 new translation pairs. "
        "Not yet compiled on the real build or tested on a device; the parser has not been run against a live API response.\n", "changelog")
    d, dnl = norm(rd(DOC))
    d = d.rstrip("\n") + (
        "\n\n## Flights app (FLIGHT_APP_V1) `BETA`\n\n"
        "Not yet compiled on the real build or tested on a device.\n\n"
        "The **Pesawat** app draws the aircraft around the city chosen in the Weather app (north up; centre dot = the city). Arrows show the direction of travel, "
        "red means an emergency squawk, grey means on the ground. The list is sorted by distance; tap a row (or a plane on the radar) for registration, squawk, "
        "vertical rate and distance in km, tap again to close, drag to scroll. The radius button cycles 25 / 50 / 100 nautical miles; **Muat** refreshes now, and the "
        "app refreshes by itself every 15 s while open. Needs WiFi. Data comes from airplanes.live (free, non-commercial, 1 request per second) with adsb.fi as a fallback; "
        "coverage depends on volunteer receivers, so remote areas can look empty. Altitudes are barometric (FL = hundreds of feet above 18 000 ft).\n")

    # ---------- tulis semua (hanya setelah semua pola cocok)
    wr(PH, p.replace("\n", pnl)); wr(FT, f.replace("\n", fnl)); wr(WF, w.replace("\n", wnl))
    wr(PAIRS, pr.replace("\n", prnl)); wr(CL, c.replace("\n", cnl)); wr(DOC, d.replace("\n", dnl))
    gen = os.path.join("tools", "gen_i18n.py")
    if os.path.exists(gen):
        subprocess.run([sys.executable, gen], check=False)
    print("OK: %s diterapkan." % MARK)

main()
