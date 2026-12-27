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
import os, re, sys, json, hashlib, argparse, importlib.util, urllib.request, urllib.error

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
  "ionicons":  ("Ionicons",  "MIT", "outline", "https://cdn.jsdelivr.net/npm/ionicons@7.1.2/dist/svg/{n}.svg"),   # ICONPACK_IONIC_V1
  "mdi":       ("Material Design", "Apache-2.0", "outline", "https://api.iconify.design/mdi/{n}.svg"),   # ICONPACK_MORE2_V1
  "remix":     ("Remix",     "Apache-2.0", "line",    "https://api.iconify.design/ri/{n}.svg"),   # ICONPACK_MORE2_V1
  "eva":       ("Eva",       "MIT", "outline", "https://api.iconify.design/eva/{n}.svg"),   # ICONPACK_MORE3_V1
  "iconoir":   ("Iconoir",   "MIT", "line",    "https://api.iconify.design/iconoir/{n}.svg"),   # ICONPACK_MORE3_V1
}
PHOSPHOR = {  # id: (nama tampil, bobot)
  "phosphor-bold": ("Phosphor Bold", "bold"),   # UI_ICONS_V1: gaya bawaan firmware, tapi lengkap dgn ikon UI
  "phosphor-fill": ("Phosphor Fill", "fill"),
  "phosphor-thin": ("Phosphor Thin", "thin"),
  "phosphor-light": ("Phosphor Light", "light"),     # ICONPACK_MORE_V1
  "phosphor-regular": ("Phosphor Regular", "regular"),   # ICONPACK_MORE_V1 (berkas tanpa akhiran bobot, ditangani gi.svg_url)
}

# sym | tabler | lucide | feather | bootstrap | heroicons   (kosong = tak ada padanan; kandidat dipisah koma)
PICK = """
~ | map-2,map | map | map | map | map
^ | compass | compass | compass | compass |
? | books | library | book | journals,book | building-library
& | shovel | shovel,pickaxe | | |
= | cube-3d-sphere,cube | boxes,box | box | box | cube-transparent
; | file-type-pdf,file-text | file-text | file-text | file-earmark-pdf | document-text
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

# ---- ICONPACK_IONIC_V1: pustaka tambahan di luar tabel PICK/PICK_UI (satu kolom per pustaka, nama sudah lengkap dgn akhiran -outline) ----
ION_PICK = """
~ | map-outline
^ | compass-outline
? | library-outline
& | hammer-outline
= | cube-outline
; | document-text-outline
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
# ---- ICONPACK_MORE2_V1: Material Design Icons (mdi) dan Remix Icon (ri), lewat Iconify API ----
MDI_PICK = """
~ | map-outline
^ | compass-outline
? | bookshelf
& | pickaxe,shovel
= | cube-scan
; | file-pdf-box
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
~ | map-2-line
^ | compass-3-line
? | book-shelf-line,book-2-line
& | hammer-line
= | box-3-line
; | file-pdf-2-line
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
# ---- ICONPACK_MORE3_V1: Eva Icons (eva) dan Iconoir (iconoir), lewat Iconify API ----
EVA_PICK = """
~ | map-outline
^ | compass-outline
? | book-outline
= | cube-outline
; | file-text-outline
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
~ | map
^ | compass
? | book-stack
= | cube
; | page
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
    r = {}
    for ln in txt.strip().splitlines():
        c = [x.strip() for x in ln.split("|", 1)]
        names = [x.strip() for x in c[1].split(",") if x.strip()] if len(c) > 1 else []
        if names: r[c[0]] = names
    return r

# ---- UI_ICONS_V1: ikon UI (status bar, Control Center, Pengaturan, musik, ...) ----
# Id simbol dibaca dari firmware/phone/iconpack_core.h ("#define UIC_<NAMA> 0x<HH>") -> satu sumber kebenaran.
# Nama di tabel di bawah = <NAMA> huruf kecil. Pustaka yg tak punya padanan -> sel kosong; di perangkat bagian itu jatuh ke gambar vektor bawaan.
def load_uic():
    path = os.path.join(HERE, "..", "firmware", "phone", "iconpack_core.h")
    d = {}
    for ln in open(path, encoding="utf-8"):
        m = re.match(r"#define\s+UIC_(\w+)\s+0x([0-9A-Fa-f]{2})\b", ln)
        if m: d[m.group(1).lower()] = int(m.group(2), 16)
    return d

