<div align="center">

# Accretion Phone · NyxOS

**A do-it-yourself smartphone with an operating system written from scratch, running on a single ESP32-S3.**

[![Build Firmware](https://github.com/silentproject2025/ren_phone/actions/workflows/build-firmware.yml/badge.svg)](https://github.com/silentproject2025/ren_phone/actions/workflows/build-firmware.yml)
[![Build CAM](https://github.com/silentproject2025/ren_phone/actions/workflows/build-cam-coprocessor.yml/badge.svg)](https://github.com/silentproject2025/ren_phone/actions/workflows/build-cam-coprocessor.yml)
[![Build Nyx Apps](https://github.com/silentproject2025/ren_phone/actions/workflows/build-nyxapps.yml/badge.svg)](https://github.com/silentproject2025/ren_phone/actions/workflows/build-nyxapps.yml)
[![Nyx Apps tests](https://github.com/silentproject2025/ren_phone/actions/workflows/nyxapp-tests.yml/badge.svg)](https://github.com/silentproject2025/ren_phone/actions/workflows/nyxapp-tests.yml)
![Version](https://img.shields.io/badge/version-1.0.7-green)
![MCU](https://img.shields.io/badge/MCU-ESP32--S3-red)
![Framework](https://img.shields.io/badge/framework-Arduino-00979D)
[![License: AGPL v3](https://img.shields.io/badge/license-AGPL--3.0-blue)](./LICENSE)

</div>

NyxOS is neither Android nor Linux. The launcher, notification center, network stack, emulators, media players and even the graphics engine are custom code running on top of FreeRTOS.

| | |
|---|---|
| **Microcontroller** | ESP32-S3, 16 MB flash, 8 MB OPI PSRAM |
| **Built-in apps** | 61 entries in the app table on Accretion v3, 57 on the other boards; 3 more when the optional NASA apps are switched on with `-DRP_NO_NASAAPPS=0` (checked at compile time by a `static_assert` on `apps[]` in `phone.ino`). Some entries, such as *Home Layout* and *Developer options*, are hidden from the Home grid and opened from Settings |
| **Code size** | 113,309 lines of main firmware and 1,720 lines of coprocessor firmware; **212,558 lines of hand-written code** in the whole repository (154,979 without the patch scripts). See [Code size](#code-size) |
| **UI language** | English (default) and Indonesian, switchable in *Settings → Language* |
| **Version** | 1.0.7 (see [`VERSION`](./VERSION)) |
| **License** | AGPL-3.0 |

> **A note on testing status.** Most features were tested by the maintainer on physical hardware. Please be aware of these exceptions up front:
>
> - **Phone calls** (SIP) are `OK`: tested between devices in different cities, plus a `sip2sip.info` account (SIP over TCP). **LAN mode** and **TURN** are still unconfirmed (a call between two cities cannot test LAN mode).
> - **NyxPPU** is an experiment (phase 1) and **SPI overclock** depends on cable quality.
> - **Nyx Apps** (native ELF apps) is `PARTIAL`. The ELF loader and the example app `hello` are **confirmed running on a real phone** (it shows text, a frame counter and reacts to touch). Not yet confirmed on a device: the **Nyx Store**, the SD-card vs. internal-flash storage choice, the other example apps (`bounce`, `memhog`, `notes`, `leaky`), the watchdog, and file access and HTTP from inside an app. The memory manager and the host API are also tested on a PC, and CI compiles the example apps to real ELF files and offers them on the web flasher. The loader is only present when the custom core libraries are built with the `elf_loader` option (on by default in that workflow). The normal automatic build does **not** create those libraries; see [what the automatic build does and does not do](#what-the-automatic-build-does-and-does-not-do).
> - **Security hardening** (Web File Manager login, encrypted API keys, random Remote Control password, optional signed OTA updates) is `OK`: its core logic is covered by PC tests (`tests/security/`) and it has been used on devices. Signed OTA stays off until you add a public key; see the [security notice](#security-notice).
> - **SysMem** (the central memory manager for the main firmware) is `OK`: its core logic is tested on a PC and the firmware has been run on devices.
> - **Device registry** (anonymous, one-time registration with a public dashboard) is `OK`; see the [security notice](#security-notice).
> - **Backup & Restore**: the **Cloud** tab (back up and restore) is tested on a device; the **SD Card** tab is `OK` too. **Chess** online is `OK`: tested between two devices in different cities over a real broker. The AI levels (Mirror, the Gemini referee) were tested on a PC; only the on-device measurements listed in the [Chess page](./docs/features/chess.md) are confirmed.
> - **ST7796 display tricks beyond Home** are `OK`: hardware scroll on other portrait screens (Settings, Files, Chat, Books and more) and row-diff screen push (`RP_PUSH_DIFF`, on by default in ST7796 and Aether builds). If the screen shows leftovers or corruption, build with `push_diff=0`. The **Aether Board** profile is `OK`: an outside tester in another city ran it on a real board (firmware 1.0.4, standard and high-performance builds): it boots and runs the full UI, shows the microSD icon and reads the battery. The parts of that board the test did not cover (the LSM6DS3 motion sensor and the WROOM UART2 link) are not confirmed yet.
>
> - **Suara AI** (Gemini Live over WebSocket, voice conversation, voice and model picker) is `OK`: tested on a device by the maintainer. With *Output: BT* the answer is played as one open stream to the TWS without gaps between pieces (AI_STREAM_V1).
>
> - **Speaker output** (optional MAX98357A module: Music *Output: SPK*, call audio through the speaker, MP3 from internal flash) is `BETA`: not yet tested on hardware. Bluetooth stays the default output.
>
> - **Online music** (Jamendo search and streaming in the Music app, through the Bluetooth TWS earbuds or the optional speaker) is `OK` with *Output: BT* (the speaker path is still `BETA`, see above). It needs Wi-Fi and a Jamendo `client_id` in the build (`JAM_CLIENT_ID`, normally the GitHub Secret of the same name; forks without it get a placeholder and no results). The Audius source needs no key and is the default when the build has no Jamendo id.
>
> - **WiFi CSI** (the *WiFi CSI* app: amplitude, heat map, phase, motion / presence / breathing detection and recording of raw CSI to the SD card) is `BETA`: its signal processing (`wificsi_core.h`) is tested with synthetic signals on a PC (`tests/wificsi/`), but the app is not yet compiled on the real build or tested on a device. It replaces the earlier *WiFi Sensing* app. It needs CSI in the custom core libraries (input `wifi_csi`, on by default). Some labels on its screen (for example *Orang* and *Fase*) are still Indonesian only.
> - **Automatic broker login** (Chat and Chess fetch their MQTT host, username and password from Supabase, plus the **Refetch** button) is `OK`: tested on devices. The login is **not secret**; see the [security notice](#security-notice).
>
> - **Accretion v3** (Accretion v2 plus a Luckfox Pico Mini B linked over SPI) is the newest platform and is still labelled `EXP` as a whole (one unit). These parts are `OK`: tested on a device by the maintainer: the Luckfox as the phone's storage; **DOOM on the Luckfox** (above 35 fps, FPS counter, smooth drag-to-look, quick save / quick load / autosave, the WAD picker, sound effects through the speaker and through the TWS earbuds); the **GBA and NES emulators** with sound; the **video player** (MP4 with sound, cache, RAM buffer, adaptive speed, 1:1 view); Terminal, the HWmonitor Luckfox tab, shared shutdown and updating the Luckfox from the phone; *Luckfox Score*, the boot loader animation, automatic freeing of space before an upload, the storage warning, the wallpaper and Gallery thumbnail pipeline (`wpprep`, RGA) and the wallpaper cache. Doom sound on the other board variants (local engine, `DOOM_AUDIO_V1`) was tested by an outside tester in another city. The Maps (*Peta*) screen rendered by the Luckfox is not confirmed yet (`BETA`). See [Accretion v3 at a glance](#accretion-v3-luckfox-at-a-glance), the [Accretion v3 changelog](./CHANGELOG-accretion-v3.md) and [Hardware](./docs/hardware.md#accretion-v3-variant).
>
> - **Wake word on the Luckfox NPU** (the *Hei Nyx* wake word as an openWakeWord model, `nyxww`, with its embedding model on the RV1103 NPU) is `OK`: tested on a device by the maintainer. While it is on, the Luckfox core load went from about 100% to about 5%, and it feels more responsive in daily use. Detection quality has been judged by ear only; there is no systematic test with real voices yet. The full story, including everything that failed first, is in [Wake word on the NPU](#wake-word-on-the-npu-from-100-cpu-to-5).
>
> - **Newest additions** (see the *1.0.5* section of the [changelog](./CHANGELOG.md)) are `OK`: tested on a device by the maintainer: the Weather app, Satellites, the **Earthquake (Gempa)** app (BMKG data through a Supabase function, because BMKG rejects the ESP32 TLS handshake), **Icon Packs** and the *Icon style* setting, the Control Center restyle (volume slider, music card, Battery saver tile), the Dynamic Island music pill, the App Switcher, the PIN pad and glass look, the landscape page swipe feel, every Music addition (liquid glass cover, sleeve with a spinning record, real audio spectrum, synced lyrics, online playlist), Chat standby and the profile photo (both tested with a friend in another city), *Suara AI* with its voice and model picker, AI Chat actions and File Explorer on FFat. The spectrum with *Output: BT* needs a new ESP32-CAM firmware.
> - **Still `BETA`** (written and checked on a PC where possible, not yet tested on a device): the Flights radar, the status bar icons, the Lock Screen weather line, smoother scrolling while dragging and the portrait weather card text fit. Also `BETA` and unreleased: the faster page warm-up of the landscape Home pager (`HP_WARM_FAST_V1`) and `PSRAM_BSS_V5`; neither is tested on a device yet. Also `BETA` and new in 1.0.7: the **accent color from the wallpaper** option (*Settings > Display*), default off (*Theme*). Also `BETA` and new in 1.0.6: the Dynamic Island strip redraw (`DI_STRIP_V1`) and web search in AI Chat and *Suara AI* (Live), none of them tested on a device yet. The new *accretion* boot logo and its transition to the lock screen (dot, island, fade) are `OK`: tested on a device by the maintainer. Also `BETA` and new in 1.0.5: the anonymous **Nyx Score** upload, the extra icon packs (Phosphor Light and Regular, Ionicons, Material Design Icons, Remix Icon, Eva Icons, Iconoir), the server-checked creator badge, Chess matchmaking and 2-player mode, the library profiles, the lock screen, Control Center and landscape Home pager fixes, and the `PSRAM_BSS_V4` RAM move (not built on a device yet).
>
> - **Newer, written and checked on a PC but not yet confirmed on a device** (see the *Unreleased* sections of the [changelog](./CHANGELOG.md) and the [Accretion v3 changelog](./CHANGELOG-accretion-v3.md)): the text **Browser** app, **Minecraft** (v3 on the Luckfox, a smaller local version on the other boards), **Smart Crop** in the Gallery photo editor, **photo labels** from the Luckfox NPU, the wallpaper palette and ready-made Control Center blur (`.wpx`), the `webview` page renderer, the 2.8″ ST7789 build variant and the **wake word overlay with Gemini Live** (`WW_LIVE_OVERLAY_V1`; its own source comment says it was not yet compiled or run on a board). If you have tested one of them, please report it.
>
> Each feature is described in full in the [feature documentation](./docs/features/).

## Table of contents

- [Feature overview](#feature-overview)
- [Architecture at a glance](#architecture-at-a-glance)
- [Hardware](#hardware)
- [Accretion v3 (Luckfox) at a glance](#accretion-v3-luckfox-at-a-glance)
- [Accretion v3 PCB (rev B)](#accretion-v3-pcb-rev-b)
- [Custom Luckfox kernel](#custom-luckfox-kernel)
- [Wake word on the NPU: from 100% CPU to 5%](#wake-word-on-the-npu-from-100-cpu-to-5)
- [Quick start](#quick-start)
- [Repository layout](#repository-layout)
- [Continuous integration](#continuous-integration)
- [Documentation](#documentation)
- [Known limitations](#known-limitations)
- [Security notice](#security-notice)
- [Contributing](#contributing)
- [Support the project](#support-the-project)
- [License and acknowledgements](#license-and-acknowledgements)

## Feature overview

Status markers used throughout the documentation:

| Marker | Meaning |
|---|---|
| `OK` | Tested by the maintainer on a physical device and working well. |
| `PARTIAL` | Tested in specific scenarios; other scenarios are unconfirmed. |
| `BETA` | Code complete but **not yet tested on a device**. Bugs may remain. |
| `HW` | The code is correct; the end result depends on hardware quality. |
| `EXP` | Experiment or early scaffolding. |

> "Tested" means tested by the maintainer on **a single unit**. Other units with different cables or components may behave differently.

| Area | Feature | Status |
|---|---|---|
| **System UI** | Home, Lock Screen, Control Center, themes, squircle icons, bento widgets, app open/close animations — [details](./docs/features/system-ui.md) | `OK` |
| | Charging animation on the lock screen | `OK` |
| | Lock Screen clock styles, 25 in total (*Settings > Lock Screen > Clock style*): besides the first four there are *Segmen* (7-segment), *Titik* (dot matrix), *Flip*, *Cincin*, *Biner*, *Kata* (the time in words), *Analog Mini*, *Analog Angka*, *Garis*, *Neon*, *Gradien*, *Timbul*, *Besar-Kecil*, *Progres*, *Analog Romawi*, *Orbit*, *Kaca* (frosted glass), *Jangkung*, *Surya* (sun/moon arc), *Kapsul* and *Balon*; size, colour and position from *Atur jam* work for all. The landscape Home pager is warmed up while the screen is still locked (`-DRP_LOCK_PREWARM=0` turns it off) | `OK` |
| | Redesigned File Explorer (glass rows, file tiles colored by type), Nyx Apps list and Nyx Store screens (squircle icons, detail cards) | `OK` (File Explorer) / `PARTIAL` (Nyx Apps and Store screens) |
| | Landscape Home with swipeable pages (widgets first, then apps) and ST7796 hardware scroll (portrait Home grid, landscape page swipes) — [details](./docs/features/system-ui.md#home-pages-and-hardware-scroll-st7796) | `OK` (ST7796 builds) |
| | Hardware scroll on other portrait screens (Settings, Files, Notepad, AI Chat, Chat, Books, Backup, About, Gallery grid and more) — [details](./docs/features/system-ui.md#home-pages-and-hardware-scroll-st7796) | `OK` (ST7796 builds) |
| | Row-diff screen push (`RP_PUSH_DIFF`): only the rows that changed are sent to the panel | `OK` (ST7796; on by default in ST7796 and Aether) |
| | New gestures (pull-to-refresh, edge swipe-back, finger-following panels) | `OK` |
| | Grouped notifications, swipe-to-dismiss, quick actions, App Switcher previews | `OK` |
| | App Switcher carousel closes faster without a lingering card — [details](./docs/features/system-ui.md) | `OK` |
| | PIN pad and lock-type menu in a glass look: round glass keys with a thin ring, dots in a capsule that turns red and shakes on a wrong PIN, backspace icon, readable lockout countdown (for example `4:59`) — [details](./docs/features/system-ui.md#pin-pad-and-glass-look-ok) | `OK` |
| | Landscape Home swipe tuned like a phone launcher (slightly diagonal swipes and short quick flicks turn the page), page dots that stretch with the swipe, and the Dynamic Island no longer competes with the swipe | `OK` |
| | **Accent color from the wallpaper**: *Settings > Display > Accent color* (*Theme* or *Wallpaper*). In *Wallpaper* mode the accent of buttons, sliders and highlights follows the dominant color of the current wallpaper — [details](./docs/features/system-ui.md#accent-color-from-the-wallpaper-accent_wp_v1-beta) | `BETA` (color math tested on a PC; not yet tested on a device) |
| | Calculator and numeric keypad in the same glass look; the app open/close zoom block follows the *Icon style* (black or white background) | `OK` |
| | The portrait weather card shows the bold description and humidity inside its box | `BETA` (not yet tested on a device) |
| | [Developer options](./docs/features/system-tools.md#developer-options-ok): change pins without rebuilding (tried first, then confirmed), live ADC calculation or INA219 readings, found in *Settings > System*; unlock by tapping the *Firmware version* row in *About Phone* 7 times | `OK` |
| | Control Center restyle with volume slider, music card and Battery saver tile, music pill in the Dynamic Island — [details](./docs/features/system-ui.md) | `OK` |
| | Status bar icons (locked rotation, music, microphone/camera in use), weather line on the Lock Screen | `BETA` |
| | Color emoji (built-in set and full set from SD) | `OK` |
| | Keyboard dictionary (word suggestions + autocorrect) | `OK` |
| **Communication** | [Chat over an MQTT broker](./docs/features/chat.md) | `OK` |
| | [Phone calls (SIP and LAN)](./docs/features/phone-calls.md) | `OK` (SIP) / unconfirmed (LAN, TURN) |
| | [Chess (online and vs. AI)](./docs/features/chess.md) | `OK` (online) / `BETA` (AI Mirror level and Gemini referee) |
| | [Automatic broker login](./docs/features/chat.md#automatic-broker-login-ok) for Chat and Chess: fetched once from Supabase, with a **Refetch** button instead of the old *Set* button | `OK` |
| | Chat standby in the background (**Siaga** chip: off, stay connected, periodic, hybrid) with new-message alerts in the Dynamic Island | `OK` |
| | [Profile photo in the database](./docs/features/profile-photo.md): restored after an erase, shown in Chat and calls | `OK` |
| | Creator badge in Chat and Phone, and *Kreator* in *About Phone*, checked against a short list on the server (`supabase/creator.sql`); the Chat name now follows the public username | `BETA` |
| **Remote** | [Remote Control (web) and web gamepad](./docs/features/remote-control.md) | `OK` |
| **Media** | [Bluetooth music, AVI/MJPEG player, Gallery](./docs/features/media.md) | `OK` |
| | [Camera (OV2640 on the ESP32-CAM)](./docs/features/camera.md) | `OK` |
| | [Books (`.txt`, `.md`, `.epub`) and Project Gutenberg downloads](./docs/features/books.md) | `OK` |
| | Music big cover page (tap the cover in the player) with **liquid glass**: blurred, saturated cover as background; clear glass cards and buttons with edge refraction and a two-sided specular rim; glossy play button. Rendered once into a cache, so no extra cost per frame — [details](./docs/features/media.md) | `OK` |
| | Music app extras: square sleeve with a spinning record, bars measured from the real audio (32-band spectrum), synced lyrics (**LIRIK** pill; `.lrc` file or online) and a playlist for online songs (saved in NVS, up to 30) | `OK` |
| | Optional speaker output (MAX98357A): Music *Output: SPK*, call audio without earbuds, MP3 from internal flash when there is no SD card — [details](./docs/features/media.md) | `BETA` |
| | [Online music (Jamendo, Audius)](./docs/features/media.md#online-music-jamendo): search or browse by tag, then play through the TWS earbuds (*Output: BT*) or the speaker (*Output: SPK*) | `OK` (*Output: BT*) / `BETA` (*Output: SPK*) |
| **Apps** | Weather (current, hourly strip, 5-day forecast, choose a city), Satellites (low-orbit tracking, SGP4 computed on the device from CelesTrak TLEs), Earthquakes / *Gempa* (latest, M 5+ and felt events from BMKG, through the `gempa` Supabase function) | `OK` |
| | Flights (aircraft radar around the weather city, airplanes.live) | `BETA` |
| | **Browser**: a text web browser. Type an address or keywords (searched on DuckDuckGo Lite); pages become plain text with numbered links and a history of 8; no images, CSS or JavaScript — [details](./docs/features/browser.md) | `BETA` |
| | **Minecraft** (Home, *Game* category): a voxel game. On Accretion v3 the Luckfox renders it (v3 core: 128x48x128 world with biomes, caves, ores, flowing water, mobs, health, crafting, tools, furnace, bed, hunger, ten world slots, a menu you can tap); the other boards run a smaller local version (64x32x64, ten world slots) on the ESP32-S3 | `BETA` |
| | **Minecraft cloud save** (`MC_SYNC_V1`): worlds are uploaded to Supabase by themselves, about 30 s after boot and 20 s after leaving the game. The local file always wins; a world is downloaded only when its file is missing. The server keeps one previous version. Needs `supabase/mc_saves.sql` | `BETA` (not yet confirmed on a device) |
| | **Screen recording and screenshots** (Accretion v3): **REC** and **FOTO** buttons in DOOM, GBA, NES and Minecraft. Videos are saved as `videos/<app>_NNNN.mp4` (H.264 from the Luckfox hardware encoder, with a software fallback), screenshots as PNG in `Screenshots/` | `BETA` |
| | *Settings > Performance > Light visual effects*: turns off wallpaper blur, soft shadows and frosted glass (off by default) | `BETA` |
| | Gallery: delete a whole album (asks first); photos that do not fill the screen get a blurred copy of themselves instead of black bars | `BETA` |
| | *Atur Home*: reorder and hide Home icons, and set the Home widget. *Factory reset* (*Settings > About*): erases settings, saved Wi-Fi and keys, but keeps photos, music and books | `BETA` |
| | Maps (*Peta*): offline tiles from `/maps/<z>/<x>/<y>.565` (made with `tools/make_tiles.py`), missing tiles downloaded from OpenStreetMap, place search through Nominatim, zoom 3-18. On Accretion v3 one full map screen is rendered by the Luckfox (`mapsrender`); if that program is missing or fails, the app reads tiles one by one as before | `BETA` |
| | **Theme** app (the old Wallpaper app): *Wallpaper* tab (Picsum, Unsplash) and *Icons* tab with downloadable icon packs (Tabler, Lucide, Feather, Bootstrap, Heroicons, Phosphor Fill/Thin); *Icon style* in Settings (Color, Black, White) | `OK` |
| | More icon packs in the *Icons* tab: Phosphor Light and Regular, Ionicons, Material Design Icons, Remix Icon, Eva Icons and Iconoir (up to 24 packs; an icon whose name is not found falls back to the built-in Phosphor icon) | `BETA` |
| **Apps and tools** | **Wikipedia**: search in Indonesian or English, full articles, up to 8 images, saved on SD for offline reading. On Accretion v3 images are prepared by `wikiprep` on the Luckfox | `BETA` |
| | **3D Viewer**: STL / OBJ models. Rendered through the Luckfox on Accretion v3, on the ESP32-S3 itself on the other boards | `BETA` |
| | **PDF reader** (Accretion v3): pages are rendered and cached by the Luckfox (`mutool`); open a `.pdf` from File Explorer | `BETA` |
| | **Accretion Pet**: a desk companion on a separate ESP32 board with its own screen (`firmware/accretion_pet/`), controlled over the local network, with optional synced lyrics | `BETA` |
| | **Hindari Batu** and **Demo AGPU** (Accretion v3): a small game and a demo for the Luckfox graphics link | `EXP` |
| | **USB panel** (Accretion v3): when a computer is detected, choose Flashdisk, Touchpad and keyboard, Slides or Macros | `BETA` |
| | **Blur while scrolling** switch in Settings (off by default) and cached, flat cards while lists move | `BETA` |
| | Web upload *Automatic* mode: `.mp3`, `.nes` and `.wad` go to the internal flash, or to the SD card when it is full | `BETA` |
| **Voice and AI** | [Wake word "Hei Nyx" (DTW matcher on the phone), Gemini AI Chat, *Suara AI* (Gemini Live voice conversation), voice memo](./docs/features/voice-and-ai.md) | `OK` |
| | **Wake word overlay + Gemini Live** (`WW_LIVE_OVERLAY_V1`): the keyword opens a panel over whatever screen is open instead of the AI Chat app. A standing Gemini Live connection (renewed every 8 minutes) avoids the TLS handshake, and the function `phone_action` lets Gemini run phone actions (open app, timer, music, volume, brightness, Wi-Fi, ...) before its spoken answer ends. Without an API key or Wi-Fi the old AI Chat path is used. `-DWW_LIVE_OVERLAY=0` restores the old behaviour, `-DVA_LIVE_TOOLS=0` removes phone control | `BETA` (written, not yet compiled or run on a board) |
| | **Wake word on the Luckfox NPU** (Accretion v3): an openWakeWord model (mel spectrogram, embedding, trained head, one `nyxww.bin`) runs on the Luckfox with the embedding on the RV1103 NPU: about 4 ms per 80 ms step and about 5% of the Luckfox core (about 100% on the CPU alone). Falls back to the CPU, then to the DTW wake word — [details](#wake-word-on-the-npu-from-100-cpu-to-5) | `OK` |
| | *Suara AI* voice and model picker (30 Gemini voices, Live model) and AI Chat actions: play a song by name, write to Notepad, control Pomodoro, clear notifications; AI Chat history goes to FFat when there is no SD card | `OK` |
| **System** | [Battery (INA219), per-channel OTA with release notes, HWmonitor, crash log](./docs/features/system-tools.md) | `OK` |
| | [Settings Backup & Restore](./docs/features/system-tools.md#settings-backup-and-restore-ok) | `OK` (Cloud and SD Card) |
| | File Explorer on the phone screen switches between the SD card and the internal flash (FFat): browse, read text, delete, open JPG/PNG/BMP images | `OK` |
| | [Device registry](./docs/security.md) (anonymous id, optional public username, public dashboard) | `OK` |
| | [Nyx Score](./docs/features/system-tools.md#nyx-score-ok): a five-test benchmark in *About Phone* (integer CPU, float CPU, RAM, PSRAM, graphics); the last and best score are saved, and a finished run is sent anonymously to Supabase when the build has a registry URL | `OK` (benchmark) / `BETA` (upload) |
| | [Nyx Apps](./docs/features/native-apps.md): native ELF apps loaded from the SD card, or from internal flash when no SD card is inserted. Example apps are compiled by CI and downloadable from the web flasher, or installable on the phone itself through the **Nyx Store**. The loader and the `hello` example are confirmed on a device; the Store and the rest are not | `PARTIAL` (Store `BETA`) |
| | [Security hardening](./docs/security.md): Web File Manager login (salted PBKDF2 hash, escalating lockout, only active while File Explorer is open), encrypted Gemini/NASA API keys, random Remote Control WiFi password, optional signed OTA updates (ECDSA P-256) | `OK` |
| | [SysMem](./docs/sysmem.md): per-feature memory accounting, budgets, reserve floor and one reclaim path for the main firmware | `OK` |
| | [WiFi CSI](./docs/features/system-ui.md#wifi-csi-app-wcsi_v1-beta): five tabs (**Amp**, **Heat**, **Fase**, **Orang**, **Info**) show the CSI amplitude of 52 subcarriers, a waterfall, the cleaned phase, and motion / presence / breathing detection (router as transmitter, no camera; 15 s calibration saved per router); **Rek** records raw I/Q to the SD card | `BETA` |
| **Gallery and glass UI** | Photo editor with sliders, free crop, **Smart Crop** (one tap puts the crop box on the subject; the copy goes to the *Smart Crop* album), filter thumbnails and Undo/Redo (on Accretion v3 it needs the updated `wpprep` on the Luckfox); delete a whole album folder; blurred bars around photos that do not fill the screen | `BETA` |
| | Glass cards over the blurred wallpaper in Phone, Gallery, About Phone, Chat and Books (`-DRP_GLASS_APPS=0` turns it off) | `BETA` |
| | Delete a Chat message for yourself or for everyone | `BETA` |
| | **Photo labels from the Luckfox NPU** (Accretion v3): `wpprep -g` runs an INT8 MobileNetV2 (`gal_cls.rknn`) on the NPU and the Gallery viewer shows a label such as "Hewan: golden retriever 87%" (hidden below 30%) | `BETA` (tested on a PC with a stand-in NPU; the real RKNN calls are not tested on a device) |
| | Wallpaper palette and a ready-made strong blur for the Control Center, made by `wpprep` as a `.wpx` file next to each wallpaper cache | `BETA` |
| **Boards** | ES3C35P (Elecrow / LCDwiki / Hosyond 3.5″, ST77922 QSPI, `-DRP_BOARD_ES3C35P`) with ES8311 audio | `BETA` |
| | Ren Phone Lite for the M5Stack Cardputer ADV (separate sketch) | `BETA` |
| | 2.8″ ST7789 320x240 with XPT2046 touch (`-DRP_PANEL_ST7789=1`, OTA channel suffix `-st7789`), same pins and UI as the ILI9341 build | `BETA` |
| **Accretion v3** | Storage through the Luckfox; updating the Luckfox from the phone (launcher, updater, `splfsd` and the programs below) | `OK` |
| | DOOM on the Luckfox: above 35 fps (camera interpolated between game tics) with an FPS counter, sparse frames and smooth drag-to-look, quick save / quick load / autosave, WAD picker with each game's own title picture, red/blue swap (hold 1 s) | `OK` |
| | DOOM sound: 16-channel effects mixer on the Luckfox (11,025 Hz mono), sent as PCM over the SPI link to the speaker or the TWS earbuds; packets are batched and silent chunks are not sent, so the frame rate holds. No music | `OK` |
| | *Emulator* app: GBA (gpSP) and NES (QuickNES) running on the Luckfox, with battery saves, save states and 22,050 Hz sound | `OK` |
| | Video player on the Luckfox (MP4, M4V, MOV, MKV with H.264) with MP3 sound to the speaker or earbuds, a decoded-frame cache, a RAM ring buffer, adaptive speed, resume, 1:1 or enlarged view | `OK` |
| | Terminal (command catalog, free input behind a warning toggle), HWmonitor Luckfox tab, shared shutdown | `OK` |
| | `webview`: a Luckfox program that draws web pages (as text) on the phone screen over the same SPI video path as DOOM and Minecraft; the pages come from the ESP32-S3 | `BETA` (not tried on a device) |
| | *Luckfox Score* (six Luckfox tests in *About Phone*), boot loader animation, automatic freeing of space before an upload, storage warning, SPI link profiler and optional pipeline | `OK` |
| | Wallpaper, Gallery thumbnails, screen-sized copies and the double-tap zoom image prepared on the Luckfox (`wpprep`, uses the RGA when its self-test passes); wallpaper cache in FFat while the Luckfox boots. The photo editor itself stays `BETA` (see the Gallery row) | `OK` |
| **Newer features** | *Langit Malam* night sky (motion aiming, pinch zoom, *Kunci auto*) | `BETA` |
| | Music 7-band equalizer with presets, keyboard size setting, low-RAM / high-performance profile switch | `BETA` |
| **Games** | [Inferno, NES (GBA and NES *Emulator* on Accretion v3), DOOM with sound effects, Maze, classics, PPU demo](./docs/features/games.md) | `OK` |
| **Experimental** | [SPI overclock (`HW`), NyxPPU pixel engine (`EXP`)](./docs/features/experimental.md) | — |
| | [`yt_server/`](./yt_server/README.md): a small FastAPI + yt-dlp + ffmpeg server (made for the Render Free plan) that streams YouTube video as small JPEG frames plus mono PCM audio. It is the server side of a planned *Tube* app; the firmware has no Tube app yet | `EXP` |
| **Platform** | Custom core libraries (mbedTLS and WiFi/lwIP buffers in PSRAM, larger CPU cache, optional ELF loader, optional WiFi CSI for the WiFi CSI app), also as the ready-made profiles `hemat-ram` (most free internal RAM) and `high-performance`. Built **manually** once with *Build Arduino Libs*; every CI firmware build then installs them automatically when they exist — [details](#what-the-automatic-build-does-and-does-not-do) | `OK` |
| | [`PSRAM_BSS_V4`](./docs/psram-bss4.md): more zero-initialised static data moved from internal RAM to PSRAM (tier 1: about 10.5 KB by default, tier 2 with `--warm`: about 11.7 KB more) | `BETA` (not built on a device yet) |
| | `PSRAM_BSS_V5`: about 9 KB more of cold, zero-initialised static data (45 declarations in the sketch, 43 in the Doom core: status strings, app state, HUD and menu tables, chat buffer) moved from internal RAM to PSRAM. Hot data (render, DMA, ISR, audio, NES `ppu`/`cpu`/`apu`) stays in internal RAM | `BETA` (not tested on a device yet) |
| | `DOOM_LFX_ONLY_V1` ([details](./docs/doom-lfx-only.md)): on Accretion v3 the local Doom engine is no longer built (about 22 KB less static internal RAM by `ram_report`, plus flash); DOOM there runs only through the Luckfox. Other boards still build it (`-DRP_DOOM_LOCAL=1`) | `OK` (Accretion v3) |
| | `DOOM_AUDIO_V1`: sound effects for the local Doom engine on every variant except Accretion v3. `RenPhoneDoomPCM` writes the existing 8-channel mixer (`DoomSound.cpp`) to the speaker, or to the earbuds when *Output* in Music is Bluetooth. `-DRP_DOOM_AUDIO=0` makes DOOM silent again; `-DRP_DOOM_MUSIC=1` adds a chiptune music synth | `OK` (effects, tested by an outside tester) / `BETA` (music, never tested) |
| | Web flasher on GitHub Pages: stable and test firmware, SHA-256 checksums, and a **Nyx Apps** tab with the example apps | `OK` (firmware) / `PARTIAL` (Nyx Apps tab) |

## Architecture at a glance

The device is built from two microcontrollers connected over UART. The ESP32-S3 runs the UI, apps and networking. The ESP32-CAM acts as a **coprocessor** that handles Bluetooth audio (A2DP) and the camera.

```
┌────────────────────────────┐   UART 921,600 baud    ┌──────────────────────────┐
│ ESP32-S3  (main)           │  (raised to 2-5 Mbaud  │ ESP32-CAM  (coprocessor) │
│  · UI, apps, games         │   while Camera is open)│  · MP3 decode (libhelix) │
│  · WiFi, HTTP/TLS, SIP     │ ◀────── RPLink ──────▶ │  · A2DP to TWS earbuds   │
│  · SD card, display, touch │                        │  · OV2640 camera         │
│  · INMP441 mic, sensors    │                        │                          │
└────────────────────────────┘                        └────────────┬─────────────┘
                                                                   │ Bluetooth A2DP
                                                                   ▼
                                                           Earbuds / TWS
```

Key design consequences:

- **Audio goes to Bluetooth earbuds.** Music, video, calls, voice memos and the *Suara AI* answers go through the ESP32-CAM (the AI answer is one continuous stream, not separate pieces). An optional MAX98357A speaker module adds a second path: the HWmonitor "Test Speaker" tone, the Music app (*Output: SPK*) and phone calls when no earbuds are connected. Online music (Jamendo) follows the same output switch: with *Output: BT* a download task fills a PSRAM ring that the music task sends to the CAM, with *Output: SPK* the S3 decodes the stream itself. AVI video sound still needs Bluetooth, and the speaker path is `BETA` (see [Hardware](./docs/hardware.md)). DOOM sound effects (local engine and Doom on the Luckfox), the Luckfox emulators and the Luckfox video player use the same switch: the speaker, or the earbuds when *Output* in Music is Bluetooth.
- **The two firmwares must stay consistent.** `rplink.h` must be **identical** in `firmware/phone/` and `firmware/cam_bt_coprocessor/`.
- **Memory is the scarcest resource.** HWmonitor reports 223 KB of internal RAM, of which 118-126 KB is already in use about 30 seconds after boot, and the largest contiguous free block is only about 30 KB (measurements below); see [Architecture](./docs/architecture.md).
- **Fragmentation is handled by design, not by compaction.** Memory is judged by the *largest contiguous block*, not by total free bytes. Each Nyx App gets one PSRAM arena (allocated once, freed once, so apps cannot fragment system PSRAM); inside it a best-fit allocator merges neighbouring free blocks on `free()`. Before an HTTPS handshake a **TLS gate** waits for, and reclaims memory until, a contiguous internal-RAM block is available. Blocks are never moved (native apps use real pointers), so a long-running app can still fragment its own arena. See [SysMem](./docs/sysmem.md) and [Nyx Apps](./docs/features/native-apps.md).

**Measured memory use.** Read from the HWmonitor app about 30 seconds after boot, on one Accretion v2 (ST7796) unit, with WiFi off and with WiFi connected:

| | WiFi off | WiFi connected |
|---|---|---|
| Internal RAM in use | 118 of 223 KB (53%) | 126 of 223 KB (56%) |
| Largest contiguous free block | 30 KB (+ 32 KB reserve) | 30 KB (+ 32 KB reserve) |
| PSRAM in use | 1,867 of 8,017 KB (24%) | 1,933 of 8,017 KB (25%) |

Connecting to WiFi costs about 8 KB of internal RAM and 66 KB of PSRAM. HWmonitor does not count the 32 KB **reserve** (SysMem) as used: it is held back for HTTPS and released automatically when needed, so roughly 65-73 KB of internal RAM is free in addition to it. The figure that decides whether an HTTPS call works is the largest contiguous block, because one TLS handshake needs about 20-30 KB in one piece. Numbers differ between boards, builds and apps that are open, so treat them as a reference point, not a guarantee.

**High-performance library profile.** The same reading, taken 33 seconds after boot with the *high-performance* custom libraries and WiFi on (status bar icon shown): internal RAM 137 of 212 KB in use (64%), largest contiguous free block 31 KB (+ 32 KB reserve), PSRAM 2,082 of 7,948 KB (27%). It is not directly comparable with the table above: this profile reports 212 KB of total internal RAM instead of 223 KB, and about 11-19 KB more of it is in use. The `PSRAM_BSS_V4` patch is not applied to `firmware/phone/` yet, so this reading does not include it; the in-use figure should drop once it is applied and flashed.

**Low-RAM (`hemat-ram`) library profile.** Same screen, taken 31 seconds after boot with WiFi on (status bar icon shown), so it can be compared with the high-performance reading above: internal RAM 127 of 270 KB in use (47%), largest contiguous free block 63 KB (+ 32 KB reserve), PSRAM 2,055 of 7,948 KB (26%). Total internal RAM is 58 KB larger than with the high-performance profile (270 vs 212 KB) with 10 KB less in use (127 vs 137 KB), and the largest block is about twice as big (63 vs 31 KB), which is the figure that matters for HTTPS. Like the high-performance reading, this one does not include `PSRAM_BSS_V4`.

**Nyx Score by library profile.** The same Accretion v2 unit at 240 MHz with WiFi on, read from the Nyx Score card in *About Phone*. *High-performance*: total **1001** (CPU 1000, FPU 1000, RAM 1004, PSRAM 1002, GFX 1004), chip at 54 C. *Low-RAM* (`hemat-ram`): total **888** (CPU 988, FPU 987, RAM 992, PSRAM 661, GFX 815), chip at 47 C, the last of three runs. With the high-performance profile every test lands within 0.4% of the 1000 reference, so the reference values (`NSC_REF_*`) fit that profile. CPU, FPU and RAM differ by only about 1% between the two profiles; the gap is in PSRAM (34% lower) and graphics (19% lower). That matches how the profiles are built: `hemat-ram` keeps the IDF default cache (32 KB data, 16 KB instruction, no 64-byte PSRAM cache line) and moves WiFi/lwIP buffers and small allocations to PSRAM, while `high-performance` uses a 64 KB data cache, a 32 KB instruction cache and the 64-byte cache line. One reading per profile, so treat it as a single measurement, not an average.

**Build size, Accretion v3 (CI compile log).** `accretion3` high-performance variant, `app3M_fat9M_16MB` partition scheme: sketch 3,233,771 bytes (88%) of 3,670,016 bytes of program storage; global variables 92,372 bytes (28%) of 327,680 bytes of dynamic memory, leaving 235,308 bytes for local variables. These are compile-time figures from the Arduino build, not the runtime HWmonitor reading above, and they are not comparable with other variants.

**Accretion v3 reading (HWmonitor, ESP32 tab, photo from the maintainer's device).** Taken 1 minute 1 second after boot at 240 MHz with WiFi, Bluetooth and the SD icon on: internal RAM 154 of 245 KB in use (62%), largest contiguous free block 45 KB (+ 32 KB reserve), PSRAM 2,144 of 7,939 KB (28%), chip at 63.8 C, battery 57%. One reading on one unit, not a controlled before/after of `DOOM_LFX_ONLY_V1` or `PSRAM_BSS_V5`: total internal RAM (245 KB) differs from the readings above because it is another variant and profile, so compare the free amount (about 91 KB) and the largest block, not the in-use figure.

## Hardware

| Part | Specification |
|---|---|
| Brain | ESP32-S3, 16 MB flash, 8 MB OPI PSRAM |
| Display | ILI9341 320×240 (SPI), the 3.5″ ST7796 480×320 variant with FT6236 capacitive touch (also used by Accretion v3), or the Aether Board (ST7796 480×320 with FT6336U touch) |
| Touch | XPT2046 (ILI9341), FT6236 (ST7796, Accretion v3) or FT6336U (Aether Board) |
| Storage | microSD (SDIO 1-bit; on the Aether Board over SPI, sharing the display bus; on Accretion v3 storage is served by the Luckfox over SPI); internal FFat (about 9 MB) as fallback for wallpaper, DOOM WADs, crash log and Nyx Apps |
| Sensors | Motion: MPU6050 (default) or LSM6DS3 (default on Aether Board), selectable in Developer options (tilt, shake, auto-rotation); INA219 (voltage, current, power) |
| Microphone | INMP441 (I2S) |
| Audio output | **Bluetooth (A2DP)** via the ESP32-CAM coprocessor (default). Optional: a MAX98357A I2S amplifier and speaker for Music, calls and the speaker test |
| Camera | OV2640 on an ESP32-CAM module (OV3660, OV5640 and GC2145 auto-detected; GC2145 modules such as the RHYX M21-45 are limited to 800×600) |
| Extras | Vibration motor, Neopixel |
| Partition scheme | `app3M_fat9M_16MB` |

The ILI9341 build is named **Accretion v1** and the 3.5″ ST7796 build **Accretion v2**. **Accretion v3** is v2 plus a Luckfox Pico Mini B as a second coprocessor (SPI link, `-DRP_BOARD_ACCRETION_V3`); the Aether Board keeps its own name. The **ES3C35P** (ST77922 QSPI 320×480, ES8311 audio) is a further board profile, not yet tested on a device. *About Phone* shows the board it is running on. Pin maps, assembly notes and the ST7796 and Aether Board variants are in [docs/hardware.md](./docs/hardware.md).

## Accretion v3 (Luckfox) at a glance

Accretion v3 adds a **Luckfox Pico Mini B** (RV1103, one Cortex-A7 core) next to the ESP32-S3 on a 40 MHz SPI link. The Luckfox is the SPI master: it serves the microSD card as the phone's storage and runs the heavy programs. The ESP32-S3 draws the frames it receives, plays the audio and sends touch input back. Wiring is in [Hardware](./docs/hardware.md#accretion-v3-variant).

| Luckfox program | What it does | Source |
|---|---|---|
| `splfsd` + `updater.sh` | File server for the phone (storage, Terminal, system info for HWmonitor, benchmark for *Luckfox Score*, shutdown), the **wake word** (`nyxww.c`, with its embedding on the NPU) and the launcher that stops it while another program owns the link; at boot the updater also installs the NPU wake word model | `firmware/spi_link/luckfox/` |
| `nyxww_bench` | Wake word benchmark and NPU self-test (not on the updater's list: copy it by hand) | `firmware/spi_link/luckfox/` |
| `doom` | DOOM (doomgeneric core) with sound effects, quick save and sparse frames | `firmware/spi_link/accretion_doom/luckfox/` |
| `emugba`, `emunes` | GBA (gpSP) and NES (QuickNES) emulators | `firmware/spi_link/emu/` |
| `mc` | Minecraft (software-rendered voxel world, `mc3_core.h`) | `firmware/spi_link/accretion_mc/` |
| `webview` | Text web pages drawn on the Luckfox | `firmware/spi_link/webview/` |
| `vid` + `ffmpeg` | Video player: H.264 decoded on the Luckfox, MP3 sound | `firmware/spi_link/vid/` |
| `wpprep` | Prepares the wallpaper, Gallery thumbnails and screen-sized copies (RGA when its self-test passes, CPU otherwise); with `-g` it also labels photos on the NPU (`firmware/spi_link/galai/`) | `firmware/spi_link/wpprep/` |
| `mapsrender` | Renders one full map screen from tiles (Maps app) | `firmware/spi_link/mapsrender/` |
| `rga_test` | RGA resize self-test, result in `rga_test.txt` | `firmware/spi_link/rga_test/` |

**Install and update.** No PC or ADB is needed. The *Release Luckfox* workflow builds the programs and uploads them with `info.txt` to the `luckfox-latest` pre-release; **Update > Luckfox** on the phone downloads and installs them (and shows the item number and total). Run the workflow after any change under `firmware/spi_link/` that the Luckfox needs, then press *Update Luckfox*. The updater writes marker files in `/.update/` (`play.ok` for DOOM, `emu.ok` for the emulators, `mp4.ok` for video) and each app checks its marker, so an app whose program is missing shows a message instead of failing. If the SD card is nearly full, the phone first removes the old copy of the program it is about to upload (never `splfsd`, its config or the updater).

**Where files go.** The folder the phone shows as the SD card is `/userdata/accretion` on the Luckfox:

| What | Where |
|---|---|
| DOOM WADs (`doom2`, `doom1`, `doom`, `freedoom2`, `freedoom1`, `plutonia`, `tnt`) | the root of the SD folder; more than one WAD opens the picker |
| GBA and NES ROMs (`.gba`, `.nes`) | `roms/` (the root is also scanned) |
| Videos (`.mp4`, `.m4v`, `.mov`, `.mkv`, H.264) | `videos/`; names may only use letters, digits and `. _ - /` |
| DOOM saves | `.savegame/` (`doomsav4.dsg` quick save, `doomsav5.dsg` autosave) |
| Emulator saves | next to the ROM (`<rom>.sav` battery, `<rom>.state` save state) |
| Wallpaper caches made by `wpprep` | `.wpc/` (with a `.wpx` palette and blur file next to each) |
| Wake word model `nyxww.bin` and NPU model `nyxww_emb_h24c.rknn` | the root of the SD folder; at boot the updater installs the NPU model as `nyxww_emb.rknn` next to `nyxww.bin` (see [Wake word on the NPU](#wake-word-on-the-npu-from-100-cpu-to-5)) |
| Photo-label model `gal_cls.rknn` and `gal_cls_labels.txt`; the labels | `.bin/`; `.gal/labels.bin` |
| Minecraft worlds (v3) | `.savegame/mcworld3_N.dat` (N = 1 to 10) |
| Screen recordings and screenshots | `videos/`, `Screenshots/` |

**DOOM.** The Luckfox runs the game and sends 320x200 frames; the phone shows them in the middle of the screen and sends buttons. Only the 12-line blocks that changed are sent (*sparse frames*), and a finger drag becomes mouse movement for smooth looking. The game can render above 35 fps by interpolating the camera between tics, with an FPS counter on screen. **QS** and **QL** save and load quickly (slot 4); leaving the app autosaves (slot 5) and **QL** continues from the newest save. A WAD from another game is refused for quick load. On Accretion v3 the local Doom engine is not built at all (`RP_DOOM_LOCAL=0`), which frees about 22 KB of internal RAM; if the Luckfox is not ready, the app says so.

**Sound.** The `doom` program mixes up to 16 effect channels at 11,025 Hz mono, in step with the real clock, and sends PCM packets only when the phone has opened its audio output. The phone plays them through the speaker, or through the TWS earbuds when *Output* in Music is Bluetooth (the ESP32-CAM resamples to 44.1 kHz stereo; expect 150-250 ms of lag behind the picture). Every PCM packet is a full 4,096-byte SPI frame, so two settings keep the cost low: packets wait for at least `LFX_SND_MIN` samples (640, about 58 ms) and chunks that are all zero are skipped (`LFX_SND_GATE`). There is no music. The GBA and NES emulators send mono 22,050 Hz audio the same way, and the video player streams MP3 and lets the audio clock drive the video timing.

**Emulators and video.** Open the *Emulator* app, pick a ROM or a video. GBA and NES use the Luckfox's own cores; **QS** / **QL** make and load save states. The video player decodes each file once into a cache next to it (`<video>.r<rot>.f<fps>.vc`, about 54 MB per minute) and plays from that at up to 14 fps, resumes where you stopped and deletes the oldest caches when the card is nearly full. While the cache builds in the background, the loader comets turn on screen. A RAM ring evens out decode speed and the player slows down instead of stuttering when decoding is slower than the video. On 480x320 screens a button switches between the 1:1 and the enlarged view.

**Build flags** (phone firmware unless noted):

| Flag | Default | Effect |
|---|---|---|
| `RP_DOOM_LOCAL` | 1 (0 on Accretion v3) | Build the local ESP32 Doom engine |
| `RP_DOOM_AUDIO` | 1 | Sound effects for the local engine; 0 = silent |
| `RP_DOOM_MUSIC` | 0 | Chiptune music synth for the local engine (untested) |
| `DOOM_TWS`, `DOOM_TWS_PREFILL`, `DOOM_TWS_BACKLOG_HI` / `_LO` | 1, 16384 bytes, 300 / 150 ms | Doom sound to the earbuds, and how much may queue in the ESP32-CAM before new audio is dropped |
| `LFX_SND_MIN`, `LFX_SND_GATE` (Luckfox `doom` Makefile) | 640 samples, 1 | Samples per sound packet; skip silent chunks (set `LFX_SND_GATE=0` if the earbuds crackle) |
| `DOOM_UNCAPPED_V1` (Luckfox `doom` Makefile) | 1 | Render above 35 fps; 0 = capped |
| `DOOM_LFX_FPS_HUD`, `DOOM_LFX_PROF` | 1, 1 | FPS counter, and the cyan link-timing lines under it |
| `RP_LFX_HALT_MS`, `BOOT_LFX_WAIT_MS` | 5000, 20000 | How long shutdown waits for the Luckfox, and how long boot waits for it |
| `RP_LOCK_PREWARM` | 1 | Warm the landscape Home pager while the screen is locked |

The link carries about 545 packets per second, so every extra packet costs frame rate; the profiler lines (`gap`, `wait`, `dma`, `drw`, `unp`) show where the time goes, and an empty file `.update/pipe` in the Luckfox data folder switches on the optional pipeline. Details per program are in the READMEs under `firmware/spi_link/` and in the [Accretion v3 changelog](./CHANGELOG-accretion-v3.md).

## Accretion v3 PCB (rev B)

A custom board for Accretion v3, the same size as the 3.5″ display module (55.5 × 98 mm, 4 layers).

> **Status: not yet manufactured or tested.** It passes the generator's own clearance and connectivity check only. The KiCad file has not been opened in KiCad, the JLCPCB BOM has all LCSC part numbers (check stock when ordering), the side switches are not chosen yet, and the firmware patch has not been compiled.

<img src="./hardware/accretion-v3-pcb/dokumen/preview.png" alt="Accretion v3 PCB rev B, front and back" width="640">

| Part | On the board |
|---|---|
| MCU | ESP32-S3-WROOM-1-N16R8; USB-C wired to its native USB (data and charging) |
| Power | BQ25892 charger (USB input up to about 3 A, charge current 2 A), XR2981 5 V boost (2-3 A expected, not measured), 3V3 LDO, INA219 with a 10 mΩ shunt |
| Luckfox | Pico Mini B on pin headers (back side), with a transistor power switch driven by the ESP32-S3 |
| Camera | ESP32-CAM on pin headers (back side); flashed through its own pads, not through USB-C |
| Audio and sensors | MAX98357A amplifier, LSM6DS3TR-C IMU; the INMP441 microphone is still a module on a header |
| Buttons | VOL+ and VOL- on the upper right side, POWER in the middle |

The board needs its own firmware changes (power button on GPIO1, volume on GPIO43/44, Luckfox power on GPIO3). Apply them only for a phone built on this PCB:

```bash
python3 hardware/accretion-v3-pcb/firmware/apply_v3_pcb.py
```

Gerber, BOM, placement file, a 1:1 print sheet, the pin tables and ordering notes are in [hardware/accretion-v3-pcb](./hardware/accretion-v3-pcb/README.md) (in Indonesian).

## Custom Luckfox kernel

The **Build Luckfox kernel** workflow (`build-luckfox-kernel.yml`) builds `boot.img` for the Luckfox Pico Mini B (SPI NAND) from a pinned Luckfox SDK commit, with these changes on top:

- fix for a hang when USB is unplugged and plugged in again, and an automatic reboot after a soft lockup (`apply_kernel_usb_hang.py`);
- `/dev/spidev0.0` available from boot and unused drivers removed (`apply_kernel_tahap2.py`);
- zram support, `-O2`, a 32 KB `spidev` buffer, 1200 MHz by default and LED control (`apply_kernel_tahap3.py`).

The ESP32-S3 does **not** run Linux; NyxOS runs on FreeRTOS. Keep a copy of your old `boot.img` before flashing a new one.

## Wake word on the NPU: from 100% CPU to 5%

On Accretion v3 the *Hei Nyx* wake word can run on the Luckfox as an [openWakeWord](https://github.com/dscripka/openWakeWord) model instead of the phone-side DTW matcher. The first version ran every step on the Luckfox's single Cortex-A7 core and used all of it. The final version moves the heavy part to the RV1103's NPU and uses about 5% of that core. This section records how it works, what failed on the way (most of the time went there), and how to train and install your own wake word, in the hope that it saves someone else a few days. Everything below was measured on **one** Accretion v3 unit (RV1103, RKNN toolkit 2.5.0, runtime API 2.5.0, NPU driver 0.8.2).

### Result

| | CPU only (first version) | NPU (final) |
|---|---|---|
| Whole step (mel + embedding + head) per 80 ms block | 72 ms in `nyxww_bench` (about 90% of the core); up to 112 ms seen once in the running daemon, over the 80 ms budget | **4.0 ms** on average, 7.0 ms worst (`nyxww_bench`, 5 s run) |
| Embedding model | 70 ms | **2.5 ms** (the NPU run itself takes 1.6 ms) |
| Share of the Luckfox core while the wake word is on | about 100% | **about 5%** |
| NPU self-test, cosine against the CPU result | n/a | 0.9940 average, 0.9900 worst (must be at least 0.90) |

The maintainer also reports that the wake word feels more responsive in daily use. There is no systematic detection test with real voices yet (see [Train your own wake word](#train-your-own-wake-word-colab)).

How the time went down, one change at a time (milliseconds per 80 ms step):

| Stage | Embedding | Whole step |
|---|---|---|
| CPU only | 70.1 | 72 |
| Hybrid "H24" on the NPU (layer 1 on the CPU, `Max` replaced; see below) | 9.9 | 12.0 |
| + fused layer 1 (convolution, quantisation and memory layout in one pass) | 7.2 | 9.3 |
| + incremental layer 1 (8 of 74 rows per step) | 2.5 | 4.6 |
| + sparse mel filterbank | 2.5 | 4.0 |

### How it works

- The phone sends the microphone to the Luckfox in 80 ms blocks (`FS_WWFEED`, 2,560 bytes). The Luckfox answers at once with the score of the *previous* block, so neither the SPI link nor the UI ever waits for the model. The phone fires when the score stays above the *Sensitivity* limit for two blocks.
- `nyxww.c` (plain C, in its own thread inside `splfsd`) computes the mel spectrogram on the CPU, runs the embedding model, then a small trained head on the CPU (1536 inputs, 128 units, LayerNorm, ReLU, 1 output, sigmoid). All of it comes from one `nyxww.bin`, made by `tools/nyxww/export_ww.py`.
- The embedding model is split ("**H24**"). Its first layer (1 to 24 channels, 3x3 convolution, LeakyReLU, lower clip at -0.4) runs on the CPU with the weights compiled into `nyxww.c`. The rest of the model runs on the NPU as `nyxww_emb_h24c.rknn`, which takes a 24-channel INT8 input (`[1,24,74,32]`) in zero-copy memory and returns 96 INT8 values.
- Layer 1 is **incremental**: the mel window moves by 8 frames per step, so only 8 of its 74 output rows are new and the other 66 come from the previous step. The result is identical bit for bit to computing the whole window (checked on a PC with 80 windows, with and without `-ffast-math`), and the code recomputes everything whenever the cache does not match exactly.
- The mel filterbank only multiplies its non-zero weights (229 of 8,224 per frame; the result is identical).
- What the phone does when the score fires is a separate matter. The newest firmware opens an overlay panel and talks to Gemini Live instead of opening the AI Chat app (`WW_LIVE_OVERLAY_V1`, `BETA`: written but not yet compiled or run on a board; details in [Voice and AI](./docs/features/voice-and-ai.md)).
- At load time a **self-test** compares the NPU with the CPU on realistic mel input (cosine of at least 0.90 is required). If it fails, or the NPU fails while running, `nyxww.c` falls back to the CPU by itself; without `nyxww.bin` the phone uses the DTW wake word.

### Install

1. Run the workflow *Build model NPU wake word* (Actions, Run workflow). It converts openWakeWord's `embedding_model.onnx` to INT8 RKNN and writes `nyxww_emb_h24c.rknn` (plus variants and a simulator check) to the `luckfox-latest` pre-release and as an artifact.
2. Put `nyxww.bin` and `nyxww_emb_h24c.rknn` in the Luckfox data folder (the folder the phone shows as the SD card).
3. Press *Update > Luckfox* on the phone (new `splfsd` and `updater.sh`) and reboot the Luckfox. At boot the updater installs the NPU model as `nyxww_emb.rknn` next to `nyxww.bin`, only when `nyxww.bin` exists and the content differs (so the card is not rewritten at every boot). The previous model is kept once as `nyxww_emb_asli.rknn`.
4. Check `grep nyxww /tmp/splfsd.log`. A healthy start shows `model H24 dikenali`, `uji-diri NPU H24 vs CPU: cosine rata2 ...` and `mel FFT, embedding NPU`. If it shows the CPU path, the usual cause is that CI did not find the RKNN runtime: `splfsd` is built with NPU support only when `rknn_model_zoo` provides `rknn_api.h` and the uClibc build of `librknnmrt.a`, otherwise the release stays green with a warning and the wake word runs on the CPU.
5. `nyxww_bench` (built by the same workflow) prints the real cost per step: `./nyxww_bench <path>/nyxww.bin 5`. It is not on the updater's list, so copy it by hand.

### What failed, in order

The model passed the simulator on the first try. It then took many rounds to learn that the simulator was not telling the truth. Every row except 8 (a hypothesis that was never tested) was tried on the board; "not the cause" means the symptom did not change.

| # | Suspect or attempt | What we saw | Verdict |
|---|---|---|---|
| 1 | First conversion (INT8, `rknn-toolkit2` 2.5.0, `rv1103`) | Simulator cosine against FP32: 0.99 (worst 0.979). Board self-test: **0.74** (needs 0.90), so the code fell back to the CPU | The board and the simulator disagree |
| 2 | Input memory layout (NHWC, NCHW, transposes, strides, the NC1HWC2 layout reported by the *native* attribute queries; 20 to 25 combinations, with output strides) | All about 0.74, or 0.0000 for the hybrid model. The "best" layout was picked by noise | Not the cause |
| 3 | Cache coherence (non-cacheable buffers, `rknn_mem_sync` both ways, `rknn_set_io_mem` before every run) | No change | Not the cause |
| 4 | The general API (`rknn_inputs_set`) | `context config invalid` | Normal: the RV1103 mini runtime only supports zero-copy memory |
| 5 | Quantisation (`optimization_level=0`, `mmse`, symmetric ranges and combinations) | All worse: all 96 output bytes equal the zero point | Dead end |
| 6 | Remove the two `Reshape` nodes at both ends of the model (proved identical in onnxruntime) | Clean layouts, **still constant output** | Not the cause |
| 7 | Driver or runtime version mismatch (runtime 2.5.0 linked in, driver 0.8.2, `librknnmrt.so` 1.4.1 in the firmware) | No warning at the highest log level | Neither proven nor excluded |
| 8 | Input scaling: the NPU might read each byte as uint8 with scale 1, because the conversion set no `mean_values` / `std_values` | A sweep of constant inputs gave one identical output for every byte from 16 to 127 and for every negative byte; only values near 0 and 8 differed | The planned fix (set mean and std, quantise in the byte domain) was never implemented, and the final model is converted without it. A dead `Max` also gives a constant output for any input, so the sweep does not separate the two: not proven either way |
| 9 | Per-layer dumps (`RKNN_LOG_LEVEL=5`) | For two different inputs, layers 1 to 45 were **identical bit for bit**; the inside of every layer-1 channel was constant. Guess: a first-layer or fusion bug with a 1-channel input | Led to the H24 split, which still gave 0.0000. Note: the dump holds the *last* run (a constant probe), not the failing window |
| 10 | "`rknn_run` must be failing" | Return code 0, 1.35 to 1.5 ms run time, and a buffer pre-filled with `0x55` was fully overwritten. The NPU ran and wrote a constant. Our own fallback (`memset(0)` when a run fails) had made two different failures look the same | **Wrong guess** |
| 11 | **Bisect the graph on the board**: cut the model at 13 points, build each piece as its own RKNN model, feed constant and random inputs, check whether the output reacts | `Conv` alive, `LeakyRelu` alive, the first `Max` **dead**, everything after it dead | **Root cause found** |

**Root cause.** In openWakeWord's embedding model every LeakyReLU is followed by `Max(x, -0.4)` with a scalar constant of shape `[1,1,1,1]` (19 nodes). On this board, driver and runtime that operator outputs a constant, so the signal disappears at the first one. The RKNN simulator computes it correctly, so nothing in the toolchain warned about it.

**What replaced it.** `Clip(min=-0.4)` is identical in float and keeps the NPU alive (so do `Clip` with a large max, and `Relu(x - c) + c`). Removing `Max` altogether is not an option (simulator 0.77, board 0.54 to 0.82), nor are per-channel constants (dead again) or folding `Relu(x + 0.4)` into the next bias (float cosine 0.887, wrong at the zero-padded borders). Even with `Clip`, the whole one-channel model only reached 0.74 to 0.76 on the board; the limit was the quantisation of the first layer, not `Max`. Computing layer 1 on the CPU (H24) and keeping `Clip` in the NPU graph reached **0.99** on the board.

**Guesses of ours that turned out wrong:** that writes to non-cacheable NPU memory were the slow part (the cost was the CPU convolution and quantisation); that hand-optimising the layer-1 loop would help on the Cortex-A7 (9.3 to 9.9 ms, no gain, within noise; fusing everything into one pass helped, and then caching rows helped a lot); that a plausible layer-1 reading from the dumps explained everything (it was the `Max` after it).

### Lessons (RV1103 / RV1106 and RKNN in general)

- **The simulator is not the board.** A simulator cosine of 0.99 proved nothing. Always compare board output with a CPU reference on realistic input.
- **Cosine exactly 0.0000, or a cosine of 1.0000 between outputs for different inputs, means the output does not depend on the input.** Do not tune layouts before proving the output reacts to the input.
- **Bisect the graph on the board.** One CI cycle that builds every cut as its own `.rknn` and tests input dependence narrowed it to one operator. Element-wise ops with a broadcast constant (`Max`, `Min`, `Add`) deserve suspicion.
- **Probe with extreme constants and a ramp.** Constant inputs (-128, 0, 127) and a per-pixel ramp show at once whether the NPU reads the buffer; constants alone cannot reveal a wrong layout.
- **Fill the output buffer with a sentinel and time `rknn_run`.** That separates "did not write" from "wrote a constant" and "did not run" from "ran".
- **Do not hide errors behind a fallback** (our `memset(0)`): print the return code and raw bytes first.
- **Do not pick the layout with the highest cosine when all of them are bad.** The winner is noise.
- **Use the *native* attribute queries (`RKNN_QUERY_NATIVE_INPUT_ATTR`, `..._NATIVE_NHWC_OUTPUT_ATTR`) and zero-copy memory** on the RV1103 and RV1106; the plain queries report a different layout and element count.
- **Prove an optimisation is bit-exact offline before it goes near the board**, and keep the full computation as the fallback.
- **Measure before blaming memory.** The big costs were on the CPU side of the NPU, not in the NPU.

### Practical traps (not NPU related, but they cost days)

- The Luckfox runs **uClibc**, not glibc. Build with the Luckfox SDK toolchain (`arm-rockchip830-linux-uclibcgnueabihf`) and the uClibc build of librga (`LFX_UCLIBC_V1`); a glibc-built static binary is a mismatch.
- `/tmp` is RAM, so test binaries vanish on reboot (a loose power cable did this once). The SD card is FAT/exFAT, so files there cannot be made executable: copy them to `/` or `/tmp` first.
- The updater only installs the names on its list (`path_of` in `updater.sh`); `nyxww_bench` is not on it. Copy it with `adb push` or the Web File Manager. `adb` runs on the PC, not inside the Luckfox terminal.
- The on-phone terminal is quirky: every command starts in `/` (`cd` does not persist), a `VAR=1 cmd` prefix is dropped (use `env VAR=1 cmd`), commands longer than about 64 characters are cut, quotes are dropped, and `>file` only redirects stdout (use `>file 2>&1`). Put tests in a `.sh` script that prints a short summary, and run long ones in the background (`&`) and read the result file: a 15-model test hit the terminal time limit (exit code 124) and printed nothing. Files can be uploaded to the SD card with the Web File Manager.
- Check that you are testing the model you think you are: one run used a copy in `/tmp` that turned out to be another model (zero point -13 instead of -6). Compare size and quantisation parameters. A `grep -c NAME binary` cannot find a name that only exists in a comment.
- Per-layer dumps are written when the RKNN context is closed. A program that ends with `exit(0)` without `rknn_destroy` leaves an empty `dumps/` folder.
- `RKNN_LOG_LEVEL` 4 or 5 writes per-layer dumps into `dumps/` in the working directory. Create the folder first, or you get harmless `Unable to create file` errors.
- Keep the original model as `nyxww_emb_asli.rknn`, and make scripts that swap models restore it. New CI outputs must also be added to the upload step, or they never reach the release.
- Keep the board powered during long sessions (the battery reached 12% in the middle of one).

### Open questions

- Is the `Max` problem in the RKNN compiler or in NPU driver 0.8.2? It was never separated, and it is not known whether other toolkit or driver versions have it. Why the `[1,1,1,1]` constant matters (broadcast, constant quantisation or the operator itself) is also unknown.
- Detection quality with real voices, accents and noise has not been measured.

### Train your own wake word (Colab)

Two Colab notebooks sit in `tools/nyxww/`. Both train an openWakeWord head on a GPU: they install the dependencies (with fixes for Python 3.12 and torchaudio 2.x), generate synthetic clips with Piper TTS voices, mix in room impulse responses and background audio, use a 1.7 GB slice of ACAV100M features as negatives and a 173 MB slice for false-positive validation, train with a hand-written loop modelled on openWakeWord's `auto_train`, and export an ONNX file. Their introduction matches the community repository `alfiedennen/openwakeword-colab-2026`; check that project's license before redistributing them.

| | [`train_wakeword.ipynb`](./tools/nyxww/train_wakeword.ipynb) | [`train_wakeword_v2.ipynb`](./tools/nyxww/train_wakeword_v2.ipynb) |
|---|---|---|
| Status | **Trained the model in use** | Written, **not run yet**: the outputs saved in the file are the same as in the first notebook's run |
| Positive phrases | `hey nyx`, `hei nix`, `hey nix`, `nyx`, `nix`, `hey`, `hei` | `hey nyx`, `hei nyx`, `hai nyx`, `hey nix`, `hei nix`, `hai nix`, `hey niks`, `hei niks`: no single words |
| Extra negatives | none | other assistants (`hey siri`, `okay google`, `hey google`, `hey alexa`) and look-alikes (`hei nih`, `hai nih`, `hey mike`, `hey nina`, `hei nia`, `hey nyla`, `hai nak`, `hei nanti`) |
| Data size and time | 5,000 TTS clips, 20,000 steps | presets `fast` (5,000 clips, 20,000 steps, as before), `mantap` (10,000 clips, 2 augmented copies, 30,000 steps; the default) and `max` (20,000, 3 copies, 40,000 steps). Times in the notebook (about 1.5 h, 2.5 to 3 h, 5 h+ on an L4) are rough estimates, not measurements |
| Noise | FMA music, MIT room impulse responses | adds ESC-50 (2,000 real environmental clips; license CC BY-NC, fine for a personal project, check it before selling) with steady noises (rain, wind, engines, water) repeated three times, about 260 synthetic noise clips, and *babble* made from the negative TTS clips |
| Real recordings | no | optional: drop clips in `/content/real_pos` (you saying the wake word) and `/content/real_neg` (ambient, rain, TV, talking); each is reused `REAL_DUP` = 12 times with different random noise. The notebook suggests recording through the phone's own microphone, in many conditions and with several people; 50 to 100 positive clips already help |

Why the second notebook drops the single words: openWakeWord already cuts partial phrases (such as just "hey") out of the positive phrases to make adversarial *negatives*. If "hey" is also a positive, the labels contradict each other and the model is easy to trigger with an ordinary "hey". The second notebook also keeps "nick", "mix" and "six" out of the negatives on purpose: they differ from "nix" only in the last consonant, which hiss noise such as rain hides first, so they would hurt recall. This is the reasoning in the notebook's comments; it has not been tested on a device. The model architecture is the same in both, so the Luckfox side does not change.

Settings of the first notebook, which produced the model in use:

```python
TARGET_PHRASE = ['hey nyx', 'hei nix', 'hey nix', 'nyx', 'nix', 'hey', 'hei']
MODEL_NAME    = 'hey_nyx_luckfox'
# n_samples 5000 (+1000 validation), steps 20000, model_type 'dnn', layer_size 128, n_blocks 1,
# target_false_positives_per_hour 0.5, max_negative_weight 3000
```

Every phrase in the list triggers the same single output. The voices are English, so how a spelling is pronounced matters; that is why the lists hold several spellings of the same sound. The model is Flatten, Linear(1536, 128), LayerNorm, ReLU, Linear(128, 1), Sigmoid (about 791 KB as ONNX). The `nyxww.bin` in use when this was written is 3,188,076 bytes, SHA-256 `483ca4d8...51c9`; keep the notebook revision and the checksum of the file that works.

**What the first notebook measured** (its own validation on synthetic data): at threshold 0.5, recall on the synthetic positive test set is 0.278, with 0.65 false positives per hour on the ACAV100M validation slice. The phone fires at lower thresholds (*Sensitivity* 0.28 to 0.85) and needs two blocks in a row, which changes the trade-off, but the point stands: that model was trained **only on synthetic English voices**, and nobody has measured it on real, accented speech. That is exactly the gap the second notebook's real-recording import is meant to close.

Convert and install:

```bash
python3 tools/nyxww/export_ww.py melspectrogram.onnx embedding_model.onnx hey_nyx_luckfox.onnx nyxww.bin
```

`melspectrogram.onnx` and `embedding_model.onnx` are the openWakeWord `v0.5.1` files (the notebooks download them). What `nyxww.c` can read:

- The head must be Flatten, Gemm, LayerNorm, ReLU and Sigmoid layers, so `model_type` must be `dnn` (not `rnn`), and every Gemm layer has at most **256 outputs**.
- Export the ONNX with **opset 16 or lower and the classic exporter** (the notebooks use `opset_version=14, dynamo=False`). Newer exports write a `LayerNormalization` node, which `export_ww.py` does not read: it stops with `op head tak dikenal` instead of writing a wrong file.

Then follow [Install](#install). PC test of the whole chain: `NYXWW_BIN=nyxww.bin tests/nyxww/run.sh [file.wav]`.

## Quick start

### Option A — flash a prebuilt image

Every push triggers the **Build Firmware Binaries** workflow, which publishes a GitHub Release:

| Release asset | Purpose |
|---|---|
| `ren_phone_s3_merged.bin` | Complete ESP32-S3 image (bootloader, partitions, app) for a first flash. |
| `firmware.bin` | App-only image used by OTA updates. |
| `cam_merged.bin` | Complete ESP32-CAM image (from the **Build CAM BT Co-Processor** workflow). |
| `<id>.zip`, `<id>.elf`, `<id>.manifest.txt`, `nyxapps.json` | Example Nyx Apps, in the rolling pre-release `nyxapps` (from the **Build Nyx Apps (ELF)** workflow, `main`/`master` only). Each zip holds `apps/<id>/{app.elf,manifest.txt}`; the raw `.elf`/`.manifest.txt` files and the `nyxapps.json` index (with SHA-256) are what the on-phone **Nyx Store** downloads. |

The file names above are the ILI9341 build. The 3.5″ ST7796 build publishes `firmware-st7796.bin` and `ren_phone_s3_st7796_merged.bin` in `st7796-N` prereleases, the Aether Board build publishes `firmware-aether.bin` and `ren_phone_s3_aether_merged.bin` in `aether-N` prereleases, and the Accretion v3 build publishes `firmware-accretion3.bin` and `ren_phone_s3_accretion3_merged.bin` in `accretion3-N` prereleases, and the ES3C35P build (`BETA`) publishes `firmware-es3c35p.bin` and `ren_phone_s3_es3c35p_merged.bin` in `es3c35p-N` prereleases. Pick the one that matches your display: the phone refuses OTA firmware built for a different display (see [docs/hardware.md](./docs/hardware.md)).

Prebuilt images already contain the custom core libraries **if** they existed when the build ran (see [the CI section](#what-the-automatic-build-does-and-does-not-do)). The build log of that run (steps *Pasang* and *Verifikasi*) tells you which case you have.

Flash through the browser-based web flasher published on GitHub Pages (its **Nyx Apps** tab also lets you download the example apps), or with `esptool`:

```bash
esptool.py --chip esp32s3 --baud 921600 write_flash 0x0 ren_phone_s3_merged.bin
```

On first boot, follow the on-screen **touch calibration** (resistive ILI9341 builds only; the capacitive ST7796 and Aether builds have no calibration wizard).

### Option B — build from source

```bash
# Requirements: arduino-cli, esp32 board package 3.x (Espressif; CI pins 3.3.6), and the libraries
# LovyanGFX, JPEGDEC, PubSubClient, WebSockets, arduino-libhelix
arduino-cli compile --fqbn esp32:esp32:esp32s3 \
  --board-options "FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB" \
  <assembled-sketch-dir>
```

The 3.5″ ST7796 display, the Aether Board, Accretion v3 and the ES3C35P are selected with the `-DRP_DISPLAY_ST7796`, `-DRP_BOARD_AETHER`, `-DRP_BOARD_ACCRETION_V3` and `-DRP_BOARD_ES3C35P` compiler flags (all settings live in `firmware/phone/display_conf.h`); CI builds each variant in its own job.

A local build uses the **stock** core libraries unless you install the custom package yourself (see [docs/building.md](./docs/building.md#custom-core-libraries-mbedtls-in-psram)); without it, HTTPS has less free internal RAM and Nyx Apps report that the loader is missing.

The firmware is assembled from `firmware/phone/` and `third_party/` by the CI workflow. Step-by-step instructions (CI, manual build, the ESP32-CAM firmware, custom core libraries) are in [docs/building.md](./docs/building.md).

> To build in the cloud without a local toolchain, fork the repository, enable GitHub Actions and run **Build Firmware Binaries**. For OTA updates to download firmware without a login, the repository must be **public**.

### Option C — run the host tests (PC or Termux)

Most logic that does not need hardware is tested on a PC. For example, the Nyx Apps suite (memory arena, host API, example apps through `dlopen`, and a syntax check of the firmware glue):

```bash
cd tests/nyxapp && ./run.sh      # needs g++ and gcc
```

The scripts use `$TMPDIR` (falling back to `/tmp`), so they also run in **Termux**, which has no `/tmp`. All suites are listed in [tests/README.md](./tests/README.md).

### Option D — build a Nyx App

CI builds every folder in `examples/native/` for you. To build one yourself you need ESP-IDF (5.x) and the `idf_template` project:

```bash
cd examples/native/idf_template
export NYX_SDK=$PWD/../../../firmware/phone
cp ../hello/app.c main/app.c
idf.py set-target esp32s3 && idf.py elf          # -> build/nyxapp.app.elf
python3 ../../../tools/pack_app.py --id hello --elf build/nyxapp.app.elf \
        --manifest ../hello/manifest.txt --sd /media/SDCARD
```

Without an SD card, upload `manifest.txt` and `app.elf` through the phone's Web File Manager (*Flash internal (FFat)*, target folder `/apps/<id>`). The app only runs on firmware built with the ELF loader (custom core libraries with `elf_loader`); otherwise the Nyx Apps screen says the loader is missing. Details, limits and the trust model are in [docs/features/native-apps.md](./docs/features/native-apps.md).

## Repository layout

```text
.
├── .github/workflows/        CI: firmware, CAM, custom core libs, Nyx Apps (ELF), icon packs, SPI link, Luckfox release, Cardputer, web flasher, PC tests
├── docs/                     Documentation (architecture, hardware, features, ...)
├── hardware/                 PCB for Accretion v3 (Gerber, BOM, CPL, KiCad, generator); see hardware/README.md
├── examples/
│   └── native/               Example Nyx Apps (hello, bounce, memhog, notes, leaky, theme) and an ESP-IDF template
├── experimental/
│   └── nyxvm/                Early design of a sandboxed app VM (not wired into the build)
├── firmware/
│   ├── phone/                NyxOS sketch for the ESP32-S3 (phone.ino + one .ino per feature)
│   │   └── extras/           Sources the CI copies into the sketch's src/ folder
│   ├── cam_bt_coprocessor/   ESP32-CAM coprocessor sketch (Bluetooth audio + camera)
│   ├── spi_link/             Accretion v3 Luckfox side (file daemon `splfsd` with the wake word `nyxww`, updater, DOOM, Minecraft `mc`, GBA/NES emulators `emu`, video player `vid`, `webview`, `wpprep`, `mapsrender`, `galai` (photo-label NPU model), RGA test) and the standalone SPI link tests
│   ├── accretion_pet/        Sketch for the Accretion Pet desk companion
│   └── cardputer_adv/        Separate lite firmware for the M5Stack Cardputer ADV
├── supabase/                 SQL for the optional device registry (setup.sql, register page, dashboard), cloud backup (backup.sql), profile photos (avatar.sql), the creator badge list (creator.sql), Nyx Score uploads (nyx_scores.sql) the Chat/Chess broker login (broker_config.sql) and Minecraft cloud saves (mc_saves.sql, run after setup.sql), plus the `gempa` Edge Function (functions/gempa/index.ts, the BMKG proxy for the Earthquake app)
├── third_party/              Vendored third-party code (Nofrendo NES core, ESP-DOOM core)
├── yt_server/                Optional server for a planned Tube app (FastAPI + yt-dlp + ffmpeg, Dockerfile for Render); not part of the firmware build
├── tests/                    Host-side (PC) tests: accent, avatar, backup, browser, camera, ccreveal, chess, creator, devpins, dictionary, ebook, es8311, flight, galai, galedit, gempa, gutenberg, iconpack, langit, lfxscore, mapsrender, nyxapp, nyxww, sat, security, smartcrop, splink, sysmem, tcbpool, vtx_sparse, wallpaper, webview, wificsi, wppal, wpprep
├── tools/                    Generators and helpers (emoji, fonts, dictionaries, i18n, icons and icon packs, RAM report, Nyx App packaging)
│   ├── count_loc.sh          Count the lines of code exactly as the *Code size* table does
│   ├── nyxww/                Wake word tools: the two training notebooks (`train_wakeword.ipynb` is the one in use), `convert_emb_rknn.py` (embedding model to INT8 RKNN for the NPU), `export_ww.py` (mel + embedding + trained head to one `nyxww.bin`), `ref_stream.py` (reference stream)
│   ├── pack_app.py           Lay out one app as <sd>/apps/<id>/{app.elf,manifest.txt,data/}
│   ├── nyxapps_release.py    Zip built ELFs + build the nyxapps.json index for the web flasher
│   ├── ota_keygen.sh         Create the ECDSA key pair for signed OTA updates (see docs/security.md)
│   ├── ota_sign.sh           Sign an OTA info.txt (used by CI when the OTA_SIGNING_KEY secret is set)
│   ├── patches/              Idempotent patch scripts for the firmware, all already applied (`--check` reports "sudah terpasang"); the Nyx Apps and SysMem ones are still checked by CI, the rest are kept as history. The newer ones sit in subfolders by area (boot, lock-and-control-center, dynamic-island-and-pager, music, icons, ai-voice, build-and-libs, debug, ui-and-misc, diffs, newer = the former root-level apply_*.py scripts for Gallery, glass UI, clock styles, Luckfox, DOOM, video, sound and docs, plus the recent Minecraft, WebView, Luckfox loader and wake word ones); run any of them from the repository root
│   ├── ci/                   Helper scripts used by the CI workflows
│   └── legacy-patches/       Archived one-shot patch scripts, including elf_loader.patch (see its README)
├── CHANGELOG.md              Release notes; the *Unreleased* section (else the current version) is shown on the phone during an OTA update
├── CHANGELOG-accretion-v3.md Changes specific to Accretion v3
├── CONTRIBUTING.md
├── LICENSE                   AGPL-3.0
└── VERSION                   Project version (read by CI)
```

The folder name `firmware/phone/` matches `phone.ino` so the sketch can also be opened directly in the Arduino IDE. See [firmware/README.md](./firmware/README.md) for how the sketch files are organised.

> The repository and some old comments and variables are named `ren_phone`, which was the project's original name.

### Code size

Counted with `bash tools/count_loc.sh` (`wc -l`, so blank lines and comments are included):

| Part | Lines |
|---|---|
| Main firmware (`firmware/phone/`; third-party files and generated data tables excluded) | 113,309 |
| ESP32-CAM coprocessor (`firmware/cam_bt_coprocessor/`) | 1,720 |
| Luckfox programs and the SPI link (`firmware/spi_link/`, without the vendored DOOM core copy) | 17,181 |
| Cardputer ADV lite firmware | 1,610 |
| Host tests (`tests/`) | 9,869 |
| Tools (`tools/`, without patch scripts) | 3,889 |
| Patch scripts (`tools/patches/`, `tools/legacy-patches/`, `apply_*.py` in the root) | 57,579 |
| CI workflows (`.github/`) | 3,044 |
| Supabase, `yt_server/`, examples, experimental | 4,357 |
| **Total hand-written code** | **212,558** (154,979 without the patch scripts) |
| Not counted: third-party code (`third_party/` and the vendored DOOM core copy in the Luckfox sources) | 164,496 |

Documentation and data files are not code and are not counted; neither is the Colab notebook (JSON that also stores its outputs).

## Continuous integration

| Workflow | What it does |
|---|---|
| **Build Firmware Binaries** (`build-firmware.yml`) | Every push: compiles the S3 firmware (ILI9341, ST7796, Aether Board, Accretion v3 and ES3C35P variants), publishes a Release and the OTA channel, then calls the web flasher. |
| **Build CAM BT Co-Processor** (`build-cam-coprocessor.yml`) | Compiles the ESP32-CAM coprocessor firmware. |
| **Build Arduino Libs** (`build-arduino-libs.yml`) | Manual: builds the custom core libraries (mbedTLS in PSRAM, cache sizes, WiFi/lwIP in PSRAM, optional `elf_loader` 2.0.0, optional WiFi CSI with the `wifi_csi` input; or a ready-made `profile`: `hemat-ram`, `high-performance` or `both`). Re-run only when the core version or the options change. |
| **Build Nyx Apps (ELF)** (`build-nyxapps.yml`) | Compiles each `examples/native/<id>/` with ESP-IDF to an ELF, checks it (magic, Xtensa, ≤ 1 MB), and on `main`/`master` publishes zips to the `nyxapps` pre-release and refreshes the web flasher. Pushes and pull requests only prove the apps still compile. |
| **Build Icon Packs** (`build-iconpacks.yml`) | When `tools/gen_iconpacks.py`, `tools/gen_icons.py`, `iconpack_core.h` or `tests/iconpack/**` changes: generates the `.icp` icon packs (Tabler, Lucide, Feather, Bootstrap, Heroicons, Phosphor, SVG from npm through jsDelivr), runs the PC tests, and on `main`/`master` (or a manual run) publishes them to the `iconpacks` pre-release that the *Icons* tab of the Theme app reads. |
| **Build SPI Link** (`build-spi-link.yml`) | When `firmware/spi_link/**` or `tests/splink/**` changes: checks that both copies of `splink.h` are identical, runs the PC framing tests with ASan + UBSan, compiles the Luckfox master test and the ESP32-S3 slave sketch. |
| **Web Flasher (GitHub Pages)** (`flasher-pages.yml`) | Builds the flasher page: stable vs. test firmware, `.bin` downloads, SHA-256, and the Nyx Apps tab. |
| **Release Luckfox** (`release-luckfox.yml`) | On `main`, when the Luckfox sources change (or manually): runs the PC tests, then builds `splfsd` (with the wake word on the NPU when the RKNN runtime is found, otherwise CPU only), `nyxww_bench`, DOOM, Minecraft (`mc`), `webview`, the GBA/NES emulators (`emugba`, `emunes`), the video player (`vid` plus a small `ffmpeg`), `mapsrender`, the RGA test and `wpprep` (the optional programs may fail without blocking the release). Everything is linked statically with the Luckfox SDK uClibc toolchain, because the device runs uClibc, not glibc. The programs are uploaded with `info.txt` to the `luckfox-latest` pre-release that the phone updates from. |
| **Build model NPU wake word** (`build-nyxww-npu.yml`) | Manual (and when `tools/nyxww/convert_emb_rknn.py` changes): converts openWakeWord's `embedding_model.onnx` to INT8 RKNN for the RV1103 NPU, writes `nyxww_emb_h24c.rknn` (the model used on the device) plus variants and a simulator check, and uploads them to `luckfox-latest` and as an artifact. |
| **Build model NPU Galeri** (`build-npu-model.yml`) | Manual (and when its converter changes): converts the MobileNetV2 photo classifier to `gal_cls.rknn` for the photo labels. |
| **Build Cardputer ADV Test** (`build-cardputer-adv.yml`) | When `firmware/cardputer_adv/**` changes (or manually): compiles the lite firmware and publishes a `cardputer-N` pre-release. |
| **Build Luckfox kernel** (`build-luckfox-kernel.yml`) | Manual, or when the kernel patch scripts change: builds `boot.img`. |
| **Build Pet** (`build-pet.yml`) | Builds the Accretion Pet firmware. |
| **Build mutool** (`build-mutool.yml`) | Builds the PDF renderer used on the Luckfox. |
| **es8311-tests** (`es8311-tests.yml`) | Runs the PC tests of the ES8311 audio codec code when it changes. |
| **nyxapp-tests**, **sysmem-tests**, **security-tests** | Run the PC test suites when the related files change. `security-tests` also checks the OTA signing flow (key generation, signing, device-style verification). |

### What the automatic build does and does not do

The build that starts after every push (or pull request to `main`/`master`) is a **firmware** build. It *uses* the custom core libraries but does not *build* them, and it ignores the manual options.

| Question | Answer |
|---|---|
| Does a push build use the custom core libraries (PSRAM mbedTLS/WiFi, bigger cache, `elf_loader`)? | **Yes, if the package already exists.** It downloads `esp32s3-libs.tar.gz` from the `arduino-libs-custom` pre-release and installs it over the stock libraries. |
| Does a push build *create* those libraries? | **No.** Only the manual **Build Arduino Libs** workflow builds them. It is slow (hours); run it once per core version, or when you change one of its options. |
| What if the package is missing, built for another core version or without the expected options? | The build stays **green** and silently uses the stock libraries. Nyx Apps then reports that the loader is missing. Read the *Pasang* and *Verifikasi* steps in the log to be sure. |
| I re-ran Build Arduino Libs. Do existing firmware files change? | No. Start **Build Firmware Binaries** again (push or *Run workflow*) so a firmware is compiled against the new package. |
| Do the manual options (`use_custom_libs`, `loop_core`, `simd_pie`, `nyx_nn`, `push_diff`, `chess_opt`) apply to a push? | **No.** Only *Run workflow* offers them. A push always uses the defaults, and the release notes do not record which options a manual run used. |
| Are the example Nyx Apps compiled on every push? | No, only when something related changes (`examples/native/**`, `nyx_app.h`, the packaging tools or the workflow). |

Typical order for a firmware that can run Nyx Apps:

1. Run **Build Arduino Libs** once with `elf_loader` on (the default).
2. Push, or run **Build Firmware Binaries**.
3. In the log, check that *Verifikasi library kustom terpasang* shows `elf_loader ADA di library kustom`.
4. Flash the new firmware, then copy or install an app.

More detail, including the install conditions and the log lines to look for, is in [docs/building.md](./docs/building.md#what-the-automatic-build-does-and-does-not-do).

## Documentation

| Topic | Document |
|---|---|
| System design: memory, tasks, rendering, the RPLink coprocessor protocol | [docs/architecture.md](./docs/architecture.md) |
| Components, pin mapping, assembly notes, ST7796 variant | [docs/hardware.md](./docs/hardware.md) |
| Install, build, CI, OTA channels, custom libraries | [docs/building.md](./docs/building.md) |
| Release notes shown on the phone during an update | [CHANGELOG.md](./CHANGELOG.md) |
| SD card layout and configuration files | [docs/configuration.md](./docs/configuration.md) |
| Feature guides | [docs/features/](./docs/features/) |
| UI language system (English / Indonesian) | [docs/localization.md](./docs/localization.md) |
| Security and privacy considerations | [docs/security.md](./docs/security.md) |
| SysMem: central memory manager for the main firmware (Indonesian) | [docs/sysmem.md](./docs/sysmem.md) |
| PSRAM_BSS_V4: which static RAM moved to PSRAM and what stays in internal RAM (Indonesian) | [docs/psram-bss4.md](./docs/psram-bss4.md) |
| DOOM_LFX_ONLY_V1: Doom engine not built on Accretion v3 (Indonesian) | [docs/doom-lfx-only.md](./docs/doom-lfx-only.md) |
| DOOM on the Luckfox: build, WAD folder, sparse frames, quick save (Indonesian) | [firmware/spi_link/accretion_doom/README.md](./firmware/spi_link/accretion_doom/README.md) |
| Video player on the Luckfox: install, options, cache, buffer (Indonesian) | [firmware/spi_link/vid/README.md](./firmware/spi_link/vid/README.md) |
| `wpprep`: wallpaper and Gallery preparation on the Luckfox | [firmware/spi_link/wpprep/README.md](./firmware/spi_link/wpprep/README.md) |
| Nyx Apps: manifest, API, building, storage, CI builds | [docs/features/native-apps.md](./docs/features/native-apps.md) |
| Third-party icons (Phosphor masks, icon packs) | [docs/third-party-icons.md](./docs/third-party-icons.md) |
| Known limitations | [docs/limitations.md](./docs/limitations.md) |
| Troubleshooting | [docs/troubleshooting.md](./docs/troubleshooting.md) |
| Wake word on the NPU: how it works, everything that failed, how to train and install | [README section](#wake-word-on-the-npu-from-100-cpu-to-5) |
| Host-side tests | [tests/README.md](./tests/README.md) |

## Known limitations

A short list; the full list is in [docs/limitations.md](./docs/limitations.md).

- Internal RAM is tight. `HTTP -1` errors usually indicate memory fragmentation rather than a network problem. Gemini, Trivia and the NASA apps now try even when the largest free block is below 12 KB and retry a failed connection up to 3 times, but they cannot work when almost no internal RAM is left.
- Audio goes through Bluetooth by default. Without the ESP32-CAM and earbuds, sound needs the optional MAX98357A speaker (Music, online music, calls, DOOM and the Luckfox emulators and videos; the speaker path of Music, online music and calls is `BETA`); AVI video sound stays silent without Bluetooth. Online music and AVI video share one PSRAM ring, so opening a video stops an online track. DOOM plays sound effects only, no music (the synth behind `-DRP_DOOM_MUSIC=1` is untested). Through earbuds sound arrives about 150-250 ms after the picture.
- On Accretion v3 DOOM runs only through the Luckfox (the local engine is not built, `DOOM_LFX_ONLY_V1`): if the Luckfox is off or its `doom` program or WAD is missing, the DOOM app shows a message instead of falling back to the ESP32.
- The Accretion v3 SPI link carries about 545 packets per second (4,096 bytes, about 1.83 ms each) shared by video frames, sound and input, and the Luckfox programs send 256-colour frames (320x200). DOOM, the emulators and the video player therefore trade frame rate against sound and picture detail; see [Accretion v3 at a glance](#accretion-v3-luckfox-at-a-glance).
- DOOM needs a contiguous block of about 6.25 MB of PSRAM for its full 6 MiB zone; with less it runs with a 5 or 4 MiB zone and big levels may fail. A WAD on FFat is streamed by a helper task and no longer has to fit in PSRAM (see [Games](./docs/features/games.md#doom-wad-files)).
- Hardware scroll and row-diff push exist only on ST7796-based builds (Accretion v2 and v3, Aether Board). Vertical scrolling in landscape cannot use hardware scroll, because the panel can only scroll along its long (480-pixel) axis; landscape Home uses swipeable pages instead. Hardware scroll also steps aside while someone views Remote Control, in game mode, while an overlay is open and, on portrait Home, when a wallpaper is set (see [System UI](./docs/features/system-ui.md#home-pages-and-hardware-scroll-st7796)).
- The Earthquake app cannot call BMKG directly: its server refuses the ESP32 TLS handshake (fatal alert `-0x7780`). Data goes through the `gempa` Supabase function, which you must deploy yourself on a fork (`supabase functions deploy gempa --no-verify-jwt`); without it the app shows the failure reason (TLS error, DNS, free internal block) instead of data.
- Real audio spectrum in Music with *Output: BT* needs a new ESP32-CAM firmware; with an old one the bars still follow the loudness but show no per-frequency detail.
- The NPU wake word needs `nyxww.bin` and the NPU model in the Luckfox data folder, and `splfsd` only has NPU support when CI found the RKNN runtime (otherwise it runs on the CPU, about 70 ms per step, which is close to the whole 80 ms budget). The model was trained on synthetic English voices only; its detection quality on real, accented speech has not been measured. See [Wake word on the NPU](#wake-word-on-the-npu-from-100-cpu-to-5).
- RKNN models with `Max(x, constant)` (as in openWakeWord's embedding model) return a constant on the RV1103 with NPU driver 0.8.2 and runtime 2.5.0, although the simulator is correct. Test every converted model on the board, not only in the simulator.
- Phone calls: partially tested; no ICE; TURN over UDP only; no PSTN numbers through free services.
- WiFi CSI reports only "motion" and "someone still is breathing" (no pose, no seeing through walls). Breathing needs the phone to be still, the person within about 1-3 m and a router that is not too far away.
- TLS certificates are not verified (see the security notice). The Web File Manager uses HTTP Basic authentication over plain HTTP, so use it only on networks you trust.
- Nyx Apps need the ELF loader, which is only in custom core libraries built with `elf_loader` enabled. The loader and the `hello` example run on a device; the Nyx Store, the storage choice and the other examples are not yet confirmed. App files on internal flash share the roughly 9 MB FFat partition. See [Nyx Apps](./docs/features/native-apps.md).
- There is no memory compaction: native apps use real pointers, so blocks are never moved. Fragmentation is limited (per-app arenas, block merging, the TLS gate), not removed.
- Most CI steps do not pin tool versions, so upstream updates can break a build without any change in this repository. The Nyx Apps build pins its ESP-IDF image and `elf_loader` (2.0.0); the custom libraries pin the core version (3.3.x).
- A green push build does not prove the custom libraries were used: if the package is missing or does not match the core version, the build falls back to the stock libraries without failing.

## Security notice

This project is a personal, experimental device. Before using it with sensitive data or networks, read [docs/security.md](./docs/security.md). In short:

- TLS certificates are **not verified** (`setInsecure()`); do not send sensitive information.
- SIP signalling and RTP audio are **not encrypted**.
- The Web File Manager requires a login (user `admin`, random password on first start). The password is stored only as a salted hash and shown masked in File Explorer. Wrong passwords lock the login (60 s, 5 min, 15 min, 1 h). The page answers only while File Explorer is open and for 10 minutes afterwards. Basic authentication over plain HTTP is **not encrypted**, so enable it only on trusted networks.
- Gemini and NASA API keys are stored **encrypted** (`enc1:...`) with a key bound to the device, so an SD card moved to another device cannot read them. This does not protect against someone who dumps the flash of the device itself.
- The Remote Control WiFi uses WPA2 with a random password (the old public default is replaced automatically).
- OTA updates can be verified with an ECDSA P-256 signature. This is **off by default**: it starts working once a public key is placed in `firmware/phone/ota_pubkey.h` (see [docs/security.md](./docs/security.md)).
- On the first WiFi connection the device registers itself once with an anonymous id (a hash of the chip MAC) and sends its firmware version, build, branch and display type. A public username is optional and shown on the dashboard only if you set one. Leave the username empty to stay off the public list; details are in [docs/security.md](./docs/security.md).
- When a Nyx Score benchmark run finishes, the result (anonymous device id, firmware version, library profile, CPU MHz and the scores) is sent to the same Supabase project. No IP address, Wi-Fi name or personal data is included. It is off when `RP_REG_URL` is empty or the build uses `-DNSC_CLOUD_OFF`.
- Minecraft worlds are uploaded **automatically** to the same Supabase project when Wi-Fi is connected. A row holds the anonymous device id and the compressed, **unencrypted** world. It is read through a token derived from a chip secret, but the database owner can see it. On a chip without an eFuse unique ID the secret lives in NVS, so erasing the flash loses access to the cloud copy. Nothing is uploaded when `RP_REG_URL` is empty.
- The Chat and Chess broker logins are served by a Supabase function that the public key in the firmware can call, so **anyone who reads the repository can obtain them**. Use broker users made only for this project, limited by ACL, never an admin account (see [docs/security.md](./docs/security.md)).

## Contributing

Test reports from real hardware are the most valuable contribution. See [CONTRIBUTING.md](./CONTRIBUTING.md) for what needs testing most, how to report a bug, and how to work on the code.

## Support the project

Accretion Phone is built and tested by one person on real hardware. If it is useful to you, a donation helps cover parts, prototype boards and test devices.

[![Support on Saweria](https://img.shields.io/badge/Support-Saweria-orange)](https://saweria.co/accretionlabs)

Donating is entirely optional: the firmware is, and will stay, free under AGPL-3.0. Starring the repository, sharing it and sending hardware test reports help just as much.

## License and acknowledgements

Licensed under [AGPL-3.0](./LICENSE). Third-party code follows its own license:

| Component | Notes |
|---|---|
| Nofrendo (`third_party/nofrendo_core/`) | NES emulator |
| ESP-DOOM / doomgeneric (`third_party/esp_doom_core/`) | DOOM port |
| Phosphor Icons (`firmware/phone/icons_data.h`) | MIT; other icon packs are downloaded at run time (see [docs/third-party-icons.md](./docs/third-party-icons.md)) |
| yt-dlp, FastAPI, ffmpeg (`yt_server/`) | Installed in the server image at build time |
| LovyanGFX, JPEGDEC, PubSubClient, WebSockets | Arduino libraries installed at build time |
| audio-tools, arduino-libhelix, ESP32-A2DP | Libraries for the ESP32-CAM coprocessor firmware |
| gpSP, QuickNES (libretro cores) | GBA and NES cores of the Luckfox emulators; fetched at pinned revisions by `firmware/spi_link/emu/Makefile` |
| openWakeWord (dscripka), Piper sample generator (rhasspy) | The mel and embedding feature models (`v0.5.1`) and the training method behind the *Hei Nyx* wake word, and the synthetic training voices. Check the license terms of these projects and of the models and datasets the notebook downloads before redistributing trained files |
| Rockchip RKNN (`rknn-toolkit2`, `rknn_model_zoo`, `librknnmrt`) | NPU conversion and runtime for the wake word and the photo labels; fetched by CI, not stored in the repository |
| FFmpeg, librga | Built (FFmpeg) or linked (Rockchip librga) by the *Release Luckfox* workflow for the video player, `wpprep` and the RGA test |
