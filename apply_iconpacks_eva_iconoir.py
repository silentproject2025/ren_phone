#!/usr/bin/env python3
# apply_iconpacks_eva_iconoir.py -- ICONPACK_MORE3_V1  (target: tools/gen_iconpacks.py, docs/third-party-icons.md, CHANGELOG.md)
# Menambah dua pack ke tab "Icons" app Theme: Eva Icons (eva, MIT, outline) dan Iconoir (iconoir, MIT, garis tipis geometris).
# SVG dari Iconify API. Firmware TIDAK diubah (batas 24 pack sudah dari apply_iconpacks_mdi_remix.py).
# Tabel nama ditulis dari pengetahuan nama ikon, BELUM diverifikasi; ikon yang namanya tak ketemu dilewati (jatuh ke Phosphor bawaan)
# dan dilaporkan "tanpa:" di log build. Butuh apply_iconpacks_mdi_remix.py sudah terpasang.
# Jalankan dari root repo:  python3 apply_iconpacks_eva_iconoir.py
import os, sys
GEN = os.path.join("tools", "gen_iconpacks.py")
DOC = os.path.join("docs", "third-party-icons.md")
CL = "CHANGELOG.md"
for p in (GEN, DOC, CL):
    if not os.path.exists(p): sys.exit("GAGAL: jalankan dari root repo (tidak ada %s)." % p)
def rd(p): return open(p, encoding="utf-8", newline="").read()
g, d, cl = rd(GEN), rd(DOC), rd(CL)
if "ICONPACK_MORE3_V1" in g: print("sudah terpasang"); sys.exit(0)
if "ICONPACK_MORE2_V1" not in g: sys.exit("GAGAL: jalankan apply_iconpacks_mdi_remix.py dulu.")
nls = {p: ("\r\n" if "\r\n" in t else "\n") for p, t in ((GEN, g), (DOC, d), (CL, cl))}
g, d, cl = [t.replace("\r\n", "\n") for t in (g, d, cl)]
def sub(s, o, n, l):
    k = s.count(o)
    if k != 1: sys.exit("GAGAL: pola '%s' ditemukan %dx (harus 1x)." % (l, k))
    return s.replace(o, n)

g = sub(g, '"https://api.iconify.design/ri/{n}.svg"),   # ICONPACK_MORE2_V1\n}',
 '"https://api.iconify.design/ri/{n}.svg"),   # ICONPACK_MORE2_V1\n'
 '  "eva":       ("Eva",       "MIT", "outline", "https://api.iconify.design/eva/{n}.svg"),   # ICONPACK_MORE3_V1\n'
 '  "iconoir":   ("Iconoir",   "MIT", "line",    "https://api.iconify.design/iconoir/{n}.svg"),   # ICONPACK_MORE3_V1\n}', "LIBS")