# nama | tabler | lucide | feather | bootstrap | heroicons
PICK_UI = """
wifi_hi   | wifi | wifi | wifi | wifi | wifi
wifi_mid  | wifi-2 | wifi-high | | wifi-2 |
wifi_lo   | wifi-1 | wifi-low | | wifi-1 |
wifi_off  | wifi-off | wifi-off | wifi-off | wifi-off |
airplane  | plane | plane | | airplane | paper-airplane
moon      | moon | moon | moon | moon | moon
palette   | palette | palette | | palette | swatch
rotate    | rotate-2 | rotate-cw | rotate-cw | arrow-repeat | arrow-path
shake     | vibrate | vibrate | smartphone | phone-vibrate | device-phone-mobile
lock      | lock | lock | lock | lock | lock-closed
bulb      | bulb | lightbulb | | lightbulb | light-bulb
bell      | bell | bell | bell | bell | bell
bell_off  | bell-off | bell-off | bell-off | bell-slash | bell-slash
bt        | bluetooth | bluetooth | bluetooth | bluetooth |
capture   | capture | scan | crop | fullscreen | viewfinder-circle
batsave   | battery-eco | battery-plus | | battery-charging | battery-100
bat_0     | battery | battery | battery | battery | battery-0
bat_1     | battery-1 | battery-low | battery | battery-half | battery-0
bat_2     | battery-2 | battery-medium | battery | battery-half | battery-50
bat_3     | battery-4 | battery-full | battery | battery-full | battery-100
bat_chg   | battery-charging | battery-charging | battery-charging | battery-charging |
rot_lock  | lock | lock-keyhole | lock | lock | lock-closed
note      | music | music | music | music-note | musical-note
search    | search | search | search | search | magnifying-glass
close     | x | x | x | x-lg | x-mark
chev_l    | chevron-left | chevron-left | chevron-left | chevron-left | chevron-left
prev      | player-skip-back | skip-back | skip-back | skip-backward-fill | backward
next      | player-skip-forward | skip-forward | skip-forward | skip-forward-fill | forward
play      | player-play | play | play | play-fill | play
pause     | player-pause | pause | pause | pause-fill | pause
shuffle   | arrows-shuffle | shuffle | shuffle | shuffle | arrows-right-left
repeat    | repeat | repeat | repeat | repeat | arrow-path
repeat1   | repeat-once | repeat-1 | | repeat-1 |
heart     | heart | heart | heart | heart | heart
vol_off   | volume-off | volume-x | volume-x | volume-mute | speaker-x-mark
vol_lo    | volume-2 | volume-1 | volume-1 | volume-down | speaker-wave
vol_hi    | volume | volume-2 | volume-2 | volume-up | speaker-wave
sun       | sun | sun | sun | sun | sun
text      | typography | type | type | fonts | language
globe     | world | globe | globe | globe | globe-alt
grid      | layout-grid | layout-grid | grid | grid | squares-2x2
image     | photo | image | image | image | photo
bolt      | bolt | zap | zap | lightning | bolt
crosshair | crosshair | crosshair | crosshair | crosshair |
tap       | hand-click | pointer | | hand-index | cursor-arrow-rays
cloud_up  | cloud-upload | cloud-upload | upload-cloud | cloud-arrow-up | cloud-arrow-up
keyboard  | keyboard | keyboard | | keyboard |
arrows_ud | arrows-up-down | arrow-up-down | | arrow-down-up | arrows-up-down
chart     | chart-bar | chart-column | bar-chart-2 | bar-chart | chart-bar
info      | info-circle | info | info | info-circle | information-circle
trash     | trash | trash-2 | trash-2 | trash | trash
code      | code | code | code | code-slash | code-bracket
power     | power | power | power | power | power
check     | check | check | check | check-lg | check
"""
# Phosphor (nama sama utk semua bobot; "-<bobot>" ditambah otomatis). Kandidat dicoba berurutan.
PH_UI = {
  "wifi_hi": ["wifi-high"], "wifi_mid": ["wifi-medium"], "wifi_lo": ["wifi-low"], "wifi_off": ["wifi-slash", "wifi-x"],
  "airplane": ["airplane-tilt", "airplane"], "moon": ["moon"], "palette": ["palette"],
  "rotate": ["device-rotate", "arrows-clockwise"], "shake": ["vibrate"], "lock": ["lock-simple", "lock"],
  "bulb": ["lightbulb"], "bell": ["bell-simple", "bell"], "bell_off": ["bell-simple-slash", "bell-slash"],
  "bt": ["bluetooth"], "capture": ["frame-corners", "crop"], "batsave": ["battery-plus"],
  "bat_0": ["battery-empty"], "bat_1": ["battery-low"], "bat_2": ["battery-medium"], "bat_3": ["battery-high", "battery-full"],
  "bat_chg": ["battery-charging"], "rot_lock": ["lock-key", "lock-simple"], "note": ["music-note", "music-notes"],
  "search": ["magnifying-glass"], "close": ["x"], "chev_l": ["caret-left"], "prev": ["skip-back"], "next": ["skip-forward"],
  "play": ["play"], "pause": ["pause"], "shuffle": ["shuffle"], "repeat": ["repeat"], "repeat1": ["repeat-once"],
  "heart": ["heart"], "vol_off": ["speaker-x", "speaker-slash", "speaker-none"], "vol_lo": ["speaker-low"], "vol_hi": ["speaker-high"],
  "sun": ["sun"], "text": ["text-aa"], "globe": ["globe"], "grid": ["squares-four"], "image": ["image"],
  "bolt": ["lightning"], "crosshair": ["crosshair"], "tap": ["hand-tap"], "cloud_up": ["cloud-arrow-up"],
  "keyboard": ["keyboard"], "arrows_ud": ["arrows-down-up"], "chart": ["chart-bar"], "info": ["info"],
  "trash": ["trash"], "code": ["code"], "power": ["power"], "check": ["check"],
}

