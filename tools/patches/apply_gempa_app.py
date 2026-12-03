#!/usr/bin/env python3
# apply_gempa_app.py -- GEMPA_APP_V1
# Jalankan dari root repo:  python3 tools/patches/apply_gempa_app.py
#
# Memasang app baru "Gempa" (info gempa bumi BMKG, SCR_GEMPA, ikon 'e') yang kodenya ada di
#   firmware/phone/gempa_core.h        (parser JSON BMKG; teruji di PC: tests/gempa/run.sh)
#   firmware/phone/gempa_renphone.ino  (UI + jaringan)
# Skrip ini hanya integrasi: phone.ino (enum, prototipe, apps[], APP_COUNT 52 -> 53, ikon 'e'),
# features_renphone.ino (gmpPoll), build-firmware.yml (cp), kamus bahasa, CHANGELOG, docs.
# Aman dijalankan ulang. Jika satu pola tidak cocok, TIDAK ADA berkas yang diubah.
import os, re, sys, subprocess

MARK = "GEMPA_APP_V1"
PH   = os.path.join("firmware", "phone", "phone.ino")
FT   = os.path.join("firmware", "phone", "features_renphone.ino")
FI   = os.path.join("firmware", "phone", "gempa_renphone.ino")
FC   = os.path.join("firmware", "phone", "gempa_core.h")
WF   = os.path.join(".github", "workflows", "build-firmware.yml")
CL   = "CHANGELOG.md"
DOC  = os.path.join("docs", "features", "system-ui.md")
PAIRS = os.path.join("tools", "i18n_pairs.txt")

def rd(p):
    with open(p, encoding="utf-8", newline="") as f: return f.read()
