#!/usr/bin/env python3
# tools/gen_iconpacks.py -- ICONPACK_V1
# Bangun pack ikon (.icp) + katalog iconpacks.json utk tab "Icons" app Theme.
#
# Sumber (semua lisensi bebas, SVG diambil dari npm lewat jsDelivr):
#   Tabler Icons   MIT  (@tabler/icons, outline)      Lucide   ISC  (lucide-static)
#   Feather        MIT  (feather-icons)               Bootstrap Icons MIT (bootstrap-icons)
#   Heroicons      MIT  (heroicons, 24/outline)       Phosphor MIT  (Fill, Thin; bawaan firmware = Bold)
#
# Jalankan dari ROOT repo (Termux:  pkg install python python-pillow librsvg):
#   python3 tools/gen_iconpacks.py                 # -> dist/iconpacks/*.icp + iconpacks.json
#   python3 tools/gen_iconpacks.py --only tabler,lucide
#   python3 tools/gen_iconpacks.py --offline       # hanya dari cache tools/iconpacks_cache
# Terbitkan: workflow .github/workflows/build-iconpacks.yml (rilis bergerak "iconpacks").
#
# Nama ikon tiap pustaka berbeda; tabel PICK di bawah berisi kandidat (dicoba berurutan). Simbol yg tak ada di satu pustaka
# DILEWATI -> di perangkat jatuh ke Phosphor bawaan (lihat iconpack_renphone.ino). Perbaiki nama di tabel bila ada yg terlewat
# (laporan "LEWAT" di akhir tiap pack).
#
# Format .icp & katalog: firmware/phone/iconpack_core.h.
import os, sys, json, hashlib, argparse, importlib.util, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("gen_icons", os.path.join(HERE, "gen_icons.py"))
gi = importlib.util.module_from_spec(spec); spec.loader.exec_module(gi)   # pakai ulang raster() + mask4() + MAP Phosphor

CACHE = os.path.join(HERE, "iconpacks_cache")
SIDE = 32
MIN_ICONS = 8

# id: (nama tampil, lisensi, gaya, templat URL dgn {n})
LIBS = {
  "tabler":    ("Tabler",    "MIT", "outline", "https://cdn.jsdelivr.net/npm/@tabler/icons@3/icons/outline/{n}.svg"),
  "lucide":    ("Lucide",    "ISC", "outline", "https://cdn.jsdelivr.net/npm/lucide-static@0/icons/{n}.svg"),
  "feather":   ("Feather",   "MIT", "outline", "https://cdn.jsdelivr.net/npm/feather-icons@4.29.1/dist/icons/{n}.svg"),
  "bootstrap": ("Bootstrap", "MIT", "solid",   "https://cdn.jsdelivr.net/npm/bootstrap-icons@1.11.3/icons/{n}.svg"),
  "heroicons": ("Heroicons", "MIT", "outline", "https://cdn.jsdelivr.net/npm/heroicons@2/24/outline/{n}.svg"),
}
PHOSPHOR = {  # id: (nama tampil, bobot)
  "phosphor-fill": ("Phosphor Fill", "fill"),
  "phosphor-thin": ("Phosphor Thin", "thin"),
}

# sym | tabler | lucide | feather | bootstrap | heroicons   (kosong = tak ada padanan; kandidat dipisah koma)
PICK = """
J | clock | clock | clock | clock | clock
+ | calculator | calculator | | calculator | calculator
3 | cube | box | box | box | cube
@ | settings | settings | settings | gear | cog-6-tooth
N | notes,note | notebook-pen,sticky-note | edit | journal-text | pencil-square
C | brush | paintbrush | edit-3 | brush | paint-brush
A | message-dots | message-circle-more | message-circle | chat-dots | chat-bubble-left-ellipsis
F | folder | folder | folder | folder | folder
M | movie | film | film | film | film
U | download | download | download | download | arrow-down-tray
B | battery-4,battery | battery-full | battery | battery-full | battery-100
S | bug | worm | activity | bug | bug-ant
V | feather | bird | feather | | 
2 | number-2 | dice-2 | | 2-square | 
X | hash | hash | hash | hash | hashtag
K | wall | brick-wall | | bricks | 
Q | question-mark | circle-help,help-circle | help-circle | question-circle | question-mark-circle
O | planet | orbit | globe | globe-central-south-asia,globe | globe-asia-australia
E | world | globe | globe | globe-americas,globe | globe-alt
G | photo | images,image | image | images | photo
Z | ghost | ghost | | | 
P | bulb | lightbulb | | lightbulb | light-bulb
R | flame | flame | zap | fire | fire
# | layout-grid | layout-grid | grid | grid | squares-2x2
H | cpu | cpu | cpu | cpu | cpu-chip
* | star | star | star | star | star
D | device-gamepad-2,device-gamepad | gamepad-2 | | controller | puzzle-piece
y | device-tv | monitor-play | monitor | display | tv
T | trophy | trophy | award | trophy | trophy
w | wave-sine | audio-waveform | activity | soundwave | signal
m | music | music | music | music-note | musical-note
t | stopwatch | timer | clock | stopwatch | clock
v | microphone | mic | mic | mic | microphone
g | photo | image | image | image | photo
k | camera | camera | camera | camera | camera
h | sparkles | sparkles | zap | stars | sparkles
u | wifi | wifi | wifi | wifi | wifi
s | satellite | satellite | radio | broadcast-pin | signal
e | activity | activity | activity | activity | bolt
a | plane | plane | send | airplane | paper-airplane
x | cloud | cloud-sun | cloud | cloud-sun | cloud
b | book | book-open | book-open | book | book-open
p | phone | phone | phone | telephone | phone
q | chess | castle,crown | shield | suit-spade | building-library
c | message-circle | message-circle | message-circle | chat | chat-bubble-oval-left
r | antenna-bars-5 | radio-tower,radio | radio | broadcast | signal
z | cloud-upload | cloud-upload | upload-cloud | cloud-upload | cloud-arrow-up
n | package | package | package | box-seam | archive-box
d | code | code | code | code-slash | code-bracket
i | info-circle | info | info | info-circle | information-circle
o | user | user | user | person | user
j | skull | skull | | | 
f | mountain | mountain | image | image-alt | photo
l | hourglass | hourglass | clock | hourglass-split | clock
"""
COLS = ["tabler", "lucide", "feather", "bootstrap", "heroicons"]