def parse_pick_ui():
    uic = load_uic()
    t = {c: {} for c in COLS}
    for ln in PICK_UI.strip().splitlines():
        cells = [c.strip() for c in ln.split("|")]
        nm = cells[0]
        if nm not in uic: sys.exit("GAGAL: ikon UI '%s' ada di tabel tapi tak ada UIC_%s di iconpack_core.h" % (nm, nm.upper()))
        for i, c in enumerate(COLS):
            names = [x.strip() for x in (cells[i + 1] if i + 1 < len(cells) else "").split(",") if x.strip()]
            if names: t[c][uic[nm]] = names
    for nm in uic:
        if nm not in PH_UI: sys.exit("GAGAL: UIC_%s belum punya padanan Phosphor di PH_UI" % nm.upper())
    return t, {uic[k]: v for k, v in PH_UI.items() if k in uic}

def parse_pick():
    t = {c: {} for c in COLS}
    for ln in PICK.strip().splitlines():
        cells = [c.strip() for c in ln.split("|")]
        sym = cells[0]
        for i, c in enumerate(COLS):
            names = [x.strip() for x in (cells[i + 1] if i + 1 < len(cells) else "").split(",") if x.strip()]
            if names: t[c][sym] = names
    return t

IC_MIRRORS = ["https://api.iconify.design", "https://api.simplesvg.com", "https://api.unisvg.com"]   # cadangan bila satu host menolak
UA = "Mozilla/5.0 (ren_phone iconpack builder)"   # UA bawaan urllib sering ditolak (403)

