#!/usr/bin/env python3
# apply_miner_app.py -- MINER_APP_V1
# Jalankan dari root repo:  python3 tools/patches/apply_miner_app.py
#
# Memasang app baru "BTC Miner" (solo lottery mining lewat Stratum v1, SCR_MINER, ikon 'j') yang kodenya ada di
#   firmware/phone/miner_core.h        (SHA256d + parser Stratum + header; teruji di PC: tests/miner/run.sh)
#   firmware/phone/miner_renphone.ino  (UI + jaringan + task penambang di core 0)
# Skrip ini hanya integrasi: phone.ino (enum, prototipe, apps[], APP_COUNT 53 -> 54, ikon 'j'),
# features_renphone.ino (mnrPoll), build-firmware.yml (cp), kamus bahasa, CHANGELOG, docs.
# Aman dijalankan ulang. Jika satu pola tidak cocok, TIDAK ADA berkas yang diubah.
import os, re, sys, subprocess

MARK = "MINER_APP_V1"
PH   = os.path.join("firmware", "phone", "phone.ino")
FT   = os.path.join("firmware", "phone", "features_renphone.ino")
FI   = os.path.join("firmware", "phone", "miner_renphone.ino")
FC   = os.path.join("firmware", "phone", "miner_core.h")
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
            sys.exit("GAGAL: %s tidak ada. Jalankan dari root repo (dan pastikan miner_core.h + miner_renphone.ino sudah disalin)." % p)
    if MARK in rd(PH):
        print("Sudah diterapkan (%s)." % MARK); return

    p, pnl = norm(rd(PH))
    p = sub(p, "              SCR_GEMPA };\n",
        "              SCR_GEMPA,\n"
        "              // BTC Miner: solo lottery mining (Stratum v1) -- lihat miner_renphone.ino + miner_core.h  // MINER_APP_V1\n"
        "              SCR_MINER };\n", "enum")
    p = sub(p,
        "void gmpEnter(); void gmpExit(); void drawGmp(LGFX_Sprite&); void gmpTouch(int,int,bool,bool); void gmpPoll();   // GEMPA_APP_V1\n",
        "void gmpEnter(); void gmpExit(); void drawGmp(LGFX_Sprite&); void gmpTouch(int,int,bool,bool); void gmpPoll();   // GEMPA_APP_V1\n"
        "void mnrEnter(); void mnrExit(); void drawMnr(LGFX_Sprite&); void mnrTouch(int,int,bool,bool); void mnrPoll();   // MINER_APP_V1\n", "proto")
    p = sub(p,
        "  { \"Gempa\", 'e', 0, gmpEnter, gmpExit, drawGmp, gmpTouch, SCR_GEMPA },\n};\n",
        "  { \"Gempa\", 'e', 0, gmpEnter, gmpExit, drawGmp, gmpTouch, SCR_GEMPA },\n"
        "  // ---- BTC Miner: solo lottery mining (hanya jalan selagi app terbuka) ----  // MINER_APP_V1\n"
        "  { \"BTC Miner\", 'j', 0, mnrEnter, mnrExit, drawMnr, mnrTouch, SCR_MINER },\n};\n", "apps[]")
    p = sub(p, "#define APP_COUNT (53 - RP_NASA_N)", "#define APP_COUNT (54 - RP_NASA_N)", "APP_COUNT")
    p = sub(p, "    case 'e': { // GEMPA_APP_V1:",
        "    case 'j': { // MINER_APP_V1: BTC Miner: tanda pagar (#) = hash\n"
        "      int rr=max(8,r-6); int o=max(3,rr/3);\n"
        "      for(int d=0;d<2;d++){\n"
        "        s.drawLine(cx-o+d,cy-rr,cx-o+d,cy+rr,ic); s.drawLine(cx+o+d,cy-rr,cx+o+d,cy+rr,ic);\n"
        "        s.drawLine(cx-rr,cy-o+d,cx+rr,cy-o+d,ic); s.drawLine(cx-rr,cy+o+d,cx+rr,cy+o+d,ic);\n"
        "      }\n"
        "      break;\n"
        "    }\n"
        "    case 'e': { // GEMPA_APP_V1:", "ikon")

    f, fnl = norm(rd(FT))
    f = sub(f, "  gmpPoll();        // GEMPA_APP_V1: app Gempa (gempa_renphone.ino)\n",
        "  gmpPoll();        // GEMPA_APP_V1: app Gempa (gempa_renphone.ino)\n"
        "  mnrPoll();        // MINER_APP_V1: app BTC Miner (miner_renphone.ino)\n", "featuresLoopPoll")

    w, wnl = norm(rd(WF))
    m = re.search(r"^( *)cp firmware/phone/gempa_renphone\.ino build_sketch/.*$", w, re.M)
    if not m: sys.exit("GAGAL: baris cp gempa_renphone.ino tidak ketemu di %s. Tidak ada berkas diubah." % WF)
    if "miner_renphone.ino" in w or "miner_core.h" in w:
        sys.exit("GAGAL: miner_* sudah ada di workflow tapi penanda belum. Periksa manual.")
    ind = m.group(1)
    w = (w[:m.end()] + "\n" + ind + "cp firmware/phone/miner_core.h build_sketch/        # MINER_APP_V1: inti app BTC Miner"
         + "\n" + ind + "cp firmware/phone/miner_renphone.ino build_sketch/   # MINER_APP_V1: app BTC Miner" + w[m.end():])

    pr, prnl = norm(rd(PAIRS))
    new_pairs = [("BTC Miner", "BTC Miner"), ("Isi alamat BTC dulu", "Enter a BTC address first"),
                 ("Menyambung...", "Connecting..."), ("Menunggu job...", "Waiting for job..."),
                 ("Menambang", "Mining"), ("Jeda: panas", "Paused: hot"), ("DNS gagal", "DNS failed"),
                 ("Alamat ditolak pool", "Address rejected by pool"), ("Baterai rendah", "Battery low"),
                 ("Terputus, ulang...", "Disconnected, retrying..."), ("Berhenti", "Stopped"),
                 ("Isi alamat", "Set address"), ("Stop", "Stop"), ("Mulai", "Start"), ("Share", "Shares"),
                 ("Waktu", "Time"), ("Terbaik", "Best"), ("Suhu", "Temp"), ("Diff pool", "Pool diff"),
                 ("Hash", "Hashes"), ("Alamat", "Address"), ("Beban", "Load"), ("Stop dulu", "Stop first"),
                 ("Solo mining: peluang menang sangat kecil", "Solo mining: the odds of winning are tiny"),
                 ("Alamat BTC (bc1... / 1... / 3...)", "BTC address (bc1... / 1... / 3...)"),
                 ("Alamat belum valid", "Address not valid yet"),
                 ("WiFi belum terhubung", "WiFi not connected"), ("Memori belum cukup", "Not enough memory"),
                 ("Gagal konek", "Connection failed")]
    have = set(l.split(" ::: ")[0] for l in pr.split("\n") if " ::: " in l and not l.startswith("#"))
    add = ["# --- BTC Miner (MINER_APP_V1) ---"] + ["%s ::: %s" % (k, v) for k, v in new_pairs if k not in have]
    pr = pr.rstrip("\n") + "\n" + "\n".join(add) + "\n"

    c, cnl = norm(rd(CL))
    mh = re.search(r"^## .*\n", c, re.M)   # bagian teratas (Unreleased atau versi terbaru)
    if not mh: sys.exit("GAGAL: judul '## ...' pertama tidak ada di CHANGELOG.md. Tidak ada berkas diubah.")
    c = c[:mh.end()] + (
        "- New: BTC Miner app (MINER_APP_V1). *BTC Miner* does solo \"lottery\" Bitcoin mining over Stratum v1 (plain TCP): software SHA256d with a midstate, "
        "one task on core 0 so the UI stays smooth, tens of kH/s. The BTC address (worker name) is typed on the on-screen keyboard and saved in NVS `mnr`; "
        "pools: `public-pool.io:21496` (default, accepts low-difficulty shares), `solo.ckpool.org:3333`, `pool.nerdminer.io:3333`. "
        "The screen shows hashrate, accepted/rejected shares, best difficulty, pool difficulty, uptime, chip temperature and total hashes; a *Load* button cycles 35 / 65 / 100 %. "
        "It only mines while the app is open (leaving the app stops it), pauses above 80 C (resumes below 70 C) and stops at 10 % battery. "
        "The odds of finding a block are practically zero; this is for fun, not income. "
        "New files `miner_core.h` (PC test: `tests/miner/run.sh`, checks SHA-256 vectors, the genesis block, a rebuilt block 1 through a fake `mining.notify`, merkle branches and the parsers), "
        "`miner_renphone.ino` (registered in `build-firmware.yml`), new `SCR_MINER` and `apps[]` entry (`APP_COUNT` 53 -> 54), icon symbol `j`, `mnrPoll()` in `featuresLoopPoll()`, translation pairs. "
        "Not yet compiled on the real build or tested on a device or a live pool.\n") + c[mh.end():]
    d, dnl = norm(rd(DOC))
    d = d.rstrip("\n") + (
        "\n\n## BTC Miner app (MINER_APP_V1) `BETA`\n\n"
        "Not yet compiled on the real build or tested on a device or a live pool.\n\n"
        "The **BTC Miner** app mines Bitcoin solo through a Stratum v1 pool. Type your BTC address (tap the *Address* pill; it is used as the worker name), "
        "pick a pool (tap *Pool*), then **Mulai**. The ESP32-S3 reaches only tens of kH/s, so finding a block is practically impossible; "
        "watch *Best* (best share difficulty) instead. *Load* cycles 35 / 65 / 100 % of the mining core. Mining runs only while the app is open, "
        "pauses above 80 C and stops at 10 % battery. Needs WiFi. `solo.ckpool.org` does not accept low-difficulty shares, so with it *Shares* stays at 0 and only *Best* moves.\n")

    wr(PH, p.replace("\n", pnl)); wr(FT, f.replace("\n", fnl)); wr(WF, w.replace("\n", wnl))
    wr(PAIRS, pr.replace("\n", prnl)); wr(CL, c.replace("\n", cnl)); wr(DOC, d.replace("\n", dnl))
    gen = os.path.join("tools", "gen_i18n.py")
    if os.path.exists(gen):
        subprocess.run([sys.executable, gen], check=False)
    print("OK: %s diterapkan." % MARK)

main()
