#!/usr/bin/env python3
# apply_iconpacks_mdi_remix.py -- ICONPACK_MORE2_V1  (target: firmware/phone/iconpack_core.h, tools/gen_iconpacks.py, docs/third-party-icons.md, CHANGELOG.md)
# Menambah dua pack ke tab "Icons" app Theme: Material Design Icons (mdi, Apache-2.0) dan Remix Icon (ri, Apache-2.0, gaya line).
# SVG diambil dari Iconify API (https://api.iconify.design/<prefix>/<nama>.svg).
# Batas pack di firmware dinaikkan ICP_MAX_PACKS 12 -> 24 (susunan di PSRAM, +sekitar 16 KB). Firmware lama tetap jalan (pack di atas 12 dilewati).
# Tabel nama ditulis dari pengetahuan nama ikon dan BELUM diverifikasi; ikon yang namanya tak ketemu dilewati (jatuh ke Phosphor bawaan) dan dilaporkan "tanpa:".
# Butuh apply_iconpacks_ionicons.py sudah terpasang. Jalankan dari root repo:  python3 apply_iconpacks_mdi_remix.py
import os, sys
CORE = os.path.join("firmware", "phone", "iconpack_core.h")
GEN = os.path.join("tools", "gen_iconpacks.py")
DOC = os.path.join("docs", "third-party-icons.md")
CL = "CHANGELOG.md"
for p in (CORE, GEN, DOC, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
def rd(p): return open(p, encoding="utf-8", newline="").read()
c, g, d, cl = rd(CORE), rd(GEN), rd(DOC), rd(CL)
if "ICONPACK_MORE2_V1" in g: print("sudah terpasang"); sys.exit(0)
if "ICONPACK_IONIC_V1" not in g: sys.exit("GAGAL: jalankan apply_iconpacks_ionicons.py dulu.")
nls = {p: ("\r\n" if "\r\n" in t else "\n") for p, t in ((CORE, c), (GEN, g), (DOC, d), (CL, cl))}
c, g, d, cl = [t.replace("\r\n", "\n") for t in (c, g, d, cl)]
def sub(s, o, n, l):
    k = s.count(o)
    if k != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, k))
    return s.replace(o, n)

c = sub(c, "#define ICP_MAX_PACKS    12\n", "#define ICP_MAX_PACKS    24   // ICONPACK_MORE2_V1: 12 -> 24 (susunan di PSRAM)\n", "ICP_MAX_PACKS")

g = sub(g, '"https://cdn.jsdelivr.net/npm/ionicons@7.1.2/dist/svg/{n}.svg"),   # ICONPACK_IONIC_V1\n}',
 '"https://cdn.jsdelivr.net/npm/ionicons@7.1.2/dist/svg/{n}.svg"),   # ICONPACK_IONIC_V1\n'
 '  "mdi":       ("Material Design", "Apache-2.0", "outline", "https://api.iconify.design/mdi/{n}.svg"),   # ICONPACK_MORE2_V1\n'
 '  "remix":     ("Remix",     "Apache-2.0", "line",    "https://api.iconify.design/ri/{n}.svg"),   # ICONPACK_MORE2_V1\n}', "LIBS")