# ---- ICONIFY_NPM_V1: koleksi Iconify diambil SEKALI per koleksi dari npm (@iconify-json/<prefix>/icons.json) lewat jsDelivr,
# SVG dirakit lokal. api.iconify.design memblokir/rate-limit IP runner GitHub (HTTP 429/403), jsDelivr tidak.
IC_NPM = "https://cdn.jsdelivr.net/npm/@iconify-json/%s@1/icons.json"
_ICSET = {}
def iconify_set(prefix, offline=False):
    if prefix in _ICSET: return _ICSET[prefix]
    d = os.path.join(CACHE, "_iconify"); os.makedirs(d, exist_ok=True)
    cp = os.path.join(d, prefix + ".json")
    raw = None
    if os.path.exists(cp):
        raw = open(cp, "rb").read()
        if not raw: return None                       # pernah 404 asli
    elif offline: return None
    else:
        try:
            req = urllib.request.Request(IC_NPM % prefix, headers={"User-Agent": UA})
            with urllib.request.urlopen(req, timeout=180) as r: raw = r.read()
            open(cp, "wb").write(raw)
        except urllib.error.HTTPError as e:
            print("  ! koleksi %s -> HTTP %d (%s)" % (prefix, e.code, IC_NPM % prefix), file=sys.stderr)
            if e.code == 404: open(cp, "wb").write(b"")
            return None
        except Exception as e:
            print("  ! koleksi %s -> %s" % (prefix, e), file=sys.stderr); return None
    try:
        data = json.loads(raw.decode("utf-8"))
        if not isinstance(data.get("icons"), dict): return None
    except Exception: return None
    while len(_ICSET) >= 2: _ICSET.pop(next(iter(_ICSET)))   # hemat memori (koleksi besar)
    _ICSET[prefix] = data
    return data

def iconify_names(prefix, offline=False):
    d = iconify_set(prefix, offline)
    if not d: return None
    nm = set(d["icons"])
    for k, v in (d.get("aliases") or {}).items():
        if v.get("parent") in d["icons"] and not any(x in v for x in ("rotate", "hFlip", "vFlip")): nm.add(k)
    lic = (d.get("info") or {}).get("license") or {}
    return sorted(nm), (lic.get("spdx") or lic.get("title") or "")

def iconify_svg(d, name):
    ic = d["icons"]; e = ic.get(name)
    if e is None:
        al = (d.get("aliases") or {}).get(name)
        if not al or any(x in al for x in ("rotate", "hFlip", "vFlip")) or al.get("parent") not in ic: return None
        e = dict(ic[al["parent"]]); e.update({k: v for k, v in al.items() if k != "parent"})
    w = e.get("width", d.get("width", 16)); h = e.get("height", d.get("height", 16))
    l = e.get("left", d.get("left", 0)); t = e.get("top", d.get("top", 0))
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="%s %s %s %s" width="%s" height="%s">%s</svg>'
            % (l, t, w, h, w, h, e.get("body", ""))).encode("utf-8")


def fetch(key, name, url, offline):
    d = os.path.join(CACHE, key); os.makedirs(d, exist_ok=True)
    cp = os.path.join(d, name + ".svg")
    if os.path.exists(cp):
        b = open(cp, "rb").read()
        return b or None                              # berkas kosong = pernah 404 asli
    m = re.match(r"https://api\.iconify\.design/([^/]+)/([^/]+)\.svg$", url)
    if m:                                             # ICONIFY_NPM_V1: layani dari set lokal, tanpa API Iconify
        d = iconify_set(m.group(1), offline)
        if d is not None:
            b = iconify_svg(d, m.group(2))
            open(cp, "wb").write(b or b"")
            return b
    if offline: return None
    urls = [url]
    if url.startswith(IC_MIRRORS[0]):
        urls += [m + url[len(IC_MIRRORS[0]):] for m in IC_MIRRORS[1:]]
    all404 = True
    for u in urls:
        try:
            req = urllib.request.Request(u, headers={"User-Agent": UA})
            with urllib.request.urlopen(req, timeout=20) as r: b = r.read()
            if b and b.lstrip()[:1] == b"<" and b"<svg" in b[:2000]:
                open(cp, "wb").write(b); return b
            all404 = False
            print("  ! %s %s -> isi bukan SVG (%s)" % (key, name, u), file=sys.stderr)
        except urllib.error.HTTPError as e:
            if e.code != 404: all404 = False
            print("  ! %s %s -> HTTP %d (%s)" % (key, name, e.code, u), file=sys.stderr)
        except Exception as e:
            all404 = False
            print("  ! %s %s -> %s (%s)" % (key, name, e, u), file=sys.stderr)
    if all404:
        open(cp, "wb").write(b"")                     # cache 404 hanya jika SEMUA host bilang 404
    return None

