#!/usr/bin/env python3
# apply_miner_duco.py -- MINER_DUCO_V1
# Jalankan dari root repo SETELAH miner_core.h + miner_renphone.ino versi baru disalin:
#   python3 tools/patches/apply_miner_duco.py
# Menambah terjemahan, CHANGELOG, dan docs untuk mode Duino-Coin di app BTC Miner. Aman dijalankan ulang.
import os, re, sys, subprocess
MARK = "MINER_DUCO_V1"
PAIRS = os.path.join("tools", "i18n_pairs.txt")
CL = "CHANGELOG.md"
DOC = os.path.join("docs", "features", "system-ui.md")

def rd(p):
    with open(p, encoding="utf-8", newline="") as f: return f.read()
def wr(p, s):
    with open(p, "w", encoding="utf-8", newline="") as f: f.write(s)
def norm(s):
    nl = "\r\n" if "\r\n" in s else "\n"
    return s.replace("\r\n", "\n"), nl

def main():
    for p in (PAIRS, CL, DOC, os.path.join("firmware", "phone", "miner_core.h"), os.path.join("firmware", "phone", "miner_renphone.ino")):
        if not os.path.exists(p):
            sys.exit("GAGAL: %s tidak ada. Jalankan dari root repo." % p)
    if "mnDucoScan" not in rd(os.path.join("firmware", "phone", "miner_core.h")):
        sys.exit("GAGAL: miner_core.h belum versi Duino-Coin. Salin berkas dari zip dulu.")
    pr, prnl = norm(rd(PAIRS))
    if MARK in pr:
        print("Sudah diterapkan (%s)." % MARK); return
    new_pairs = [("Isi username dulu", "Enter a username first"), ("Isi username", "Set username"),
                 ("User", "User"), ("Lanjut", "Next"), ("Username Duino-Coin", "Duino-Coin username"),
                 ("Miner key (boleh kosong)", "Miner key (may be empty)"), ("Username belum valid", "Username not valid yet"),
                 ("Duino-Coin: koin hobi, nilainya sangat kecil", "Duino-Coin: a hobby coin, worth very little")]
    have = set(l.split(" ::: ")[0] for l in pr.split("\n") if " ::: " in l and not l.startswith("#"))
    add = ["# --- BTC Miner: mode Duino-Coin (%s) ---" % MARK] + ["%s ::: %s" % (k, v) for k, v in new_pairs if k not in have]
    pr = pr.rstrip("\n") + "\n" + "\n".join(add) + "\n"

    c, cnl = norm(rd(CL))
    mh = re.search(r"^## .*\n", c, re.M)
    if not mh: sys.exit("GAGAL: judul '## ...' pertama tidak ada di CHANGELOG.md. Tidak ada berkas diubah.")
    c = c[:mh.end()] + (
        "- New: Duino-Coin mode in BTC Miner (MINER_DUCO_V1). The *Pool* pill now also offers *Duino-Coin*: the app asks `server.duinocoin.com/getPool` for a node, "
        "sends `JOB,<user>,ESP32,<key>`, searches the nonce where SHA1(last_hash + nonce) equals the expected hash, and submits it; the node answers GOOD or BAD. "
        "The Duino-Coin username and the optional miner key are typed on the on-screen keyboard (key hidden) and saved in NVS `mnr`. "
        "Shares come every few seconds, so *Shares* and the wallet at wallet.duinocoin.com show activity at once. "
        "`miner_core.h` gained SHA1, the job parser and the nonce search (PC test: `tests/miner/run.sh`, checked against Python `hashlib`, including a nonce that gains a digit). "
        "Also: Public Pool uses its official ports (Solo 3333, PPLNS 13333), the last 3 pool messages are shown on screen, and the job buffers are larger (PPLNS coinbase). "
        "Not yet tested against a live Duino-Coin node.\n") + c[mh.end():]
    d, dnl = norm(rd(DOC))
    d = d.rstrip("\n") + (
        "\n\n### Duino-Coin mode (MINER_DUCO_V1) `BETA`\n\n"
        "Choose **Duino-Coin** with the *Pool* pill (while stopped). The *User* pill takes your Duino-Coin username, then the keyboard asks for the miner key "
        "(leave empty if your wallet has none). Duino-Coin is a hobby coin: it pays out small amounts quickly, but the coin is worth very little. "
        "The key is saved on the device in plain text. Not yet tested against a live node.\n")
    wr(PAIRS, pr.replace("\n", prnl)); wr(CL, c.replace("\n", cnl)); wr(DOC, d.replace("\n", dnl))
    gen = os.path.join("tools", "gen_i18n.py")
    if os.path.exists(gen):
        subprocess.run([sys.executable, gen], check=False)
    print("OK: %s diterapkan." % MARK)
main()
