# Games `OK`

| Game | Description |
|---|---|
| **Inferno** | A gothic-themed FPS *raycaster*: animated enemies (melee, ranged, fast), bosses, 3 weapon tiers, limited ammo with *pickups*, joystick control plus touch *look* or tilt. |
| **NES** | An emulator (Nofrendo core) on a separate task; `.nes` ROMs go in the SD card root. If the SD card cannot be read, the ROM list comes from the **FFat** root instead (upload over the web file manager, choose *Flash internal (FFat)*) and the picker shows `[FFat]`. The ROM is read into PSRAM before the emulator starts. |
| **Emulator** (Accretion v3) | Takes the place of *NES* on Accretion v3: GBA (gpSP) and NES (QuickNES) run on the Luckfox, and the same app plays videos. ROMs go in `roms/` of the Luckfox SD folder, videos in `videos/`. Battery saves in `<rom>.sav`, save states (**QS** / **QL**) in `<rom>.state`, 22,050 Hz mono sound to the speaker or the earbuds. See [Accretion v3 at a glance](../../README.md#accretion-v3-luckfox-at-a-glance). |
| **DOOM** | Based on doomgeneric. Sound effects play through the phone speaker, or the earbuds when *Output* in Music is Bluetooth (`RP_DOOM_AUDIO`, default on; no music unless built with `RP_DOOM_MUSIC=1`). On Accretion v3 the sound comes from Doom running on the Luckfox. The `doom1.wad` file is provided by the user. |
| **Maze** | A chase through a maze with touch and tilt controls. |
| **Chess** | Online chess between phones over MQTT, or vs. AI (5 levels, including an AI that imitates the owner's style and the experimental Nyx level): online `OK`, AI `BETA`. See [Chess](./chess.md). |
| **Classics** | Snake, Flappy, 2048, TicTacToe, Breakout. |
| **PPU Demo** | A demonstration of the NyxPPU engine `EXP`. See [Experimental](./experimental.md). |

Games can also be controlled from another device with the [web gamepad](./remote-control.md#web-gamepad).

## DOOM WAD files

The WAD is provided by the user and is searched for automatically in the root with the name order `doom2.wad`, `doom1.wad`, `doom.wad`, `freedoom2.wad`, `freedoom1.wad`, `plutonia.wad`, `tnt.wad`. **The SD card is checked first**; only if the SD cannot be read or contains no WAD does the firmware use **FFat** (uploaded over the web). A WAD on the SD card is read directly from the card.

A WAD from FFat is **streamed**, not loaded into PSRAM. The DOOM task keeps its stack in PSRAM, and access to internal flash (FFat) briefly disables the cache, so ESP-IDF would assert `esp_task_stack_is_sane_cache_disabled()` and restart the device. To avoid that, a small helper task named `wadio` (internal-RAM stack of 6 KB, plus a 4 KB read buffer) does every FFat read; the DOOM task only sends it a request and waits. Consequences:

- The WAD no longer has to fit in PSRAM, so PSRAM stays free for DOOM's zone memory. With the whole WAD preloaded, `doom1.wad` (about 4 MB) left only about 2 MB, which gave a 1 MiB zone and `Z_Malloc: failed on allocation` from E1M3 on. When streaming, the zone is 5 MiB or 6 MiB. The zone size is printed at start (`zone memory: ... 500000 allocated for zone` means 5 MiB). A 6 MiB zone needs a contiguous PSRAM block of about 6.25 MB; if the largest block is smaller, the engine picks 5 MiB or 4 MiB.
- If the helper task cannot be created (not enough internal RAM), the firmware falls back to loading the WAD into PSRAM as before. In that case the WAD must fit in PSRAM, and if loading fails the screen shows *WAD on FFat could not be loaded into PSRAM* instead of restarting.
- Reading from FFat is slower than from PSRAM, so levels may take slightly longer to load. Frame rate during play is the same.
- While the WAD comes from FFat, saving games and DOOM configuration are disabled (so flash is not written from a task with a PSRAM stack).

## DOOM sound

| Where DOOM runs | Sound |
|---|---|
| Accretion v3 (on the Luckfox) | Effects only. Mixed on the Luckfox and sent as PCM over the SPI link (11,025 Hz mono) to the speaker, or to the earbuds when *Output* in Music is Bluetooth. |
| Every other variant (local ESP32 engine) | Effects only (`DOOM_AUDIO_V1`). The 8-channel mixer in `DoomSound.cpp` writes through `RenPhoneDoomPCM` to the same output. If the speaker cannot be opened, DOOM keeps running silently. |

Music is not played. `-DRP_DOOM_AUDIO=0` makes the local engine silent again; `-DRP_DOOM_MUSIC=1` switches on a chiptune synth (`mus_synth.cpp`) that has never been tested and costs CPU and RAM. Through earbuds the sound lags the picture by roughly 150-250 ms; the speaker is much closer.

## DOOM on Accretion v3

The Luckfox runs the game. Controls on the phone: movement stick, drag to look, Fire, Use, OK, Pause/menu, Run, Map, **QS** (quick save), **QL** (quick load) and a small **R/B** pill (hold for 1 s) that swaps red and blue. Leaving the app autosaves; **QL** continues from the newest save. With more than one WAD in the Luckfox folder, a picker shows a card per WAD with the game's own title picture; tap a card, then *Mulai*. Quick load refuses a save made with another WAD.