# ---- ICONPACK_AUTO_V1: pack otomatis dari koleksi Iconify (tanpa tabel pick manual) ----
# Nama ikon semua pustaka yg sudah ada di tabel (Phosphor + Tabler + Lucide + ... ) dipakai sbg "kata kunci" per simbol,
# lalu dicocokkan ke daftar nama koleksi baru (/collection?prefix=...). Hasil kurang sempurna -> timpa lewat
# tools/iconpacks_overrides.json: {"carbon": {"J": ["time"], "ui:0A": ["wifi"]}}   (kunci "ui:HH" = ikon UI, heksa)
# id: (nama tampil <=23 huruf, lisensi cadangan, gaya <=11 huruf, token gaya dipilih, token gaya dihindari)
AUTO = {
  "carbon":           ("Carbon",           "Apache-2.0", "outline", [],                  ["filled", "solid"]),
  "fluent":           ("Fluent",           "MIT",        "regular", ["regular", "24"],   ["filled", "color"]),
  "octicon":          ("Octicons",         "MIT",        "solid",   ["24"],              ["fill"]),
  "radix-icons":      ("Radix",            "MIT",        "outline", [],                  []),
  "akar-icons":       ("Akar",             "MIT",        "outline", [],                  ["fill"]),
  "humbleicons":      ("Humbleicons",      "MIT",        "outline", [],                  []),
  "teenyicons":       ("Teenyicons",       "MIT",        "outline", ["outline"],         ["solid"]),
  "pixelarticons":    ("Pixelart",         "MIT",        "pixel",   [],                  []),
  "simple-line-icons":("Simple Line",      "MIT",        "line",    [],                  []),
  "mingcute":         ("MingCute",         "Apache-2.0", "line",    ["line"],            ["fill"]),
  "gravity-ui":       ("Gravity UI",       "MIT",        "outline", [],                  ["fill"]),
  "mono-icons":       ("Mono Icons",       "MIT",        "line",    [],                  []),
  "majesticons":      ("Majesticons",      "MIT",        "line",    ["line"],            ["solid"]),
  "flowbite":         ("Flowbite",         "MIT",        "outline", ["outline"],         ["solid"]),
  "ic":               ("Google Material",  "Apache-2.0", "outline", ["outline"],         ["baseline", "round", "sharp", "twotone"]),
  "material-symbols": ("Material Symbols", "Apache-2.0", "outline", ["outline"],         ["rounded", "sharp", "fill"]),
  "uil":              ("Unicons",          "Apache-2.0", "line",    [],                  []),
  "ant-design":       ("Ant Design",       "MIT",        "outline", ["outlined"],        ["filled", "twotone"]),
  "f7":               ("Framework7",       "MIT",        "outline", [],                  ["fill"]),
  "ep":               ("Element Plus",     "Apache-2.0", "outline", [],                  ["filled"]),
  "clarity":          ("Clarity",          "MIT",        "line",    ["line"],            ["solid", "badged"]),
  "tdesign":          ("TDesign",          "MIT",        "outline", [],                  ["filled"]),
  "mynaui":           ("Myna UI",          "MIT",        "outline", [],                  ["solid"]),
  "bytesize":         ("Bytesize",         "MIT",        "outline", [],                  []),
  "icon-park-outline":("IconPark",         "Apache-2.0", "outline", [],                  []),
  "pajamas":          ("Pajamas",          "MIT",        "outline", [],                  []),
  "gg":               ("css.gg",           "MIT",        "outline", [],                  []),
  "oui":              ("Elastic UI",       "Apache-2.0", "outline", [],                  []),
  "lsicon":           ("Lsicon",           "MIT",        "outline", ["outline"],         ["filled"]),
  "mage":             ("Mage",             "Apache-2.0", "outline", [],                  ["fill"]),
}
AUTO_MIN = 20          # pack otomatis dgn simbol cocok < ini dilewati (terlalu jarang)
AUTO_THR = 60          # skor minimum kecocokan nama
OK_LIC = {"mit", "isc", "apache-2.0", "apache-2", "apache", "unlicense", "cc0-1.0", "0bsd", "bsd-3-clause", "bsd-2-clause"}
STYLE_TOK = set("outline outlined line regular solid fill filled bold light thin duotone twotone rounded round sharp linear "
                "bulk broken baseline mini micro 12 14 15 16 20 24 28 32 48".split())