tables = '''# ---- ICONPACK_MORE2_V1: Material Design Icons (mdi) dan Remix Icon (ri), lewat Iconify API ----
MDI_PICK = """
J | clock-outline
+ | calculator-variant-outline,calculator
3 | cube-outline
@ | cog-outline
N | note-text-outline,notebook-outline
C | brush
A | message-text-outline
F | folder-outline
M | movie-outline
U | download
B | battery-high
S | bug-outline
V | feather
2 | dice-2-outline,dice-2
Q | help-circle-outline
O | orbit
E | earth
G | image-multiple-outline
P | lightbulb-outline
R | fire
# | view-grid-outline
H | chip
* | star-outline
D | gamepad-variant-outline
y | television
T | trophy-outline
w | sine-wave
m | music
t | timer-outline
v | microphone-outline
g | image-outline
k | camera-outline
h | creation-outline,creation
u | wifi
s | satellite-variant
e | pulse
a | airplane
x | weather-partly-cloudy
b | book-open-variant-outline,book-open-variant
p | phone-outline
q | chess-pawn
c | chat-outline
r | radio-tower
z | cloud-upload-outline
n | package-variant-closed
d | code-tags
i | information-outline
o | account-outline
j | skull-outline
f | image-filter-hdr
l | timer-sand
"""
MDI_PICK_UI = """
wifi_hi  | wifi-strength-4
wifi_mid | wifi-strength-3
wifi_lo  | wifi-strength-1
wifi_off | wifi-off
airplane | airplane
moon     | moon-waning-crescent
palette  | palette-outline
rotate   | screen-rotation
shake    | vibrate
lock     | lock-outline
bulb     | lightbulb-outline
bell     | bell-outline
bell_off | bell-off-outline
bt       | bluetooth
capture  | crop-free
batsave  | battery-plus-outline
bat_0    | battery-outline
bat_1    | battery-20
bat_2    | battery-50
bat_3    | battery-90
bat_chg  | battery-charging
rot_lock | screen-rotation-lock
note     | music-note
search   | magnify
close    | close
chev_l   | chevron-left
prev     | skip-previous
next     | skip-next
play     | play
pause    | pause
shuffle  | shuffle-variant
repeat   | repeat
repeat1  | repeat-once
heart    | heart-outline
vol_off  | volume-off
vol_lo   | volume-low
vol_hi   | volume-high
sun      | white-balance-sunny
text     | format-text
globe    | earth
grid     | view-grid-outline
image    | image-outline
bolt     | flash-outline
crosshair| crosshairs
tap      | gesture-tap
cloud_up | cloud-upload-outline
keyboard | keyboard-outline
arrows_ud| swap-vertical
chart    | chart-bar
info     | information-outline
trash    | trash-can-outline
code     | code-tags
power    | power
check    | check
"""
RI_PICK = """
J | time-line
+ | calculator-line
3 | box-3-line
@ | settings-3-line
N | sticky-note-line,file-text-line
C | brush-line
A | message-3-line
F | folder-line
M | movie-line
U | download-line
B | battery-2-line
S | bug-line
2 | dice-line
Q | question-line
O | planet-line
E | earth-line
G | gallery-line
P | lightbulb-line
R | fire-line
# | grid-line,layout-grid-line
H | cpu-line
* | star-line
D | gamepad-line
y | tv-line
T | trophy-line
w | pulse-line
m | music-line
t | timer-line
v | mic-line
g | image-line
k | camera-line
h | sparkling-line
u | wifi-line
s | satellite-line
e | heart-pulse-line,pulse-line
a | plane-line
x | sun-cloudy-line
b | book-open-line
p | phone-line
c | chat-1-line
r | base-station-line
z | upload-cloud-line,cloud-line
n | archive-line
d | code-line
i | information-line
o | user-line
j | skull-line
l | hourglass-line
"""
RI_PICK_UI = """
wifi_hi  | wifi-line
wifi_off | wifi-off-line
airplane | plane-line
moon     | moon-line
palette  | palette-line
rotate   | refresh-line
shake    | smartphone-line
lock     | lock-line
bulb     | lightbulb-line
bell     | notification-3-line,notification-line
bell_off | notification-off-line
bt       | bluetooth-line
capture  | fullscreen-line
batsave  | battery-saver-line
bat_0    | battery-low-line
bat_chg  | battery-charge-line
note     | music-2-line
search   | search-line
close    | close-line
chev_l   | arrow-left-s-line
prev     | skip-back-line
next     | skip-forward-line
play     | play-line
pause    | pause-line
shuffle  | shuffle-line
repeat   | repeat-line
repeat1  | repeat-one-line
heart    | heart-line
vol_off  | volume-mute-line
vol_lo   | volume-down-line
vol_hi   | volume-up-line
sun      | sun-line
globe    | global-line
grid     | grid-line
image    | image-line
bolt     | flashlight-line
crosshair| crosshair-line
cloud_up | upload-cloud-2-line
keyboard | keyboard-line
arrows_ud| arrow-up-down-line
chart    | bar-chart-line
info     | information-line
trash    | delete-bin-line
code     | code-line
power    | shut-down-line
check    | check-line
"""
def parse_extra(txt):
'''
g = sub(g, "def parse_extra(txt):\n", tables, "parse_extra")

g = sub(g, '        pick_ui["ionicons"] = {uicm[k]: v for k, v in iu.items() if k in uicm}\n',
 '        pick_ui["ionicons"] = {uicm[k]: v for k, v in iu.items() if k in uicm}\n'
 '        for xp, (tp, tu) in {"mdi": (MDI_PICK, MDI_PICK_UI), "remix": (RI_PICK, RI_PICK_UI)}.items():   # ICONPACK_MORE2_V1\n'
 '            xu = parse_extra(tu); unk = [k for k in xu if k not in uicm]\n'
 '            if unk: print("PERINGATAN %s: ikon UI tak dikenal di iconpack_core.h: %s" % (xp, " ".join(unk)))\n'
 '            pick[xp] = parse_extra(tp); pick_ui[xp] = {uicm[k]: v for k, v in xu.items() if k in uicm}\n', "main")

d = sub(d, "| Phosphor Fill / Thin",
 "| Material Design Icons | https://github.com/Templarian/MaterialDesign (through Iconify) | Apache-2.0, (c) Pictogrammers |\n"
 "| Remix Icon | https://github.com/Remix-Design/RemixIcon (through Iconify) | Apache-2.0, (c) Remix Design |\n| Phosphor Fill / Thin", "tabel lisensi")

m = "## Unreleased\n"
if m not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(m, m + "- New: **Material Design Icons** and **Remix Icon** packs in the Theme app *Icons* tab (ICONPACK_MORE2_V1). SVGs come from the Iconify API. `ICP_MAX_PACKS` goes from 12 to 24 (the list lives in PSRAM, about 16 KB more), so rebuild and flash the firmware to see more than 12 packs; older firmware still works and just ignores the extra ones. The name tables are a first version: icons whose name is not found are skipped and the phone falls back to the built-in Phosphor icon (the build log lists them as `tanpa:`). Script: `apply_iconpacks_mdi_remix.py`\n", 1)
for p, t in ((CORE, c), (GEN, g), (DOC, d), (CL, cl)):
    open(p, "w", encoding="utf-8", newline="").write(t.replace("\n", nls[p]))
print("OK: ICONPACK_MORE2_V1 terpasang")