def wr(p, s):
    with open(p, "w", encoding="utf-8", newline="") as f: f.write(s)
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
            sys.exit("GAGAL: %s tidak ada. Jalankan dari root repo (dan pastikan gempa_core.h + gempa_renphone.ino sudah disalin)." % p)
    if MARK in rd(PH):
        print("Sudah diterapkan (%s)." % MARK); return

    p, pnl = norm(rd(PH))
    p = sub(p, "              SCR_VOICEAI };\n",
        "              SCR_VOICEAI,\n"
        "              // Gempa: info gempa bumi BMKG -- lihat gempa_renphone.ino + gempa_core.h  // GEMPA_APP_V1\n"
        "              SCR_GEMPA };\n", "enum")
    p = sub(p,
        "void fltEnter(); void fltExit(); void drawFlt(LGFX_Sprite&); void fltTouch(int,int,bool,bool); void fltPoll();   // FLIGHT_APP_V1\n",
        "void fltEnter(); void fltExit(); void drawFlt(LGFX_Sprite&); void fltTouch(int,int,bool,bool); void fltPoll();   // FLIGHT_APP_V1\n"
        "void gmpEnter(); void gmpExit(); void drawGmp(LGFX_Sprite&); void gmpTouch(int,int,bool,bool); void gmpPoll();   // GEMPA_APP_V1\n", "proto")
    p = sub(p,
        "  { \"Suara AI\", 'h', 0, vaiEnter, vaiExit, drawVoiceAi, vaiTouch, SCR_VOICEAI },\n};\n",
        "  { \"Suara AI\", 'h', 0, vaiEnter, vaiExit, drawVoiceAi, vaiTouch, SCR_VOICEAI },\n"
        "  // ---- Gempa: gempa terbaru / M5+ / dirasakan dari BMKG ----  // GEMPA_APP_V1\n"
        "  { \"Gempa\", 'e', 0, gmpEnter, gmpExit, drawGmp, gmpTouch, SCR_GEMPA },\n};\n", "apps[]")
    p = sub(p, "#define APP_COUNT (52 - RP_NASA_N)", "#define APP_COUNT (53 - RP_NASA_N)", "APP_COUNT")
    p = sub(p, "    case 'a': { // FLIGHT_APP_V1:",
        "    case 'e': { // GEMPA_APP_V1: Gempa: garis seismograf (zigzag)\n"
        "      int rr=max(8,r-6);\n"
        "      int xs[8]={cx-rr, cx-rr*2/3, cx-rr/3, cx-rr/8, cx+rr/5, cx+rr/2, cx+rr*3/4, cx+rr};\n"
        "      int ys[8]={cy, cy, cy-rr*3/4, cy+rr, cy-rr/2, cy+rr/4, cy, cy};\n"
        "      for(int k=0;k<7;k++){ s.drawLine(xs[k],ys[k],xs[k+1],ys[k+1],ic); s.drawLine(xs[k],ys[k]+1,xs[k+1],ys[k+1]+1,ic); }\n"
        "      break;\n"
        "    }\n"
        "    case 'a': { // FLIGHT_APP_V1:", "ikon")

    f, fnl = norm(rd(FT))
    f = sub(f, "  satPoll();        // SAT_APP_V1: app Satelit (sat_renphone.ino)\n",
        "  satPoll();        // SAT_APP_V1: app Satelit (sat_renphone.ino)\n"
        "  gmpPoll();        // GEMPA_APP_V1: app Gempa (gempa_renphone.ino)\n", "featuresLoopPoll")

    w, wnl = norm(rd(WF))
    m = re.search(r"^( *)cp firmware/phone/sat_renphone\.ino build_sketch/.*$", w, re.M)
    if not m: sys.exit("GAGAL: baris cp sat_renphone.ino tidak ketemu di %s. Tidak ada berkas diubah." % WF)
    if "gempa_renphone.ino" in w or "gempa_core.h" in w:
        sys.exit("GAGAL: gempa_* sudah ada di workflow tapi penanda belum. Periksa manual.")
    ind = m.group(1)
    w = (w[:m.end()] + "\n" + ind + "cp firmware/phone/gempa_core.h build_sketch/        # GEMPA_APP_V1: parser app Gempa"
         + "\n" + ind + "cp firmware/phone/gempa_renphone.ino build_sketch/   # GEMPA_APP_V1: app Gempa" + w[m.end():])

    pr, prnl = norm(rd(PAIRS))
    new_pairs = [("Gempa", "Earthquakes"), ("Terbaru", "Latest"), ("Dirasakan", "Felt"),
                 ("Memuat gempa...", "Loading earthquakes..."), ("Tidak ada data gempa", "No earthquake data"),
                 ("gempa", "quakes")]
    have = set(l.split(" ::: ")[0] for l in pr.split("\n") if " ::: " in l and not l.startswith("#"))
    add = ["# --- Gempa (GEMPA_APP_V1) ---"] + ["%s ::: %s" % (k, v) for k, v in new_pairs if k not in have]
    pr = pr.rstrip("\n") + "\n" + "\n".join(add) + "\n"

    c, cnl = norm(rd(CL))
    c = sub(c, "## Unreleased\n",
        "## Unreleased\n"
        "- New: Earthquake app (GEMPA_APP_V1). *Gempa* shows earthquake data from BMKG open data (`data.bmkg.go.id/DataMKG/TEWS/`, no key): "
        "tab *Terbaru* (`autogempa.json`), *M5+* (`gempaterkini.json`, last 15 events M 5.0+) and *Dirasakan* (`gempadirasakan.json`, last 15 felt events); the tab is saved in NVS `gmp`. "
        "Each row shows magnitude (colour by strength, red = tsunami potential or M 6+), date and time, depth and region; tap a row for the full region, tsunami potential, "
        "where it was felt, time, coordinates and the distance to the Weather city. Refreshes every 60 s while open. The parser is `gempa_core.h` (PC test: `tests/gempa/run.sh`). "
        "New files `gempa_core.h`, `gempa_renphone.ino` (registered in `build-firmware.yml`), new `SCR_GEMPA` and `apps[]` entry (`APP_COUNT` 52 -> 53), icon symbol `e`, "
        "`gmpPoll()` in `featuresLoopPoll()`, 6 new translation pairs. Data credit: BMKG. Not yet compiled on the real build or tested on a device; "
        "the parser was checked against the documented BMKG JSON shape, not a live response.\n", "changelog")
    d, dnl = norm(rd(DOC))
    d = d.rstrip("\n") + (
        "\n\n## Earthquake app (GEMPA_APP_V1) `BETA`\n\n"
        "Not yet compiled on the real build or tested on a device.\n\n"
        "The **Gempa** app lists earthquakes published by BMKG (Indonesian meteorology and geophysics agency). The tab button cycles **Terbaru** (latest event), "
        "**M5+** (last 15 events of magnitude 5.0 or more) and **Dirasakan** (last 15 felt events); **Muat** refreshes now, and the app refreshes by itself every 60 s while open. "
        "Magnitude colour: green < 4, white 4-4.9, accent 5-5.9, red 6 or more or any event with tsunami potential. Tap a row for the full region, tsunami potential, "
        "where it was felt, time, coordinates and the distance to the city chosen in the Weather app; tap again to close, drag to scroll. Needs WiFi. Data: BMKG open data, please credit BMKG.\n")

    wr(PH, p.replace("\n", pnl)); wr(FT, f.replace("\n", fnl)); wr(WF, w.replace("\n", wnl))
    wr(PAIRS, pr.replace("\n", prnl)); wr(CL, c.replace("\n", cnl)); wr(DOC, d.replace("\n", dnl))
    gen = os.path.join("tools", "gen_i18n.py")
    if os.path.exists(gen):
        subprocess.run([sys.executable, gen], check=False)
    print("OK: %s diterapkan." % MARK)

main()