NEG_TOK = set("off slash minus plus add remove cancel alert error disabled cross x xmark question exclamation warning block".split())
IC_COLL = "/collection?prefix=%s&info=true"

def load_max_packs():
    try:
        for ln in open(os.path.join(HERE, "..", "firmware", "phone", "iconpack_core.h"), encoding="utf-8"):
            m = re.match(r"#define\s+ICP_MAX_PACKS\s+(\d+)", ln)
            if m: return int(m.group(1))
    except Exception: pass
    return 24

def _toks(name): return [t for t in re.split(r"[^a-z0-9]+", name.lower()) if t]
def core_of(name):
    t = _toks(name)
    return frozenset(x for x in t if x not in STYLE_TOK), t

def score_pair(Q, I):
    if Q == I: return 100
    if Q < I:                                   # ikon punya kata ekstra
        ex = I - Q
        if ex & NEG_TOK: return 0               # mis. wifi -> wifi-off ditolak
        return 80 - sum(4 if e.isdigit() else 12 for e in ex)
    if I < Q:                                   # ikon lebih generik dari kata kunci
        return 50 + 20.0 * len(I) / len(Q)
    return 0

def auto_match(names, queries, prefer, avoid, top=3, thr=AUTO_THR):
    cores, inv = {}, {}
    for n in names:
        c, t = core_of(n)
        if not c: continue
        cores.setdefault(c, []).append((n, t))
        for x in c: inv.setdefault(x, set()).add(c)
    qsets = {}                                  # kata kunci -> berapa kali muncul (banyak pustaka sepakat = bobot)
    for q in queries:
        c, _ = core_of(q)
        if c: qsets[c] = qsets.get(c, 0) + 1
    best = {}
    for Q, w in qsets.items():
        seen = set()
        for x in Q:
            for c in inv.get(x, ()):
                if c in seen: continue
                seen.add(c)
                s = score_pair(Q, c)
                if s >= thr:
                    b = best.get(c)
                    best[c] = (max(b[0], s) if b else s, (b[1] if b else 0) + w)
    ranked = []
    for c, (s, h) in best.items():
        base = s + min(9, 3 * (h - 1))          # kesepakatan banyak pustaka = lebih yakin
        for n, t in cores[c]:
            bonus = sum((4, 2, 1)[min(i, 2)] for i, p in enumerate(prefer) if p in t) - 15 * sum(1 for v in avoid if v in t)
            ranked.append((base + bonus, -len(n), n))
    ranked.sort(reverse=True)
    out = []
    for _, _, n in ranked:
        if n not in out: out.append(n)
        if len(out) >= top: break
    return out

def auto_queries(pick, pick_ui, ph_ui):
    q = {}
    for src in list(pick.values()) + list(pick_ui.values()):
        for sym, names in src.items(): q.setdefault(sym, []).extend(names)
    for sym, (_w, names) in gi.MAP.items(): q.setdefault(sym, []).extend(names)
    for uid, names in ph_ui.items(): q.setdefault(uid, []).extend(names)
    return q

def iconify_collection(prefix, offline):
    return iconify_names(prefix, offline)          # ICONIFY_NPM_V1

