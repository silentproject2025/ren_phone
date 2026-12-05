#!/usr/bin/env python3
# apply_iconpacks_ionicons.py -- ICONPACK_IONIC_V1  (target: tools/gen_iconpacks.py, docs/third-party-icons.md, CHANGELOG.md)
# Menambah pack Ionicons (MIT, gaya outline) ke tab "Icons" app Theme. SVG dari npm via jsDelivr (ionicons@7.1.2, dist/svg/<nama>-outline.svg).
# Tabel nama ditulis dari pengetahuan nama ikon Ionicons v7 dan BELUM diverifikasi terhadap paketnya; ikon yang namanya tidak ketemu
# dilewati (di perangkat jatuh ke Phosphor bawaan) dan dilaporkan di log sebagai "tanpa:". Perbaiki nama di tabel ION_PICK / ION_PICK_UI bila perlu.
# Firmware tidak diubah (batas 12 pack). Jalankan dari root repo:  python3 apply_iconpacks_ionicons.py
import os, sys
GEN = os.path.join("tools", "gen_iconpacks.py")
DOC = os.path.join("docs", "third-party-icons.md")
CL = "CHANGELOG.md"
for p in (GEN, DOC, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
def rd(p): return open(p, encoding="utf-8", newline="").read()
g, d, cl = rd(GEN), rd(DOC), rd(CL)
if "ICONPACK_IONIC_V1" in g: print("sudah terpasang"); sys.exit(0)
nls = {GEN: "\r\n" if "\r\n" in g else "\n", DOC: "\r\n" if "\r\n" in d else "\n", CL: "\r\n" if "\r\n" in cl else "\n"}
g, d, cl = [t.replace("\r\n", "\n") for t in (g, d, cl)]
def sub(s, o, n, l):
    c = s.count(o)
    if c != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, c))
    return s.replace(o, n)

g = sub(g, '  "heroicons": ("Heroicons", "MIT", "outline", "https://cdn.jsdelivr.net/npm/heroicons@2/24/outline/{n}.svg"),\n}',
           '  "heroicons": ("Heroicons", "MIT", "outline", "https://cdn.jsdelivr.net/npm/heroicons@2/24/outline/{n}.svg"),\n'
           '  "ionicons":  ("Ionicons",  "MIT", "outline", "https://cdn.jsdelivr.net/npm/ionicons@7.1.2/dist/svg/{n}.svg"),   # ICONPACK_IONIC_V1\n}', "LIBS")

extra = '''COLS = ["tabler", "lucide", "feather", "bootstrap", "heroicons"]

# ---- ICONPACK_IONIC_V1: pustaka tambahan di luar tabel PICK/PICK_UI (satu kolom per pustaka, nama sudah lengkap dgn akhiran -outline) ----
ION_PICK = """
J | time-outline
+ | calculator-outline
3 | cube-outline
@ | settings-outline
N | document-text-outline,create-outline
C | brush-outline
A | chatbubble-ellipses-outline
F | folder-outline
M | film-outline
U | download-outline
B | battery-full-outline
S | bug-outline
V | leaf-outline
2 | dice-outline
Q | help-circle-outline
O | planet-outline
E | globe-outline
G | images-outline
P | bulb-outline
R | flame-outline
# | grid-outline
H | hardware-chip-outline
* | star-outline
D | game-controller-outline
y | tv-outline
T | trophy-outline
w | pulse-outline
m | musical-notes-outline
t | stopwatch-outline
v | mic-outline
g | image-outline
k | camera-outline
h | sparkles-outline
u | wifi-outline
s | radio-outline
e | pulse-outline
a | airplane-outline
x | partly-sunny-outline,cloud-outline
b | book-outline
p | call-outline
c | chatbubble-outline
r | cellular-outline
z | cloud-upload-outline
n | archive-outline
d | code-slash-outline
i | information-circle-outline
o | person-outline
j | skull-outline
l | hourglass-outline
"""
ION_PICK_UI = """
wifi_hi  | wifi-outline
airplane | airplane-outline
moon     | moon-outline
palette  | color-palette-outline
rotate   | sync-outline,refresh-outline
shake    | phone-portrait-outline
lock     | lock-closed-outline
bulb     | bulb-outline
bell     | notifications-outline
bell_off | notifications-off-outline
bt       | bluetooth-outline
capture  | scan-outline
batsave  | battery-charging-outline
bat_0    | battery-dead-outline
bat_1    | battery-half-outline
bat_2    | battery-half-outline
bat_3    | battery-full-outline
bat_chg  | battery-charging-outline
rot_lock | lock-closed-outline
note     | musical-note-outline
search   | search-outline
close    | close-outline
chev_l   | chevron-back-outline
prev     | play-skip-back-outline
next     | play-skip-forward-outline
play     | play-outline
pause    | pause-outline
shuffle  | shuffle-outline
repeat   | repeat-outline
heart    | heart-outline
vol_off  | volume-mute-outline
vol_lo   | volume-low-outline
vol_hi   | volume-high-outline
sun      | sunny-outline
text     | text-outline
globe    | globe-outline
grid     | grid-outline
image    | image-outline
bolt     | flash-outline
crosshair| locate-outline
cloud_up | cloud-upload-outline
arrows_ud| swap-vertical-outline
chart    | bar-chart-outline
info     | information-circle-outline
trash    | trash-outline
code     | code-slash-outline
power    | power-outline
check    | checkmark-outline
"""
def parse_extra(txt):
    r = {}
    for ln in txt.strip().splitlines():
        c = [x.strip() for x in ln.split("|", 1)]
        names = [x.strip() for x in c[1].split(",") if x.strip()] if len(c) > 1 else []
        if names: r[c[0]] = names
    return r
'''
g = sub(g, 'COLS = ["tabler", "lucide", "feather", "bootstrap", "heroicons"]\n', extra, "COLS")

g = sub(g, "    pick_ui, ph_ui = parse_pick_ui()   # UI_ICONS_V1\n",
"    pick_ui, ph_ui = parse_pick_ui()   # UI_ICONS_V1\n"
"    {   # ICONPACK_IONIC_V1: pustaka tambahan\n"
"        uicm = load_uic(); iu = parse_extra(ION_PICK_UI)\n"
"        unk = [k for k in iu if k not in uicm]\n"
"        if unk: print(\"PERINGATAN ionicons: ikon UI tak dikenal di iconpack_core.h: \" + \" \".join(unk))\n"
"        pick[\"ionicons\"] = parse_extra(ION_PICK)\n"
"        pick_ui[\"ionicons\"] = {uicm[k]: v for k, v in iu.items() if k in uicm}\n"
"    }\n", "main")

d = sub(d, "| Phosphor Fill / Thin",
           "| Ionicons | https://github.com/ionic-team/ionicons | MIT, (c) Ionic |\n| Phosphor Fill / Thin", "tabel lisensi")
m = "## Unreleased\n"
if m not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(m, m + "- New: **Ionicons** icon pack (MIT, outline style) in the Theme app *Icons* tab (ICONPACK_IONIC_V1). SVGs come from `ionicons@7.1.2` through jsDelivr. The name table is a first version, so icons whose name is not found are skipped and the phone falls back to the built-in Phosphor icon for them (the build log lists them as `tanpa:`). Firmware unchanged (limit 12 packs). Script: `apply_iconpacks_ionicons.py`\n", 1)
for p, t in ((GEN, g), (DOC, d), (CL, cl)):
    open(p, "w", encoding="utf-8", newline="").write(t.replace("\n", nls[p]))
print("OK: ICONPACK_IONIC_V1 terpasang")