tables = '''# ---- ICONPACK_MORE3_V1: Eva Icons (eva) dan Iconoir (iconoir), lewat Iconify API ----
EVA_PICK = """
J | clock-outline
3 | cube-outline
@ | settings-outline
N | file-text-outline,edit-outline
C | brush-outline
A | message-square-outline
F | folder-outline
M | film-outline
U | download-outline
B | battery-outline
S | bug-outline
Q | question-mark-circle-outline
O | globe-2-outline
E | globe-outline
G | image-outline
P | bulb-outline
R | flash-outline
# | grid-outline
H | hard-drive-outline
* | star-outline
y | tv-outline
T | award-outline
w | activity-outline
m | music-outline
v | mic-outline
g | image-outline
k | camera-outline
u | wifi-outline
s | radio-outline
e | activity-outline
a | paper-plane-outline
x | sun-outline
b | book-open-outline,book-outline
p | phone-outline
c | message-circle-outline
z | cloud-upload-outline
n | archive-outline
d | code-outline
i | info-outline
o | person-outline
"""
EVA_PICK_UI = """
wifi_hi  | wifi-outline
wifi_off | wifi-off-outline
airplane | paper-plane-outline
moon     | moon-outline
palette  | color-palette-outline
rotate   | refresh-outline
shake    | smartphone-outline
lock     | lock-outline
bulb     | bulb-outline
bell     | bell-outline
bell_off | bell-off-outline
bt       | bluetooth-outline
capture  | expand-outline
batsave  | battery-outline
bat_0    | battery-outline
note     | music-outline
search   | search-outline
close    | close-outline
chev_l   | chevron-left-outline
prev     | skip-back-outline
next     | skip-forward-outline
play     | play-circle-outline
pause    | pause-circle-outline
shuffle  | shuffle-2-outline
repeat   | repeat-outline
heart    | heart-outline
vol_off  | volume-off-outline
vol_lo   | volume-down-outline
vol_hi   | volume-up-outline
sun      | sun-outline
text     | text-outline
globe    | globe-outline
grid     | grid-outline
image    | image-outline
bolt     | flash-outline
cloud_up | cloud-upload-outline
arrows_ud| swap-outline
chart    | bar-chart-outline
info     | info-outline
trash    | trash-2-outline
code     | code-outline
power    | power-outline
check    | checkmark-outline
"""
ICO_PICK = """
J | clock
+ | calculator
3 | box-iso
@ | settings
N | notes
C | design-pencil
A | chat-bubble
F | folder
M | media-video
U | download
B | battery-full
S | bug
Q | help-circle
O | planet
E | globe
G | media-image-list
P | light-bulb
R | fire-flame
# | view-grid
H | cpu
* | star
D | gamepad
y | tv
T | trophy
w | sound-high
m | music-note
t | timer
v | microphone
g | media-image
k | camera
h | sparks
u | wifi
s | antenna
e | activity
a | airplane
x | cloud
b | book
p | phone
c | chat-bubble
z | cloud-upload
n | package
d | code
i | info-circle
o | user
j | skull
l | hourglass
"""
ICO_PICK_UI = """
wifi_hi  | wifi
wifi_off | wifi-off
airplane | airplane
moon     | half-moon
palette  | palette
rotate   | refresh
lock     | lock
bulb     | light-bulb
bell     | bell
bell_off | bell-off
bt       | bluetooth
capture  | scan-qr-code,frame-select
bat_0    | battery-empty
bat_1    | battery-25
bat_2    | battery-50
bat_3    | battery-75
bat_chg  | battery-charging
note     | music-note
search   | search
close    | xmark
chev_l   | nav-arrow-left
prev     | skip-prev
next     | skip-next
play     | play
pause    | pause
shuffle  | shuffle
repeat   | repeat
heart    | heart
vol_off  | sound-off
vol_lo   | sound-low
vol_hi   | sound-high
sun      | sun-light
text     | text
globe    | globe
grid     | view-grid
image    | media-image
bolt     | flash
crosshair| target
cloud_up | cloud-upload
keyboard | keyboard
arrows_ud| data-transfer-both
chart    | stats-report
info     | info-circle
trash    | trash
code     | code
power    | system-shut
check    | check
"""
def parse_extra(txt):
'''
g = sub(g, "def parse_extra(txt):\n", tables, "parse_extra")

g = sub(g, '{"mdi": (MDI_PICK, MDI_PICK_UI), "remix": (RI_PICK, RI_PICK_UI)}.items():   # ICONPACK_MORE2_V1',
           '{"mdi": (MDI_PICK, MDI_PICK_UI), "remix": (RI_PICK, RI_PICK_UI),\n                                  "eva": (EVA_PICK, EVA_PICK_UI), "iconoir": (ICO_PICK, ICO_PICK_UI)}.items():   # ICONPACK_MORE2_V1, ICONPACK_MORE3_V1', "main")

d = sub(d, "| Phosphor Fill / Thin",
 "| Eva Icons | https://github.com/akveo/eva-icons (through Iconify) | MIT, (c) Akveo |\n"
 "| Iconoir | https://github.com/iconoir-icons/iconoir (through Iconify) | MIT, (c) Luca Burgio |\n| Phosphor Fill / Thin", "tabel lisensi")

m = "## Unreleased\n"
if m not in cl: sys.exit("GAGAL: '## Unreleased' tidak ada di CHANGELOG.md")
cl = cl.replace(m, m + "- New: **Eva Icons** and **Iconoir** packs in the Theme app *Icons* tab (ICONPACK_MORE3_V1), both MIT, with SVGs from the Iconify API. Firmware unchanged (the limit is already 24 packs). The name tables are a first version: icons whose name is not found are skipped and the phone falls back to the built-in Phosphor icon (the build log lists them as `tanpa:`). Script: `apply_iconpacks_eva_iconoir.py`\n", 1)
for p, t in ((GEN, g), (DOC, d), (CL, cl)):
    open(p, "w", encoding="utf-8", newline="").write(t.replace("\n", nls[p]))
print("OK: ICONPACK_MORE3_V1 terpasang")
