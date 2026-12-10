# System UI `OK`

NyxOS delivers a modern-phone experience on a small screen (320×240, or 480×320 on the ST7796 variant).

- [Components](#components)
- [Home pages and hardware scroll (ST7796)](#home-pages-and-hardware-scroll-st7796)
- [The "Nyx Modern" look](#the-nyx-modern-look)
- [Charging animation](#charging-animation-ok)
- [New system gestures](#new-system-gestures-ok)
- [Notifications and App Switcher](#notifications-and-app-switcher-v133-ok)
- [Status bar icons, Control Center music card and Battery saver](#status-bar-icons-control-center-music-card-and-battery-saver-sysui-beta)
- [Ghost-touch protection](#ghost-touch-protection)
- [Personalisation](#personalisation)
- [Emoji](#emoji-ok)
- [Keyboard dictionary](#keyboard-dictionary-word-suggestions-and-autocorrect-ok)

## Components

| Component | Function |
|---|---|
| **Lock Screen** | Clock, a one-line weather summary under the clock (`BETA`, see below), the latest notification cards, custom wallpaper, swipe to unlock. While unlocking, the lock screen **rises with your finger** as a card with rounded bottom corners and reveals Home underneath. |
| **Home** | Icon grid with search, a weather widget (Open-Meteo, no API key) and notification badges on icons. The weather card shows the condition in bold, the max/min and rain chance, and (on the tall portrait card) the humidity; text is shortened to stay inside the card. |
| **Control Center** | Buttons for WiFi, Airplane, DND, Theme, Orientation, Shake, Lock, Neopixel, Silent, Bluetooth, Screenshot and **Battery saver**, a small **music card** (title, play/pause, next) and two pill sliders side by side: **brightness** and **volume** (tap the speaker icon to mute). The buttons are round with the label under the circle. **Long-press** a button to open that feature's settings (WiFi, Theme, Rotation, Neopixel, Bluetooth, Gallery); long-pressing the **Lock** button opens the Power menu. A thin bar fills at the bottom of a tile while you hold it, and every tap gives a soft vibration. |
| **Notification Shade** | Notification history grouped per app (a count chip on the right opens/closes a group). Swipe a row left/right to dismiss; **long-press** a row for quick actions (Open / Delete / Cancel). `OK` |
| **Dynamic Island** | A pill-shaped element at the top of the screen that changes with events. It also shows a short **music pill** (mini cover and title) when the song changes (`BETA`, see below). |
| **App Switcher** | Switch between apps. Cards sit in a horizontal **carousel** with a large **preview** of the app's last screen (kept in PSRAM, not on the SD card): swipe left or right to move between cards (flick to glide, it snaps to a card), tap a card to open it, swipe a card up to close it; dots under the cards show the position, and a **Close all** chip sits at the top right. Closing the switcher takes about 0.1 s and ends without a lingering card (tune with `SW_CLOSE_MS` / `SW_CLOSE_END`). `OK` (the earlier list layout was tested; this carousel layout is `BETA` until tested on a device) |
| **Always-On Display** | Low-power display after a few seconds idle (8 s on the lock screen, 15 s on Home; 4 s and 6 s while Battery saver is on). The screen fades to black while the backlight steps down, then shows a dim clock, date, notification count and Wi-Fi IP; touching it fades the screen back in. If PSRAM is low the switch is instant. |
| **On-screen keyboard** | Available in every app. Shift once = one capital letter, shift twice quickly = caps lock (the keys `; , . ?` stay the same); in Notepad and Chat the first letter of a sentence is capitalised automatically and a double space types `. `; holding Backspace repeats. If your thumb consistently lands on the row above or below the key you aim at, use *Settings → Sensor & Screen → Tap offset* (`-` / `+`, up to 8 px, saved across restarts) to shift the keyboard's touch point; a positive value moves it down. If your fingers are large and you often mistype, use *Settings → Sensor & Screen → Keyboard size* (`-` / `+`, 80% to 150% of the key height in steps of 10, default 100%, saved across restarts). Keys get taller; the width is already set by the screen. The keyboard is capped at about 60% of the screen height, so on small screens the largest steps may have no extra effect. |
| **8 themes** | Aurora, Dark, AMOLED, Light, Pastel, iOS, Full Dark and **Nyx** (violet-tinted black with violet and teal accents; the default theme, changeable in Settings). |
| **Power menu** | Shut down completely (deep sleep; wake with the BOOT or RST button) and Restart. Opened by long-pressing the Lock button, or via Settings → About → Power. |

**Design decisions.** Vibration is deliberately minimal: only for important events, not on every tap. The frosted-glass effect is a lightweight imitation (it samples colors from already-drawn pixels and blends them with the theme tint), not a real blur, to keep CPU load low.

## Home pages and hardware scroll (ST7796)

`OK` for Home and for the other screens below on the 3.5″ ST7796 build (the Aether Board uses the same ST7796 panel, and its profile is `OK` too). The ILI9341 build has none of this and keeps the normal scrolling.

The ST7796 panel can scroll its own memory, so a scroll only sends the few rows that newly appear instead of redrawing the whole frame over SPI. NyxOS uses this in three places:

- **Portrait Home:** the app grid scrolls with the panel's hardware vertical scroll.
- **Landscape Home:** Home is split into **pages** you swipe left and right. With widgets enabled, the first page holds only the widgets; the next pages hold the apps (the first app page also shows the title and category chips). Rows are never cut in half. The page follows your finger, with a rubber-band effect at the ends, and snaps to the nearest page when you let go. A vertical swipe also flips the page, as the older Home did. Page dots show where you are. The pages exist because the panel can only scroll along its long (480-pixel) axis, which is the horizontal axis in landscape; vertical scrolling in landscape cannot use hardware scroll.
- **Other portrait screens** (`OK`): Settings, Notepad, AI Chat, Files, Trivia, the NASA screens (APOD, NeoWs, EPIC, image library), Home editor, Remote Control, Chat, Books, Backup & Restore, About, and the Gallery album and grid (not the photo viewer). These have no cache; the firmware compares the rows of each new frame with what the panel shows, detects a vertical shift, scrolls the panel and rewrites only the rows that differ. To make the rows match after a shift, these screens use a **flat background** while this mode is possible, so the aurora glow is not drawn there (set Scroll Hardware to Off to get the glow back).

**Setting.** *Settings → Performance → Scroll Hardware* has three modes: Off (the old cache-based scrolling), Auto (the default) and Auto + Flip (reverses the scroll direction for panels that mount the other way round). Portrait and landscape keep their own mode.

**When it falls back.** Hardware scroll steps aside, and the screen is drawn and pushed in full, while someone is viewing Remote Control (a browser that polled the screen in the last 4 seconds; the Remote Control access point being on is not enough), in game mode, when PSRAM is low, while an overlay is open (Control Center, Notification Shade, App Switcher, Dynamic Island menu, power menu, call screen, lock screen, AOD, search, keyboard, jiggle/edit mode and similar) and, on portrait Home, while a wallpaper is set. The pages and the Home cache are prepared once Home has been still for about 250 ms, so swiping right after opening Home or coming back from an app can feel less smooth for the first second. Screens in the generic mode enter hardware scroll when a vertical shift is detected between two frames, and leave it again if most rows keep changing from frame to frame (an animation rather than a scroll). The reason for a fallback is printed to the serial log: `[hws] fallback jalur cache: ...` in portrait and `[hp] fallback: ...` for landscape pages; entering and leaving are logged as `[hws] masuk ...` and `[hws] keluar ...`.

**Weather icon.** The animated weather icon on Home (about 6 frames per second) runs only while Scroll Hardware is Off, and it pauses while a finger is on the screen or a scroll is still gliding. With hardware scroll on, the icon stays still: a redraw every 160 ms would rebuild the Home cache and keep the screen from entering hardware scroll.

**Row-diff push.** On ST7796 and Aether builds `push()` sends only the band of rows that changed since the last frame (`RP_PUSH_DIFF`, on by default; `OK`). If the screen shows leftovers or corruption, build with `-DRP_PUSH_DIFF=0` or run the workflow with `push_diff=0` (see [Building](../building.md)). The ILI9341 build always pushes full frames.

## The "Nyx Modern" look

- **Squircle icons** (rounded squares) with soft shadows and edge highlights; neon icon colors are softened automatically.
- **Aurora background**: two soft radial glows in the theme's accent color on pages such as Settings (replaced by a flat background on screens that use hardware scroll in portrait, see above).
- **Settings** with colored icon chips on each row (the pressed row is highlighted, the list glides after a flick, and the WI-FI section shows the connected network and signal), **bento-style Home widgets** (clock, battery, music, weather) and a **flat keyboard** with a press effect.
- **App transitions**: a Home icon grows into the app screen when opened and shrinks back to its icon when closed; the window keeps rounded corners the whole way (radius icon -> 18 px -> 0), also when you close an app by swiping up and the window follows your finger. Toasts and the Dynamic Island appear with smoother animations.
- **Home widget animations**: clock digits change smoothly, the battery ring fills when Home opens, and the weather icon moves gently (only while Scroll Hardware is Off, see above).

## Charging animation `OK`

When a charger is plugged in, the lock screen shows a small black hole with an accretion ring that pulses for about 4.6 seconds. The ring's arc length follows the battery percentage, and the text changes to "Fully charged" at 100%. Touching the screen stops it. The animation appears only if **all** of the following are true:

- The phone is on the lock screen (the AOD is woken automatically).
- About 8 seconds have passed since boot.
- The previous state was "not charging" for at least 1.5 seconds, and then the charger was plugged in (a charger already connected at boot does not trigger the animation until it is unplugged first).
- The INA219 is readable and the charge current exceeds 20 mA (the current direction can be reversed in the Battery tab if the status never changes to "Charging").

## New system gestures `OK`

| Gesture | How it works |
|---|---|
| **Pull-to-refresh** | Pull down from the top strip of the screen (left of the search button) in apps that have a reload action: Update, NEO Asteroid, EPIC Earth and NASA Gallery. An indicator circle follows your finger and fills; release after it is full to reload. |
| **Left-edge swipe-back** | Touch the left edge of the screen and drag right; a "<" bubble follows your finger, and releasing after a long enough drag goes back. Active only in non-game, non-editor apps so it does not interfere with D-pads, the drawing canvas or typing. |
| **Finger-following panels** | The Control Center and Notification Shade grow with your finger as you pull; release to open (with a small bounce) or close. |

## Notifications and App Switcher (v133) `OK`

| Feature | How it works |
|---|---|
| **Per-app grouping** | Notifications from the same app are merged into one row (the newest) with a count chip. Tap the chip to open/close the group; rows below slide smoothly. |
| **Swipe to dismiss** | Swipe a row left/right past one third of the screen width (or flick quickly). On a parent row the whole group is removed; on a child row only that entry. A light vibration fires once when crossing the threshold. |
| **Quick actions** | Long-press a row (~0.45 s, finger still): **Open** (if the notification has a linked app), **Delete**, **Cancel**. Tap outside the row to cancel. |
| **Scrolling and feedback** | The list glides after a flick; touching it stops the glide without a tap. The pressed row is highlighted. Tap the title to jump to the top. Notifications under one minute old have an accent dot, and age labels refresh every 15 s. A notification without a linked app does not close the shade; for such a group, tap the row to open or close it. |
| **Switcher card previews** | A 64×48 thumbnail of the app's last screen, captured from the canvas just before leaving the app. At most 8 thumbnails in PSRAM; they disappear on reboot or when the card is closed. Disable with `-DSW_THUMB_ENABLE=0` if the capture seems to hold up transitions. |
| **Close all** | A chip at the top right of the Switcher; equivalent to swiping up each card (the app's RAM cache is released too). |
| **Closing the switcher** | The close animation ends as soon as the spring is nearly settled (`SW_CLOSE_END`, 0.06) and stops drawing cards that have faded below 25%, so no empty panel sinks slowly at the end. When it finishes, the next frame is pushed in full (`rpPushForceFull()`), so row-diff push cannot leave switcher rows on the panel. |

Note: the Notification Shade panel now adapts its height when its content changes, and the scroll limit is computed from the real panel height. Previously, in landscape, the bottom two rows could not be reached. The notification age label ("N hours ago") was also fixed; the old format was invalid.

## PIN pad and glass look `OK`

A round of UI polish for the lock PIN pad and a few screens that share its look. All of it only changes how things are drawn (or how a gesture is read); button positions, touch areas and the PIN hash/lockout logic are unchanged.

| Feature | Marker | What it does |
|---|---|---|
| **PIN pad** | `LC_UI_V3` | Keys are translucent glass circles with a thin ring; a pressed key fills with the accent colour and gets a soft halo. Small letters (ABC, DEF, ...) appear under the digits when the keys are big enough (portrait). The PIN dots sit in a glass capsule (empty = small dot, entered = big dot) that turns red on a wrong PIN. *Batal* is plain text. Pattern nodes get a faint ring. |
| **Lockout screen** | `LC_LOCKOUT_V1` | The countdown reads `4:59` or `1:00:00` instead of raw seconds. While locked out the digit keys are dimmed and show no press effect. |
| **Lock-type menu** | `LC_MENU_V1` | The *Kunci Layar* menu (None / PIN / Pattern / Cancel) uses the same glass panel with a ring and pill buttons; *Cancel* is a ghost button. |
| **Calculator, numeric keypad, Home page dots** | `GLASS_UI_V1` | Calculator and keypad buttons are pills with a thin ring. The active Home page dot is a pill that stretches and follows the swipe. |
| **Landscape page swipe** | `PAGER_FEEL_V1` | A slightly diagonal swipe counts as a page swipe (vertical drags do nothing in landscape), the release speed also uses the average speed of the whole stroke so short quick swipes flip the page, and the flick threshold is 0.12 px/ms. |
| **Swipe and Dynamic Island** | `DI_SWIPE_DEFER_V1` | While a Home page is moving, the island's redraw requests are deferred and drawn once when the motion ends, so a pulsing or expanded island no longer makes the swipe stutter. The island freezes for a moment during the swipe. |
| **Zoom block and icon style** | `ICONZOOM_V1` | With *Icon style* set to black or white background, the open/close zoom block uses the same colour as the icon (same rule as `drawAppIcon()`) instead of the app's own colour. |

## Status bar icons, Control Center music card and Battery saver (SYSUI) `BETA`

Not yet compiled on the real build or tested on a device. Each change has its own marker in the code (`SYSUI_*_V1`).

| Feature | Marker | How it works |
|---|---|---|
| **Locked-rotation icon** | `SYSUI_ROT_V1` | A small circular arrow with a padlock appears in the status bar while auto-rotate is off (same place and style as the silent-mode bell). |
| **Music icon** | `SYSUI_MUS_V1` | A small note appears while a song is **playing** (not while paused), so you can tell music is running in any app. It refreshes when the screen redraws. |
| **Recording dot** | `SYSUI_REC_V1` | A small red dot, drawn right after the battery percentage so it is never pushed out, while the microphone or camera is in use: AI Chat voice recording, Voice Memo, video recording in the Camera app, or the Camera app open (live preview). Phone calls are not included. |
| **Narrow screens** | | In portrait (240 px) the icons share the row with the clock. The rotation and music icons have the lowest priority and are skipped when their space would touch the clock or the notification dot; the recording dot is never skipped. |
| **Music card in Control Center** | `SYSUI_CC_MUSIC_V1` | A 28 px card under the tiles: mini cover (or a note when the cover is not available), the title cut with `..` to fit, a play/pause button and a next button. Tapping the title, or the card when nothing is loaded, opens the Music app. The card is always there so the panel height never jumps. The data comes from the existing `homeMus*` functions. In portrait 240x320 the tiles are now 38 px tall (47 px before) and the icon badge shrinks to fit above the label; landscape and the 480x320 variant keep their size. |
| **Music pill in the Dynamic Island** | `SYSUI_DI_MUSIC_V1` | When the song changes (or a song starts), the island swells for about 2.6 s with the mini cover and the title; tap it to open Music. It is not written to the Notification Shade. It does not appear on the Music screen, while locked or in AOD, with the Control Center open, while another island event is showing, within 2.5 s of the previous music pill, or when silent mode holds back the island. |
| **Weather on the Lock Screen** | `SYSUI_LOCK_WX_V1` | One line under the clock, for example `29 C  Berawan`, shortened to `29 C` if it does not fit. It is hidden when there is no weather data yet or no free room, and the notification cards move down by 12 px when it is shown. The notification cards themselves already existed (`NOTIF-LOCK`). |
| **Battery saver** | `SYSUI_SAVER_V1` | The 12th Control Center tile (3x4 in portrait, 6x2 in landscape). When on: brightness is lowered to at most 70/255 (the old value is restored when you turn it off, unless you moved the slider above 70 meanwhile), the Home weather icon animation (`WX_ANIM_MS`) stops redrawing, and the AOD starts after 4 s on the lock screen and 6 s on Home. It is not saved: it is off again after a restart. No long-press action. |

The App Switcher already shows how long ago each app was used under its name (for example `2 mnt lalu`), so nothing was added there.

## Ghost-touch protection

If the touch panel sends false touches, the system rejects points in dead boxes, outside the screen, or with low pressure, and then holds all input until the screen is truly quiet. At boot, if ghost touches are detected, the calibration wizard is skipped and default calibration is used without being saved. The thresholds and dead boxes are set by the `TOUCH_*` constants in `phone.ino`; real finger touches may also be rejected while ghost touches are continuously active.

## Personalisation

- **Wallpaper.** Two wallpapers, one per orientation: `wallpaper2.jpg` (horizontal) and `wallpaper1.jpg` (vertical). Put them on the SD card, or upload them through the Web File Manager. The one that matches the screen orientation is used, and it switches when you rotate the screen. If an orientation has no file, `wallpaper.jpg` is used for it (the old single-wallpaper name still works). It applies to Home and the Lock Screen and takes effect immediately without a restart. The image fills the screen and the edges that do not fit are cropped, so use the screen size (for example 480x320 horizontal, 320x480 vertical).

**Wallpaper app (Settings > Display).** Gets a photo for you instead of copying a file. Pick the **Source**: *Picsum* (random photo, no key) or *Unsplash* (search by keyword, or random when the box is empty). Type a keyword in the search box and tap *Search* (typing a keyword switches the source to Unsplash). The photo is downloaded at the screen size and shown as a **preview** with the credit (*Photo by ... / Unsplash*); tap **Apply** to set it, **Next** for another one, or **Discard**. **Style** (Normal, Black & white, Blur) changes the previewed photo in place. Progressive JPEGs, which Picsum and Unsplash often send, are supported: they are decoded with `stb_image` and saved as a baseline JPEG, so the file Home reads is always a normal JPEG. Unsplash needs a free Access Key (create an application at unsplash.com/developers): paste it on its own line in `/unsplash_key.txt` on the SD card (the file is created the first time you use Unsplash; it is encrypted on first use, like `nasa_key.txt`). A demo key allows 50 API requests per hour; one request lists 10 photos, and downloading the images does not count. When you use a photo the app reports the download to Unsplash, as their API guidelines ask. As with the other online features, the connection does not verify the server certificate.
- **Edit Home.** Reorder icons and hide apps from the grid. A *Reset* button with confirmation is provided.
- **Profile.** An avatar and owner-name card at the top of Settings; the photo is picked from the SD card.
- **About Phone.** Device and system information. A scrolling page with an identity card (logo or owner photo, name, NyxOS version, board), three quick tiles (battery, free RAM, chip temperature) and sections for Devices, Software, Processor, Memory, Power, Network and System. Firmware, RAM, PSRAM, SD card and battery show a usage bar (orange from 75 %, red from 90 %; the battery bar turns orange at 30 % and red at 15 %). A value that does not fit next to its label drops to a second line. Drag to scroll (it glides after you lift your finger); tap the title to jump to the top.
- **Backup & Restore.** Save and restore all settings to the SD card, opened from Settings → About. See [System tools](./system-tools.md#settings-backup-and-restore-ok).

## Accent color from the wallpaper (ACCENT_WP_V1) `BETA`

*Settings > Display > Accent color* has two choices: **Theme** (default, the accent colors of the chosen theme) and **Wallpaper**. In *Wallpaper* mode the accent color of the whole UI (buttons, sliders, selected segments, highlights, the first two app icons) is taken from the wallpaper that is on screen.

- **How the color is chosen.** About 560 evenly spread points of the wallpaper are read. Almost gray and almost black pixels are ignored; the others vote for one of 12 hue buckets (30° each) with a weight of saturation × brightness, and the winning bucket (with its two neighbours) gives the hue. *Accent* uses that hue; *accent 2* uses the hue plus 40°.
- **Dark and light themes.** The accent is built per theme: bright and soft on dark themes (brightness is lowered when the color would be too light for white text), deeper on the light themes (*Light*, *Pastel*). The *good* (green) and *danger* (red) colors never change.
- **When it is recalculated.** Every time the wallpaper is loaded: a new wallpaper from the Wallpaper app or the Web File Manager, a deleted wallpaper, or a rotation (each orientation has its own wallpaper, so the accent can change when you rotate the phone).
- **Fallback.** No wallpaper, or a wallpaper that is almost gray or black and white: the accent of the theme is used. Switching back to *Theme* restores the original colors at once.
- **Settings.** NVS key `ui` / `accwp` (0 = Theme, 1 = Wallpaper). The row is found by searching for *accent*, *aksen* or *wallpaper*.
- **Tests.** The color math lives in `firmware/phone/accent_color.h` and is tested on a PC with `bash tests/accent/run.sh` (HSV and RGB565 round trip, dominant hue on synthetic wallpapers, gray and black or white wallpapers, the 360°/0° wrap-around, brightness limits). The Settings row and the live recoloring have not been tested on a device yet.

## Emoji `OK`

Emoji appear throughout NyxOS text (keyboard, Notepad, Chat, AI Chat/Gemini and more) as colored 10, 16 or 24 px sprites, following the line height. LovyanGFX's built-in fonts only accept 16-bit character codes, so emoji are stored in the firmware as private-use code points (PUA, `U+E000` + sprite number) and every `setFont()` is wrapped by `emjF()`. The boundary between the firmware and the outside world is guarded by `emjNormalize()` (when reading) and `emjToWire()` (when writing or sending), so `.txt` files on the SD card and Chat messages remain standard UTF-8 that can be opened on an ordinary phone or PC.

| Set | Description |
|---|---|
| **Built-in** | 54 hand-drawn sprites (`emoji_data.h`, generated by `tools/gen_emoji.py`). Always present as a fallback. |
| **From SD** | The `/emoji.bin` file in the SD card root, generated by `tools/make_emoji_bin.py` from Noto Emoji or Twemoji PNGs. At boot only the code-point index is loaded into PSRAM; sprites are read from the SD on first use and kept in an LRU cache. It replaces the built-in set. Replacing the file only needs a restart. |

**Creating `emoji.bin`** (example in Termux; needs Pillow: `pkg install python-pillow`, or `pip install pillow`)

```bash
git clone --depth 1 https://github.com/googlefonts/noto-emoji ~/noto-emoji
python3 tools/make_emoji_bin.py ~/noto-emoji ~/storage/downloads/emoji.bin
```

Recognised sources (a `git clone` folder searched recursively, or its zip file): Noto (`png/128/emoji_u1f600.png`) and Twemoji (`assets/72x72/1f600.png`, repo `jdecked/twemoji`). Copy the result to the SD card root as `/emoji.bin`, then restart the phone. To inspect a generated file on a PC or in Termux, run `python3 tools/preview_emoji_bin.py emoji.bin check.png` (it checks the size and renders the sprites to a PNG).

**Emoji keyboard.** The emoji page opens from the smiley button next to `123`: 30 emoji per page (3 rows × 10), the `<` and `>` buttons change page, and the `space n/N` label shows the current page. The order is popular faces, hearts and common symbols first, then the rest by code point. Backspace removes one whole emoji.

**Emoji set limitations**

- **Single emoji only (one code point) from `U+231A` upward.** Multi-code-point sequences have no sprite of their own. Skin-tone modifiers, ZWJ, `VS-16` and keycaps are dropped when displayed: 👍🏽 appears as 👍, 👨‍💻 appears as two separate sprites (👨 and 💻), and `1️⃣` appears as `1`. Flags appear as a `?` box.
- An emoji that is not in the set is drawn as a `?` box (it is not lost and does not corrupt the text).
- **At most 4000 sprites** (PUA slots `E000` to `EF9F`; `EFFF` is reserved for the `?` box). This limit is practically never reached since Noto only has about 1,400 single emoji.
- **Memory and SD.** An `emoji.bin` file is `16 + N × 1868` bytes (N emoji; three sprite sizes): 1,390 emoji ≈ 2.6 MB. The file is **not** loaded in full: PSRAM only holds the code-point index (~12 bytes per emoji) plus an LRU cache of 128 sprites per size, allocated when that size is first used (10 px ≈ 25 KB, 16 px ≈ 64 KB, 24 px ≈ 144 KB). The SD file stays open while the set is active and sprites are read through a small buffer in internal RAM. Consequently, the SD card must stay inserted: if it cannot be read, emoji not yet in the cache appear as `?` boxes (three consecutive failures close the file; already-cached emoji still display). Opening the emoji page for the first time causes a brief pause because ~30 sprites are read from the SD.
- If the file is missing, the SD card cannot be read, the header or size does not match, the file size is too small, or PSRAM is insufficient: the built-in set is used without an error message.
- **Chat:** usernames are ASCII only (emoji in names are not sent). Emoji in messages are sent as standard UTF-8.

## Keyboard dictionary (word suggestions and autocorrect) `OK`

A thin row of **3 word suggestions** for the word being typed appears above the keys, with an `ab` mode button on the left. It is active in **Notepad** and **Chat**. Password, URL, SSID, API key, name and search fields deliberately do not use it. AI apps are not included because their screen hides the input box while the keyboard is open, so corrections there would not be visible.

| Action | Result |
|---|---|
| Tap a suggestion | The word being typed is replaced by the suggestion, followed by a space. |
| Press space, `,` `.` `?` `!` | A mistyped word is auto-corrected. The word about to be corrected is shown in the accent color in the suggestion row **before** space is pressed. |
| Press **Backspace** right after a correction | Reverts to what you originally typed and the word is **learned** (not corrected again). Stored in NVS (max. 120 words). Foreign words typed twice are also learned automatically. |
| Tap the `ab` button | Cycle the mode: **suggestions + correction** (accent-colored button) → **suggestions only** (underlined) → **off** (struck through). The choice is saved. |

*Autocorrect rules (conservative, so that valid words are not damaged).* Only when the word is **not** in any dictionary, is at least 4 letters long, has the same first letter, and there is a dictionary word one **plausible typo** away: a doubled letter (`nasii`), adjacent keys on QWERTY (`makab` → `makan`), a missing letter, or two swapped letters (`thier` → `their`). Left untouched: capitalised words in mid-sentence (names), `NASA`/`iPhone`, emails/URLs/hashtags/codes with digits, words with apostrophes (`don't`), repeated laughter (`hehe`, `wkwk`) and deliberately stretched letters (`yaaa`).

*Dictionaries.* Built in: ~1,290 Indonesian words (including slang: `gak`, `udah`, `banget`, `mager`) and ~940 English words, from `tools/kamus_id.txt` and `tools/kamus_en.txt` (order = approximate frequency; `python3 tools/gen_kamus.py` turns them into `firmware/phone/kamus_data.h`). The language you type more often is prioritised in suggestions. **Optional extra dictionary:** put `/kamus.txt` in the SD card root (one word per line, most frequent first; the `word 1234` format is also accepted; 2 MB maximum). It is loaded once into PSRAM when the keyboard is first used. A word that is not in the dictionary may be corrected wrongly; one press of Backspace immediately undoes it and prevents it from recurring. A fuller dictionary from the SD card reduces this.

The logic is tested on a PC (`tests/dictionary/`) and the feature has been used on a device.

## Factory reset `OK`

*Settings > About > Factory reset* (tap twice within 4 seconds) erases all settings stored in NVS and the settings copies, API key, broker logins and AI memory on the SD card, then restarts. Your own files on the SD card (photos, music, books, memos) and the firmware stay. Afterwards the phone starts like a new one and asks for screen calibration.

## Weather app and city (WEATHER_APP_V1) `BETA`

Not yet compiled on the real build or tested on a device.

The **Cuaca** app shows the current weather (temperature, condition, feels-like, humidity, wind, rain chance) an hourly forecast for the next 24 hours (swipe the strip left and right) and a 5-day forecast (Open-Meteo, no API key). Tap anywhere outside the hourly strip to refresh. **Ganti** opens a city search: type at least 3 letters, tap **Cari**, then tap a result. The city is saved in NVS (`wx`: `city`, `lat`, `lon`) and is also used by the Home weather card and the Lock Screen weather line. Without a saved city the old default coordinates are used. Names are shown in plain ASCII (accented letters are dropped).

## Flights app (FLIGHT_APP_V1) `BETA`

Not yet compiled on the real build or tested on a device.

The **Pesawat** app draws the aircraft around the city chosen in the Weather app (north up; centre dot = the city). Arrows show the direction of travel, red means an emergency squawk, grey means on the ground. The list is sorted by distance; tap a row (or a plane on the radar) for registration, squawk, vertical rate and distance in km, tap again to close, drag to scroll. The radius button cycles 25 / 50 / 100 nautical miles; **Muat** refreshes now, and the app refreshes by itself every 15 s while open. Needs WiFi. Data comes from airplanes.live (free, non-commercial, 1 request per second) with adsb.fi as a fallback; coverage depends on volunteer receivers, so remote areas can look empty. Altitudes are barometric (FL = hundreds of feet above 18 000 ft).

## Satellites app (SAT_APP_V1) `BETA`

Not yet compiled on the real build or tested on a device.

The **Satelit** app lists low-orbit satellites (pill: *Stasiun* = space stations incl. ISS, *Cuaca* = weather, *Sains* = science incl. Hubble) with their live elevation, compass direction and altitude as seen from the city chosen in the Weather app. Tap a satellite for details: the **Langit** view is a sky chart (centre = overhead, north up, east on the left) with the path of the next pass; **Peta** is a world map with the ground track (past 10 min grey, next 90 min coloured), the satellite's visibility footprint and your city. Below it: elevation, azimuth, range, altitude, speed, sub-satellite point and the next passes (start time, minutes, peak elevation `elNN`, direction of rising > setting; compass letters U/TL/T/TG/S/BD/B/BL). Needs WiFi once to download orbit data and the NTP clock; afterwards positions keep working offline until the data gets old (accuracy drops after a few days). **Muat** refreshes the orbit data but refuses if it is younger than 2 hours, as CelesTrak asks. Only low orbits are supported.

## WiFi CSI app (WCSI_V1) `BETA`

Not yet compiled on the real build or tested on a device. The signal processing is tested on a PC with synthetic signals (`tests/wificsi/run.sh`).

The **WiFi CSI** app (System category) shows what the WiFi radio measures about the channel between your router and the phone. It needs WiFi in station mode and the custom core libraries built with `wifi_csi` on (see [Building](../building.md)). It starts by itself when you open it; **Mulai/Henti** starts and stops it. Tabs:

| Tab | Shows |
|---|---|
| **Amp** | Amplitude of the 52 subcarriers (-26 ... +26). Bright line = now, dim lines = min/max of the last ~3 s. Tap the graph to pause / resume. |
| **Heat** | Waterfall, newest row on top. **Delta** (default) colours each cell by its difference from that subcarrier's mean, so movement shows as colour changes; **Abs** uses absolute amplitude. |
| **Fase** | Phase per subcarrier after unwrapping and removing the linear slope and offset (these come from timing and frequency offsets, not from the room). |
| **Orang** | State (empty / motion / just moved / person still / analysing / waiting for packets), motion score as a multiple of the threshold, breathing rate, 30 s motion graph and the breathing spectrum. **Kalibrasi** needs about 15 s with the room empty and is remembered per router; **-** / **+** set the sensitivity 1-5. Breathing is only calculated after 20 s without motion. |
| **Info** | SSID, BSSID, channel, width, PHY class, RSSI, noise, packet rate and counters (used / dropped by the filter / dropped by the queue). Tap **Ping** to change the gateway ping interval, **Sumber** to switch between router-only and all senders, **Filter CSI** to switch the hardware channel filter (restarts capture). |

**Rek** records every accepted packet as one CSV row (`ms,rssi,noise,sig,cwb,ch,len`, then `re,im` for each of the 52 subcarriers, order -26 ... -1, +1 ... +26) to `/csi/csi_YYYYMMDD_HHMMSS.csv` on the SD card, so amplitude and phase can be computed offline. Recording stops when you leave the app. Expect roughly 15-20 KB/s at 50 packets per second.

**Limits.** Only the legacy long training field (LLTF, 20 MHz) is used. Motion and presence need a calibration in your room and depend on the router distance; breathing needs the phone to stay still, one person within about 1-3 m who stays still for 30 s. It does not show pose or position and cannot see through walls. Recording and the pings add load; if internal RAM gets tight, turn the ping off in *Info*.

## Earthquake app (GEMPA_APP_V1) `BETA`

Not yet compiled on the real build or tested on a device.

The **Gempa** app lists earthquakes published by BMKG (Indonesian meteorology and geophysics agency). The tab button cycles **Terbaru** (latest event), **M5+** (last 15 events of magnitude 5.0 or more) and **Dirasakan** (last 15 felt events); **Muat** refreshes now, and the app refreshes by itself every 60 s while open. Magnitude colour: green < 4, white 4-4.9, accent 5-5.9, red 6 or more or any event with tsunami potential. Tap a row for the full region, tsunami potential, where it was felt, time, coordinates and the distance to the city chosen in the Weather app; tap again to close, drag to scroll. Needs WiFi. Data: BMKG open data, please credit BMKG.

## Theme app: Wallpaper and Icon Packs

The former Wallpaper app is now **Theme** with two tabs.

- **Wallpaper**: unchanged (Picsum / Unsplash, preview, Apply). The search box moved to its own row under the tabs.
- **Icons**: a catalogue of icon packs downloaded from the `iconpacks` GitHub release (Tabler, Lucide, Feather, Bootstrap, Heroicons, Phosphor Fill/Thin). Each row previews four icons. **Get** downloads and verifies the pack (SHA-256), **Use** applies it to the Home screen, Control Center and app switcher, **x** deletes it. The built-in Phosphor set is always available.

Storage: packs live in `/iconpacks/<id>.icp` and the active choice in `/iconpack.cfg`, both on internal FFat (no NVS). A pack only overrides the symbols it has; anything missing falls back to built-in Phosphor. Needs WiFi for the catalogue and downloads. BETA: not yet tested on hardware.

## Time Capsule, Rise Days and Night Sky (KAPSUL_V1, BANGKIT_V1, LANGIT_V1) `BETA`

Not yet compiled on the real build or tested on a device.

**Kapsul Waktu** keeps messages to your future self. Tap *+ Baru*, write the message, pick how long it stays locked (1 minute for testing, 7 days, 30 days, 3 months, 6 months, 1 year) and tap *Kunci kapsul*. Locked capsules show only a countdown; when the time comes you get a notice and can read the message. A synced clock is required to create or open a capsule. It is a promise lock, not a safe: the file `/kapsul.dat` on the SD card is plain text.

**Hari Bangkit** tracks up to 6 daily habits. Tap the circle to check today, tap the row for streak, badges and a 12-week calendar. In *GitHub* you set a username; the habit marked *Centang otomatis dari GitHub* is then checked for every day with a public push (last 90 days). Private repositories do not appear in GitHub's public events.

**Langit Malam** shows the sky above the city chosen in the Weather app, full screen, with three views (open the bar with the round `=` button at the bottom right): **Arah** (Aim) follows the phone like a star-chart app: lift it to the real sky and the stars on screen match the ones above you. Tilt (up/down, roll) comes straight from gravity; the compass heading comes only from the gyroscope (the board has no magnetometer), so it slowly drifts. Fix it by dragging left/right, or pick an object, point the screen centre at it and tap **Sejajar** (Align; with nothing picked it aligns to North). Hold the phone upright for a moment after opening so the app learns how the motion sensor is mounted; **Balik** flips the direction if the sky moves the wrong way. **Geser** (Pan) is the same view moved with a finger, and **Peta** (Map) is the old all-sky circle (North up, East left). Zoom with the `+` / `-` buttons. The sky is alive: stars twinkle, a shooting star crosses now and then, the Milky Way band shows on dark nights, the horizon glows at dusk and the Moon is drawn with its real phase (twinkle and shooting stars are off in battery saver). Tap a star or planet for a small card: distance, constellation, rise and set time, a short fact, and for stars the year the light you see left. **Malam ini** (Tonight) summarises sunset, the Moon and what is up. **Leave a message for this star** writes a normal Time Capsule whose text starts with `Untuk bintang <name>`, locked for 1 minute to 1 year; the star card then shows how many messages wait there. The arrows shift time by 1 or 6 hours and *Sekarang* returns to now. Auto-rotate is switched off while the app is open. Planet and Moon positions are accurate to about 1 degree, which is enough to answer "what is that bright star?", not for navigation.

**Cloud storage for Kapsul and Hari Bangkit.** Both apps also keep their data in your Supabase project (table `device_vault`). Run `supabase/vault.sql` once in the SQL editor, after `setup.sql` and `backup.sql`. The data is encrypted on the phone with the same key as Cloud Backup, so the database only holds random bytes. Tap the status line at the bottom of an app to sync again. Without WiFi everything keeps working locally and syncs later; if both copies differ, the newer one wins.
