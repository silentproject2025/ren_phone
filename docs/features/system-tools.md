# System and device tools

- [Battery (INA219)](#battery-ina219-ok)
- [Developer options](#developer-options-ok)
- [OTA updates (per channel)](#ota-updates-per-channel)
- [Settings Backup and Restore](#settings-backup-and-restore-ok)
- [Crash log](#crash-log-ok)
- [HWmonitor](#hwmonitor)
- [WiFi Sensing](#wifi-sensing-ok)
- [Other utility apps](#other-utility-apps)

## Battery (INA219) `OK`

Power is read from the **INA219** sensor over I2C. The app has five tabs (Summary, Graph, Sensor, Battery, Per App) with these capabilities:

- real-time voltage, current and power, plus a 10-minute graph;
- battery percentage from a Li-ion voltage curve, internal-resistance compensation and *coulomb counting*;
- charge detection, mAh in and out, an estimate of remaining time or time to full, and a cycle count;
- full chip configuration (shunt, PGA, ADC resolution, *averaging*, operating mode), stored in NVS;
- a **Current direction** option to flip the sign of the current if the shunt wiring is reversed, and a "Charging" status that triggers the lock-screen animation;
- the **Per App** tab: the mAh drawn from the battery is recorded per app (the app currently on screen; *Home* and *Locked* are separate categories), sorted from the most power-hungry. Statistics are stored in NVS and reset automatically when the battery is full (or with the Reset button). This is an estimate: background use (for example music) is attributed to the app that is open.

**Wiring:** VCC 3.3 V, GND, SDA 15, SCL 7 (on the ST7796 build the sensors use SDA 5 / SCL 4; see [Hardware](../hardware.md#35-st7796-display-variant)). The shunt resistor is placed in series with the battery's positive wire. Defaults: 100 mΩ shunt, gain /8, 2300 mAh capacity, 150 mΩ internal resistance.

> The battery percentage is an **estimate** (there is no dedicated *fuel-gauge* chip). Fill in Capacity and internal R correctly on the Battery tab so the numbers make sense.

## Developer options `OK`

An Android-style **Developer options** page (inside Settings) for changing pins and reading the battery sensor, hidden until you unlock it.

- **Unlock:** open *About Phone* and tap anywhere in the **Software** section (the *Firmware version* row) 7 times (within 1.5 s each; a countdown toast appears from the 3rd tap). A *Developer options* row then appears in *Settings > System* (under *Backup & Restore*; it is searchable too) and the app opens. The app has no icon on Home. *Hide Developer options* at the bottom of the Pin tab removes the row again.
- **Pin tab:** every pin of the board is listed by group (display SPI, SD card, touch, sensor bus, analog sensors, outputs, microphone, speaker, ESP32-CAM UART). **[−] / [+]** step the GPIO number (hold to repeat; GPIOs that do not exist on the ESP32-S3 are skipped, optional pins can be set to `OFF` = −1), and tapping the number puts the board default back. Only pins used by your build are shown (for example the XPT2046 pins on ILI9341, the I2C touch pins on ST7796 / Aether, the SD CS pin only for SPI SD).
  - A red mark means the pin is invalid or used twice; amber marks mean a strapping pin (0, 3, 45, 46), a USB pin (19, 20) or, for an analog input, a pin outside ADC1. *Apply* stays disabled while a pin is marked red.
  - **Apply** stores the new pins as a *trial* and restarts. After the restart a banner asks for **Save permanently**; if you do not confirm (power cycle, crash, boot loop), the next boot drops the trial and the previous pins come back on their own. So a wrong display or touch pin cannot lock you out, but you do need to be able to cut the power once.
  - **Reset everything to default** removes all pin overrides and the ADC calibration, then restarts.
- **Sensor tab:** shows only the source that is **in use** for the battery:
  - **INA219 found:** I2C address and pins, bus voltage, shunt voltage, current (+ use, − charge), power, battery voltage and charge, shunt resistor, calibration register, current LSB, full-scale current, overflow flag and conversion state, live.
  - **No INA219, battery ADC pin set:** the **ADC calculation** only: the raw value (0–4095), the millivolts at the pin, the divider ratio and calibration offset (both adjustable with [−] / [+], no restart, remembered), the formula `pin voltage × ratio + offset`, the computed Vbat and the filtered value with the percentage. An NTC input pin (`ADC NTC`), if set, shows its raw value and millivolts.
  - Neither: a hint to set the ADC pin or wire the INA219 (with the current SDA / SCL).
- **Technical notes:** pin values are read from NVS (namespace `devpins`, read directly, not through SD, because the SD card pins are among the settings) at the very start of `setup()`; the defaults remain the compile-time `RP_*` macros of [`display_conf.h`](../../firmware/phone/display_conf.h), so a board that was never changed behaves exactly as before. Logic: [`devpins.h`](../../firmware/phone/devpins.h) (tested on a PC in `tests/devpins`), app: [`devopt_renphone.ino`](../../firmware/phone/devopt_renphone.ino).

## OTA updates (per channel)

Updates the firmware from GitHub without a cable, with several layers of protection.

1. Choose a **channel** (a branch name) as the firmware source.
2. *Check for updates* reads `info.txt` (branch, build, code base, size, MD5). When an update is found it also downloads the optional `changelog.txt` and opens a **What's new** screen with the English release notes (tap *Close* or Back to dismiss; tap the status text on the top card to reopen it). A missing changelog never blocks the update.
3. The device **refuses** firmware from a different "code base". (A phone also refuses firmware whose `display=` value does not match its display; see [Hardware](../hardware.md#35-st7796-display-variant).)
4. Before installing, the device checks the size, the ESP32-S3 image header and the **MD5 of the whole file**. If any check fails, the update is aborted and the old firmware is untouched.
5. **Boot safeguard:** the new firmware is marked *pending*. If it has not been declared healthy (the loop alive for 30 seconds) by the 4th boot, the device **automatically returns to the previous firmware**.

**Notes:**

- The rollback safeguard only applies to updates performed by firmware that already contains this code.
- A branch that has never been built shows the message *Channel not published yet*. Run the build workflow for that branch once so the `channel-<branch>` Release is created.
- Old firmware that does not contain the channel code has no branch picker; install it once through the flasher or the SD card.

## Settings Backup and Restore `OK`

Saves all NyxOS settings to the SD card and restores them, for example before reflashing with *erase flash* or when moving to another unit. Opened from **Settings → About → Backup & Restore** (it does not appear on the Home grid).

| Action | Result |
|---|---|
| **Back Up Now** | All settings in NVS (theme, brightness, Home layout, calibration, learned dictionary words, Remote Control, and more) are written to `/backup/nyx_NNN.nbk`. The NVS contents are scanned rather than a fixed list, so settings from new features are included automatically. System namespaces (`nvs*`, `phy*`, `bt*`, `otaguard`) are excluded. |
| **History** | A list of backups with number, time, value count and size. At most **6** files; the oldest is removed automatically when a new backup is made. |
| **Restore** | Choose a backup and tap twice (*Sure? Tap again*). The values are written back to NVS, then the phone **restarts by itself** because settings are read into RAM at boot. A short countdown ("Restarting... 3") is shown first so the restart is not a surprise. Restore overwrites values present in the file; settings created after the backup are not deleted. |
| **Delete** | Removes one backup file (also with a double-tap confirmation). |
| **Include passwords and API keys** | A switch, **off** by default. WiFi passwords, SIP account, Chat account, Gemini API key and the Remote Control AP password are only included when this switch is on. |
| **Encrypt with a password** | A switch. Subsequent backups are encrypted with a 6 to 64 character password that is asked for every time (twice when creating) and is **not stored**. |
| **Automatic backup** | Without pressing anything: about 45 seconds after boot and then every 10 minutes, the whole NVS is copied to `/backup/auto.nbk`, **only when its content has changed**. If NVS is empty (flash erased or a new unit) and `auto.nbk` exists, all settings are restored automatically at boot and the phone restarts once. Passwords and API keys are included only when *Include passwords and API keys* is on **and** encryption is off (an automatic file cannot ask for a password). It does not count toward the limit of 6 files. Changes made in the last 10 minutes before power is lost are not yet copied. |

**File security.**

- An unencrypted `.nbk` file is **not encrypted**: anyone holding the SD card can read it. That is why passwords and API keys are excluded by default.
- An encrypted file uses PBKDF2-HMAC-SHA256 for key derivation, AES-256 in CTR mode and HMAC-SHA256 (*encrypt-then-MAC*). A wrong password or a modified file is rejected before any value is applied. Key derivation takes about 0.5 seconds.
- When restoring, the file from the SD card is treated as untrusted: CRC32 is checked in full, all lengths are checked against buffer limits and system namespaces are never written. A corrupted backup is rejected.
- One file is at most 96 KB; NVS values above 32 KB are skipped. Buffers are allocated in PSRAM only for the duration of the operation.

**Cloud backup (Cloud tab).** The same screen has a second tab, **Cloud**, that stores your settings in the project database (Supabase) without an account or password. Needs WiFi and `supabase/backup.sql` run once on the server.

| Action | Result |
|---|---|
| **Back Up to Cloud** | Settings are encrypted on the phone and uploaded. One slot per device; a new backup replaces the old one (at most once every 30 seconds). |
| **Restore** / **Delete** | Tap twice to confirm. Restore downloads, verifies and decrypts the backup, writes it back to NVS, shows a short restart countdown and restarts. Delete removes it from the server. |
| **Include passwords and API keys** | Same switch as the SD tab, **off** by default. Still encrypted when on. |

How it is protected:

- **Your device code is your user** (shown on the tab, derived from the chip's MAC, cannot be changed). It is *not* a secret, since a MAC is broadcast over WiFi and Bluetooth, so it never opens anything by itself.
- Every request carries a **token** derived from a secret that never leaves the chip (the eFuse unique ID). The server stores only the SHA-256 of the token and releases or changes a backup only when it matches. The first device to use a code owns it.
- The file is encrypted **on the phone** (AES-256 + HMAC) with a second key derived from the same secret and never sent. The server and the database admin see only random data, and the server rejects anything that is not an encrypted file. A modified backup is rejected before anything is applied.
- Nothing personal is uploaded: no name, email, IP or SSID. Only the device code, the encrypted blob, its size and time. The file header (time, number of values, whether passwords are included) is not encrypted.
- Because the key comes from the chip, a cloud backup can be restored **only on the same device**. To move to another unit, use the SD card.
- If a chip has no usable unique ID, a random key is kept in NVS instead (the tab warns you). That backup cannot be restored after *erase flash*.
- TLS: set `RP_REG_CA` in `devreg_conf.h` to verify the server. Left empty, the connection is not verified (like the other network modules); the data stays encrypted but the token could be intercepted by an active attacker on the same network.

The file format and crypto are written as pure C++ (`backup_core.h`, `backup_crypto.h`, `backup_cloud.h`) and tested on a PC, including comparison against Python's `hashlib` and `cryptography` (`tests/backup/`). The **Cloud tab and the SD Card tab have been tested on a device** (back up, then restore).

## Crash log `OK`

At boot, NyxOS reads the last reset reason. For an abnormal reset (panic, watchdog, brownout), one line is written to `/crashlog.txt` on the SD card: the time, the reason, the screen that was open, the remaining internal RAM (free, minimum, largest block), the uptime and, if flash core dump is enabled in the build, the task + crash address + backtrace (decode with `addr2line` against the ELF file from CI). The latest details appear in **About Phone**. The file is rotated at 32 KB (`/crashlog.old`).

## Nyx Score `OK`
A short on-device benchmark in **About Phone**. Tap the *Nyx Score* card (under the Battery / Free RAM / Temperature tiles) to run five tests of about 0.3 s each: integer CPU, float CPU, internal RAM, PSRAM and UI drawing. Progress is shown live; tapping the card again stops the run. Each test gives a sub-score (1000 = reference) and the total is a weighted average. The last result and the best score are saved and survive a reboot; the raw numbers are listed in the *Nyx Score* section below and printed to Serial as `[NYX-SCORE] ...`.

**Luckfox Score `BETA` (Accretion v3 only, `LFX_SCORE_V1`).** On Accretion v3 the same tap continues with six more tests that measure the Luckfox side, and the card shows *n/11*. The score is separate (the Nyx Score total stays ESP32 only, so it remains comparable between boards): SPI link throughput (3.8 KB reads and writes, with the retry count), link round-trip time, integer CPU and RAM on the Luckfox (run by `splfsd`), write and read speed of the served storage, and the RGA resize speed (runs `rga_test` and reads its *RGA* line). Tests that cannot run say why: *perbarui splfsd* means the daemon is too old for `FS_BENCH`, *storage penuh* means `/userdata` has no room for the 128 KB test file, *rga_test tak ada* means the RGA test is not installed. The results are listed under *Luckfox Score* in About Phone, saved in NVS (`lfx`) and printed to Serial as `[LFX-SCORE]`. The `NLF_REF_*` reference values are first guesses and still need calibrating on a device. Host test: `bash tests/lfxscore/run.sh`.

The scores are only comparable between runs of the same build and the same conditions (WiFi on or off, battery saver, temperature). The reference values in `about_renphone.ino` (`NSC_REF_*`) are set so that the *high-performance* library profile on an Accretion v2 at 240 MHz scores about 1000 (measured: 1001, every test between 1000 and 1004). The *hemat-ram* profile scores lower, mostly in PSRAM and graphics (measured: 888, with PSRAM 661 and GFX 815), because it uses a smaller cache; see the [README](../../README.md). On another board, change the references if you want that board to score about 1000.

**Upload `BETA`.** When a run finishes (a run you stop is not sent) and the build has a registry URL (`RP_REG_URL`), the result is sent anonymously to Supabase: device id, firmware version, library profile, CPU MHz and the scores, with no IP address, Wi-Fi name or personal data. Build with `-DNSC_CLOUD_OFF` to turn it off. The table is created by `supabase/nyx_scores.sql`. The upload is not confirmed on a device yet.

## HWmonitor

Live monitoring on the device: per-core load, internal RAM, PSRAM and the *largest free block*. The main tool for diagnosing memory problems.

**Accretion v3 `BETA`.** A strip under the title switches between **ESP32** and **Luckfox**. The Luckfox tab asks the Luckfox for its statistics over the SPI link once a second (`FS_SYSINFO`, only while that tab is on screen): CPU load with the same history graph as the cores, RAM, the served storage, temperature, uptime, load average and the link state with its retry count. If the Luckfox does not answer, the tab says so and shows dashes. Other boards have no strip and look as before. Not tested on a device yet.

The **Test Speaker** button plays a short 1 kHz tone through an optional MAX98357A module (wiring in [Hardware](../hardware.md)). Without the module nothing happens, and the rest of the phone is unaffected.

## WiFi Sensing `OK`

Detects **motion** and **presence**, and gives a rough **breathing rate**, without a camera. It reads the Channel State Information (CSI) of the packets your router sends to the phone, so only one ESP32-S3 and a router are needed. The source is `firmware/phone/wifisense_renphone.ino`; the app is in the *System* category on Home.

**How it works**

- The CSI callback averages the subcarrier amplitudes of every packet. To get a steady rate (about 40 packets per second instead of only beacons), the phone pings the gateway every 25 ms; without ping support it falls back to beacons, where motion still works but breathing usually does not.
- Amplitudes are averaged into 100 ms bins. **Motion** is the RMS of the change over 2 s compared with a threshold from the calibration times the sensitivity. **Breathing** uses a 30 s window and a spectrum in the 0.10-0.50 Hz band (6-30 breaths per minute), and only counts when nobody is moving.
- **Multi-subcarrier mode** (default) keeps 64 subcarriers per bin (about 38 KB in PSRAM). Motion uses the top half of the per-subcarrier scores; breathing sums the per-subcarrier spectra, so subcarriers do not cancel each other out. If PSRAM is short, or the packets carry no LLTF data, it falls back to the older single-average mode. Tap the **Multi N** / **Rata** label in the graph corner to switch (calibration is stored per mode).
- **Packet filter:** only packets from the router you are connected to (source MAC = BSSID) and of a single PHY class are used; other transmitters have a different amplitude scale and cause false jumps. Glitch packets (the average amplitude jumps more than 40% for an instant) are dropped.
- **Adaptive threshold:** after calibration, the 25th percentile of the motion score is tracked and the threshold follows the noise level of the room (0.6x to 3x of the calibrated value), which reduces false "motion" when the room gets noisy.
- **Calibration and sensitivity are remembered per router** (saved against its BSSID) and loaded when the app opens.
- The breathing estimate is refined with a parabolic fit at the spectrum peak, so it no longer sticks to multiples of 0.6.

**Using it.** Connect to WiFi and open the app. Tap **Mulai** (Start). Press **Kalibrasi** (Calibrate) while the room is empty (about 15 s), then use **-** / **+** to set the sensitivity (1 to 5). The screen shows the state (*Kosong* = empty, *Ada gerak* = motion, *Baru ada gerak* = waiting for calm to check breathing, *Ada orang (diam)* = a person who is still and breathing), the packet rate (green from 25 per second, yellow from 12, red below that), the motion score as a multiple of the threshold, the breathing rate and a graph of the last 15 s.

**Requirements**

- The custom core libraries must include `CONFIG_ESP_WIFI_CSI_ENABLED=y` (input `wifi_csi` of *Build Arduino Libs*, on by default; see [Building](../building.md)). The firmware build passes `-DWSENSE_FORCE=1`, so the app always compiles; if CSI is missing it shows a message instead of crashing.
- WiFi must be connected (station mode).

**Limits.** The sensitivity and breathing thresholds may need tuning in your room (that is what Calibrate and **-** / **+** are for). It shows only "motion" and "someone still is breathing", not pose, and cannot see through walls. Breathing needs the phone to stay still on a table or tripod, the person to stay still for 30 s within about 1-3 m, and a router that is not too far away. The labels on the screen are Indonesian only (not yet in the language dictionary). The signal processing is tested on a PC with synthetic signals (`tests/wifisense/`, see [Tests](../../tests/README.md)).

## Other utility apps

Screenshot (BMP to `/screenshot`), Stopwatch and Timer (keep running in the background), Pomodoro, Neopixel, Mic Level, 3D Orient (MPU6050 or LSM6DS3), Notepad, Canvas, scientific Calculator, Clock, Files and the Web File Manager.