def parse_pick():
    t = {c: {} for c in COLS}
    for ln in PICK.strip().splitlines():
        cells = [c.strip() for c in ln.split("|")]
        sym = cells[0]
        for i, c in enumerate(COLS):
            names = [x.strip() for x in (cells[i + 1] if i + 1 < len(cells) else "").split(",") if x.strip()]
            if names: t[c][sym] = names
    return t

def fetch(key, name, url, offline):
    d = os.path.join(CACHE, key); os.makedirs(d, exist_ok=True)
    cp = os.path.join(d, name + ".svg")
    if os.path.exists(cp):
        b = open(cp, "rb").read()
        return b or None                              # berkas kosong = pernah 404
    if offline: return None
    try:
        with urllib.request.urlopen(url, timeout=20) as r: b = r.read()
        open(cp, "wb").write(b); return b
    except Exception:
        open(cp, "wb").write(b"")                     # ingat 404 supaya tak diulang
        return None

def pack_bytes(rows):
    n = len(rows)
    out = bytearray(b"NYXI" + bytes([1, SIDE, n & 255, n >> 8]))
    for sym, m in rows:
        assert len(m) == 512
        out += sym.encode("ascii") + m
    return bytes(out)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default="")
    ap.add_argument("--out", default=os.path.join("dist", "iconpacks"))
    ap.add_argument("--offline", action="store_true")
    a = ap.parse_args()
    want = set(x for x in a.only.split(",") if x)
    os.makedirs(a.out, exist_ok=True)
    pick = parse_pick()
    index = []

    def emit(pid, label, lic, style, candidates):
        rows, miss = [], []
        for sym, cands in candidates:
            got = None
            for nm, url in cands:
                svg = fetch(pid, nm, url, a.offline)
                if svg:
                    try: got = (nm, gi.mask4(svg, SIDE))
                    except SystemExit: raise
                    except Exception: got = None
                    if got: break
            if got: rows.append((sym, got[1]))
            else: miss.append(sym)
        if len(rows) < MIN_ICONS:
            print("LEWAT pack %-14s hanya %d ikon (< %d)" % (pid, len(rows), MIN_ICONS)); return
        data = pack_bytes(rows)
        open(os.path.join(a.out, pid + ".icp"), "wb").write(data)
        index.append({"id": pid, "name": label, "license": lic, "style": style, "icons": len(rows),
                      "size": len(data), "sha256": hashlib.sha256(data).hexdigest(), "file": pid + ".icp"})
        print("OK   %-14s %2d ikon  %5.1f KB%s" % (pid, len(rows), len(data) / 1024.0,
              ("   tanpa: " + "".join(miss)) if miss else ""))

    for pid, (label, lic, style, tpl) in LIBS.items():
        if want and pid not in want: continue
        cands = [(s, [(nm, tpl.format(n=nm)) for nm in names]) for s, names in pick[pid].items()]
        emit(pid, label, lic, style, cands)
    for pid, (label, wt) in PHOSPHOR.items():
        if want and pid not in want: continue
        cands = [(s, [(nm + "-" + wt, gi.svg_url(nm, wt)) for nm in names]) for s, (_w, names) in gi.MAP.items()]
        emit(pid, label, "MIT", wt, cands)

    index.sort(key=lambda p: p["name"].lower())
    with open(os.path.join(a.out, "iconpacks.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({"v": 1, "packs": index}, f, indent=1, ensure_ascii=True); f.write("\n")
    print("Katalog: %d pack -> %s" % (len(index), os.path.join(a.out, "iconpacks.json")))
    if not index: sys.exit("GAGAL: tidak ada pack terbentuk (internet? rsvg-convert?)")

if __name__ == "__main__":
    main()