def lic_ok(s): return s.strip().lower().replace(" ", "-").replace("-license", "") in OK_LIC

def skey(s): return s if isinstance(s, str) else "ui:%02X" % s
def okey(k): return int(k[3:], 16) if k.startswith("ui:") else k

def load_overrides():
    p = os.path.join(HERE, "iconpacks_overrides.json")
    if not os.path.exists(p): return {}
    try:
        raw = json.load(open(p, encoding="utf-8"))
        return {pid: {okey(k): v for k, v in m.items()} for pid, m in raw.items()}
    except Exception as e:
        print("PERINGATAN: iconpacks_overrides.json tak terbaca: %s" % e); return {}

def pack_bytes(rows):
    n = len(rows)
    out = bytearray(b"NYXI" + bytes([1, SIDE, n & 255, n >> 8]))
    for sym, m in rows:
        assert len(m) == 512
        out += bytes([sym if isinstance(sym, int) else ord(sym)]) + m
    return bytes(out)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default="")
    ap.add_argument("--out", default=os.path.join("dist", "iconpacks"))
    ap.add_argument("--offline", action="store_true")
    ap.add_argument("--no-auto", action="store_true", help="jangan bangun pack otomatis Iconify (ICONPACK_AUTO_V1)")
    ap.add_argument("--explain", action="store_true", help="cetak pemetaan simbol -> nama ikon tiap pack otomatis")
    ap.add_argument("--max-packs", type=int, default=0, help="batas jumlah pack di katalog (default: ICP_MAX_PACKS dari firmware)")
    a = ap.parse_args()
    want = set(x for x in a.only.split(",") if x)
    os.makedirs(a.out, exist_ok=True)
    pick = parse_pick()
    pick_ui, ph_ui = parse_pick_ui()   # UI_ICONS_V1
    if True:   # ICONPACK_IONIC_V1: pustaka tambahan
        uicm = load_uic(); iu = parse_extra(ION_PICK_UI)
        unk = [k for k in iu if k not in uicm]
        if unk: print("PERINGATAN ionicons: ikon UI tak dikenal di iconpack_core.h: " + " ".join(unk))
        pick["ionicons"] = parse_extra(ION_PICK)
        pick_ui["ionicons"] = {uicm[k]: v for k, v in iu.items() if k in uicm}
        for xp, (tp, tu) in {"mdi": (MDI_PICK, MDI_PICK_UI), "remix": (RI_PICK, RI_PICK_UI),
                                  "eva": (EVA_PICK, EVA_PICK_UI), "iconoir": (ICO_PICK, ICO_PICK_UI)}.items():   # ICONPACK_MORE2_V1, ICONPACK_MORE3_V1
            xu = parse_extra(tu); unk = [k for k in xu if k not in uicm]
            if unk: print("PERINGATAN %s: ikon UI tak dikenal di iconpack_core.h: %s" % (xp, " ".join(unk)))
            pick[xp] = parse_extra(tp); pick_ui[xp] = {uicm[k]: v for k, v in xu.items() if k in uicm}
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
                    if got and not any(got[1]): got = None   # render kosong (mis. SVG beranimasi) -> coba kandidat berikut
                    if got: break
            if got: rows.append((sym, got[1]))
            else: miss.append(sym)
        if len(rows) < MIN_ICONS:
            print("LEWAT pack %-14s hanya %d ikon (< %d)" % (pid, len(rows), MIN_ICONS)); return
        if len(rows) < 0.6 * (len(rows) + len(miss)):   # pack separuh kosong (jaringan / rate-limit) jangan diterbitkan
            print("LEWAT pack %-14s hanya %d dari %d ikon ditemukan (jaringan / rate-limit?)" % (pid, len(rows), len(rows) + len(miss))); return
        data = pack_bytes(rows)
        open(os.path.join(a.out, pid + ".icp"), "wb").write(data)
        index.append({"id": pid, "name": label, "license": lic, "style": style, "icons": len(rows),
                      "size": len(data), "sha256": hashlib.sha256(data).hexdigest(), "file": pid + ".icp"})
        print("OK   %-14s %2d ikon  %5.1f KB%s" % (pid, len(rows), len(data) / 1024.0,
              ("   tanpa: " + " ".join((m if isinstance(m, str) else "ui:%02X" % m) for m in miss)) if miss else ""))

    for pid, (label, lic, style, tpl) in LIBS.items():
        if want and pid not in want: continue
        cands = [(s, [(nm, tpl.format(n=nm)) for nm in names]) for s, names in pick[pid].items()]
        cands += [(u, [("ui-" + nm, tpl.format(n=nm)) for nm in names]) for u, names in pick_ui[pid].items()]   # UI_ICONS_V1
        emit(pid, label, lic, style, cands)
    for pid, (label, wt) in PHOSPHOR.items():
        if want and pid not in want: continue
        cands = [(s, [(nm + "-" + wt, gi.svg_url(nm, wt)) for nm in names]) for s, (_w, names) in gi.MAP.items()]
        cands += [(u, [(nm + "-" + wt, gi.svg_url(nm, wt)) for nm in names]) for u, names in ph_ui.items()]   # UI_ICONS_V1
        emit(pid, label, "MIT", wt, cands)

    if not a.no_auto:   # ICONPACK_AUTO_V1
        cap = a.max_packs or load_max_packs()
        if len(index) >= cap:
            print("PENUH  katalog sudah %d pack (batas firmware ICP_MAX_PACKS=%d) -> pack otomatis dilewati" % (len(index), cap))
        else:
            ov = load_overrides(); q = auto_queries(pick, pick_ui, ph_ui); plans = []; amap = {}
            for pid, (label, lic0, style, prefer, avoid) in AUTO.items():
                if want and pid not in want: continue
                col = iconify_collection(pid, a.offline)
                if not col or not col[0]:
                    print("LEWAT auto %-17s koleksi tak terbaca (prefix salah / jaringan)" % pid); continue
                names, spdx = col
                if spdx and not lic_ok(spdx):
                    print("LEWAT auto %-17s lisensi %s (perlu atribusi / tak diizinkan)" % (pid, spdx)); continue
                cands, mp = [], {}
                for sym, qn in q.items():
                    m = list(ov.get(pid, {}).get(sym, [])) + auto_match(names, qn, prefer, avoid)
                    m = [x for i2, x in enumerate(m) if x not in m[:i2]]
                    if m:
                        cands.append((sym, [(nm, "https://api.iconify.design/%s/%s.svg" % (pid, nm)) for nm in m])); mp[skey(sym)] = m[0]
                if len(cands) < AUTO_MIN:
                    print("LEWAT auto %-17s hanya %d simbol cocok (< %d)" % (pid, len(cands), AUTO_MIN)); continue
                plans.append((len(cands), pid, label, spdx or lic0, style, cands)); amap[pid] = mp
            plans.sort(key=lambda p: (-p[0], p[1]))          # cakupan terbaik dulu; sisa kuota katalog diisi berurutan
            for n, pid, label, lic, style, cands in plans:
                if len(index) >= cap:
                    print("PENUH  batas %d pack tercapai; dilewati: %s" % (cap, " ".join(p[1] for p in plans[plans.index((n, pid, label, lic, style, cands)):]))); break
                emit(pid, label, lic, style, cands)
                if a.explain: print("       " + " ".join("%s=%s" % kv for kv in sorted(amap[pid].items())))
            try:
                with open(os.path.join(HERE, "iconpacks_auto_map.json"), "w", encoding="utf-8") as f: json.dump(amap, f, indent=1, sort_keys=True)
            except Exception: pass

    index.sort(key=lambda p: p["name"].lower())
    with open(os.path.join(a.out, "iconpacks.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({"v": 1, "packs": index}, f, indent=1, ensure_ascii=True); f.write("\n")
    print("Katalog: %d pack -> %s" % (len(index), os.path.join(a.out, "iconpacks.json")))
    if not index: sys.exit("GAGAL: tidak ada pack terbentuk (internet? rsvg-convert?)")

if __name__ == "__main__":
    main()
