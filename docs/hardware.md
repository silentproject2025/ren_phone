# Hardware

- [Components](#components)
- [ESP32-S3 pin mapping](#esp32-s3-pin-mapping)
- [ESP32-CAM assembly notes](#esp32-cam-assembly-notes)
- [3.5″ ST7796 display variant](#35-st7796-display-variant)
- [Aether Board variant](#aether-board-variant)
- [Accretion v3 variant](#accretion-v3-variant)
- [ES3C35P variant](#es3c35p-variant)

## Components

**Board names.** The ILI9341 build (320×240, XPT2046 touch) is **Accretion v1** and the 3.5″ ST7796 build (480×320, FT6236 touch) is **Accretion v2**. The Aether Board keeps its own name. The name is chosen by the build profile in `firmware/phone/display_conf.h` (`RP_BOARD_NAME`) and shown in *About Phone → Papan*. The technical ids (`ili9341`, `st7796`, the `-st7796` OTA channel suffix, file names) are unchanged.

| Part | Specification |
|---|---|
| Brain | ESP32-S3, 16 MB flash, 8 MB OPI PSRAM |
| Display | ILI9341 320×240 (SPI2), portrait and landscape. 3.5″ variant: ST7796 480×320 + FT6236 touch (see [below](#35-st7796-display-variant)). Aether Board: ST7796 480×320 + FT6336U touch (see [below](#aether-board-variant)) |
| Touch | XPT2046 on a separate SPI3 bus (ILI9341). ST7796: FT6236 over I2C. Aether Board: FT6336U over I2C |
| Storage | microSD (SDIO 1-bit; over SPI on the Aether Board), with internal FFat as a fallback |
| Sensors | Motion sensor MPU6050 or LSM6DS3 (tilt, shake, auto-rotation) and INA219 (voltage, current, power) |
| Microphone | INMP441 (I2S) |
| Audio output | **Bluetooth (A2DP)** via the ESP32-CAM coprocessor. Optional: a **MAX98357A** I2S amp + speaker for the HWmonitor "Test Speaker" tone and the Music app's *Output: SPK* mode |
| Camera | OV2640 on an ESP32-CAM module (OV3660/OV5640 are detected automatically) |
| Extras | Vibration motor and Neopixel |
| Partition scheme | `app3M_fat9M_16MB` |

## ESP32-S3 pin mapping

| Block | Signal → GPIO |
|---|---|
| Display | SCLK 12 · MOSI 11 · MISO 13 · DC 2 · CS 10 · RST 14 · BL 21 |
| Touch | ILI9341 (XPT2046, SPI): SCLK 6 · MOSI 5 · MISO 4 · CS 9 · ST7796 (FT6236, I2C): SDA 6 · SCL 7 (`Wire`) |
| SD (SDIO 1-bit) | CLK 39 · CMD 38 · D0 40 |
| Microphone | SCK 47 · WS 46 · SD 45 |
| Link to CAM | S3 TX 41 → CAM RX 13 · S3 RX 42 ← CAM TX 14 · common GND |
| MPU6050 and INA219 | ILI9341: SDA 15 · SCL 7 (`Wire`) · ST7796: SDA 5 · SCL 4 (`Wire1`, its own bus) |
| Speaker (optional, MAX98357A) | BCLK 16 · LRC 17 · DIN 8 (ILI9341) or 15 (ST7796). On the Aether Board: BCLK 38 · LRC 40 · DIN 39 (GPIO 38–40 are free there because the SD card uses SPI). Override with `-DAUDIO_I2S_BCLK / AUDIO_I2S_LRC / AUDIO_I2S_DOUT`. Power VIN from 5V |
| Other | Vibration motor 18 · Neopixel 48 |

The display and sensor pin definitions live in [`firmware/phone/display_conf.h`](../firmware/phone/display_conf.h) and [`firmware/phone/hw_conf.h`](../firmware/phone/hw_conf.h). These are only the **defaults**: every pin in the tables on this page can be changed without rebuilding from the [Developer options](./features/system-tools.md#developer-options-ok) app (a changed pin is tried first and only becomes permanent after you confirm).

## ESP32-CAM assembly notes

- Power the module through the **5V** pin with a sufficiently strong supply. The module easily suffers a *brownout* when the camera and the Bluetooth radio are active at the same time.
- **Remove the SD card from the ESP32-CAM module.** GPIO 13 and 14 are shared with that slot, and GPIO 4 is used as the flash LED.
- The camera pin map follows the **AI-Thinker** board. Clone boards with a different pin map require changing the `CAM_PIN_*` constants in `firmware/cam_bt_coprocessor/cam_module.h`.
- Long or low-quality UART cables can make the 4–5 Mbaud link unstable. The firmware automatically steps down one speed rung (5M → 4M → 3M → 2M → 921,600 baud) until the link is clean. Use the shortest cable possible.

## 3.5″ ST7796 display variant

This build is **separate** from the regular ILI9341 build. The code is the same; the variant is selected with the `-DRP_DISPLAY_ST7796` flag (all settings live in `display_conf.h`). The **Build Firmware Binaries** workflow builds every display variant in its own job (the Aether Board has [its own section](#aether-board-variant) below). ILI9341 and ST7796 compared:

| | ILI9341 (original) | ST7796 (new) |
|---|---|---|
| Release per build | `build-N` | `st7796-N` (always a prerelease) |
| Files | `firmware.bin`, `ren_phone_s3_merged.bin` | `firmware-st7796.bin`, `ren_phone_s3_st7796_merged.bin` |
| OTA channel | `channel-<branch>` | `channel-<branch>-st7796` |
| `info.txt` | `display=ili9341` | `display=st7796` |

The phone refuses an OTA update when the `display=` value in `info.txt` does not match its display.

**Installing the other display's firmware over OTA (for example an ILI9341 phone → ST7796 firmware).** In the Update app, the WiFi row has a small `9341` / `7796` pill to the left of the channel pill. Tap it twice to activate it (it turns red): *Check for updates* then reads the channel of the opposite display (`channel-<branch>-st7796` or the unsuffixed one) and matches `display=` against that target display instead of the running build's display. The fetched build may be installed even if its number is not newer. The option lives only in RAM, so it is lost on reboot. Its purpose is a panel swap: install the new display's firmware while the old panel is still attached, then swap the panel. If you install it without swapping the panel, the screen will be dark or garbled and the XPT2046 vs. FT6236 touch controllers will not match; recover through the SD `/update` folder or USB.

**Default wiring.** The display SPI pins are the same as the ILI9341 (SCLK 12, MOSI 11, MISO 13, DC 2, CS 10, RST 14, BL 21). The FT6236 uses its **own** I2C bus (`Wire`: SDA 6, SCL 7, address 0x38; SDA was previously GPIO 15); RST/INT are not used. Change them with `RP_TOUCH_SDA / RP_TOUCH_SCL / RP_TOUCH_RST` in `display_conf.h`.

**Motion sensor type (IMU_SEL_V1).** The firmware supports two accelerometer + gyroscope chips on the sensor bus: **MPU6050** (I2C `0x68`) and **LSM6DS3** (I2C `0x6A`, or `0x6B` when SAO is tied to 3V3; both are probed). The default is **LSM6DS3 on the Aether Board** and **MPU6050 on every other board**. Change it at any time in *Settings > System > Developer options > Sensor tab* (first card, [-] / [+]); it takes effect immediately without a restart, is stored in NVS `devpins` / `imu`, and *Reset all to defaults* clears it. A build can change the default with `-DRP_IMU_DEFAULT=0` (MPU6050) or `=1` (LSM6DS3). Calibration offsets are stored separately per sensor type.

LSM6DS3 modules such as **GY-LSM6DS3** (VIN, 3V3, GND, SCL, SDA, CS, SAO, SDX, SCX, INT1, INT2, OCS): connect **VIN → 3V3, GND → GND, SDA/SCL → the sensor bus pins, CS → 3V3** (CS high selects I2C; low selects SPI and the chip will not answer on I2C), and SAO → GND (`0x6A`) or 3V3 (`0x6B`). Leave SDX, SCX, OCS, INT1 and INT2 unconnected.

**Separate sensor bus.** In the ST7796 build, the MPU6050 and INA219 move to a second I2C bus (`Wire1`): **SDA 5, SCL 4** (the former XPT2046 touch SPI pins, which are unused in this build). 4.7k–10k pull-ups to 3V3 are needed (most modules already have them). Change them with `RP_SENS_SDA / RP_SENS_SCL / RP_SENS_I2C_HZ`; avoid GPIO 33–37 (octal PSRAM), 26–32 (flash), 19/20 (USB) and 0/3/45/46. The ILI9341 build is unchanged (MPU6050 and INA219 stay on SDA 15 / SCL 7).

**If something is off after flashing:**

| Symptom | Fix |
|---|---|
| Negative (inverted) colors | `RP_ST7796_INVERT 1` |
| Red and blue swapped | `RP_ST7796_RGB_ORDER 1` |
| Touch is mirrored or rotated | `RP_TOUCH_SWAP_XY` / `RP_TOUCH_FLIP_X` / `RP_TOUCH_FLIP_Y` |

Capacitive touch does not use the calibration wizard.

**Multi-touch (2 fingers).** The FT6236 reports two fingers. The second finger is used by games (DOOM, NES, Inferno) so the joystick and an action button or look direction can be used at the same time. Enabled by default; disable with `-DRP_MULTITOUCH=0`.

## Aether Board variant

The Aether Board is an ESP32-S3 board with an SPI display, an FT6336U capacitive touch controller (I2C address 0x38, same registers as the FT6236) and a microSD slot that **shares the display's SPI bus** (same SCLK, MOSI and MISO; separate chip select). The code treats it as a 480×320 ST7796 panel, so everything in the [ST7796 section](#35-st7796-display-variant) applies as well: capacitive touch without the calibration wizard, multi-touch, hardware scroll and row-diff push.

The variant is selected with `-DRP_BOARD_AETHER`. Its profile is at the top of `display_conf.h`, and every value can be overridden with `-D...` without editing the file. It is marked `OK`: an outside tester in another city ran it on a real Aether Board with firmware 1.0.4 (build 1341), once with the standard build (Nyx Score 916) and once with the high-performance build (Nyx Score 1011). About Phone showed the board name, the ST7796 480×320 display with FT6336 touch, the microSD icon and the battery reading. The parts that test did not cover (the LSM6DS3 motion sensor and the WROOM UART2 link) are not confirmed yet.

| | Aether Board |
|---|---|
| Release per build | `aether-N` (always a prerelease) |
| Files | `firmware-aether.bin`, `ren_phone_s3_aether_merged.bin` |
| OTA channel | `channel-<branch>-aether` |
| `info.txt` | `display=aether` |

| Block | Signal → GPIO |
|---|---|
| Display (SPI) | SCLK 12 · MOSI 11 · MISO 13 · CS 10 · DC 7 · RST 4 · BL 3 |
| microSD (SPI, shared with the display bus) | CS 14, 20 MHz; `SD_MMC` calls are redirected to the Arduino `SD` library. Because the bus is shared, DOOM releases its display transaction around every SD read, and NES ROMs are read through an internal-RAM buffer (a direct SD-to-PSRAM read returns zeros) |
| Touch FT6336U (I2C) | SDA 8 · SCL 9 · RST 5 · INT 6 (not used; touch is polled) |
| Link to WROOM co-processor (UART2) | S3 TX 41 → WROOM RX2 **GPIO16** · S3 RX 42 ← WROOM TX2 **GPIO17** · common GND. Flash the *WROOM, Aether* file (`bt_wroom_aether_merged.bin`, built with `-DRP_LINK_UART2=1`); the regular WROOM file uses GPIO 13/14. Use a module without PSRAM (WROOM-32): on a WROVER, GPIO16/17 belong to PSRAM. GPIO16 is not an RTC pin, so *power off* from the S3 puts the WROOM in light sleep (wakes on the first byte, then restarts) instead of deep sleep |
| MPU6050 and INA219 (`Wire1`) | SDA 21 · SCL 2 (the ST7796 defaults 5/4 clash with the touch and display reset pins; SDA was 1 before the battery divider took that pin; override with `-DRP_SENS_SDA=<pin>`) |
| Battery voltage (ADC) | GPIO 1 (`RP_BATT_ADC_PIN`, ADC1_CH0, safe with Wi-Fi) through a 10 kΩ + 10 kΩ divider (battery+ → 10k → GPIO1 → 10k → GND). Used when no INA219 is found. `vBat = pinVoltage × 2.0 + 0.032` (the +0.032 V is a multimeter calibration; override with `-DRP_BATT_DIV` / `-DRP_BATT_CAL_V`). Voltage only: the percentage comes from the voltage curve, and charging is not detected. A 100 nF capacitor from GPIO1 to GND steadies the reading |

The display colors are inverted by default on this board (`RP_ST7796_INVERT 1`). The other options in the ST7796 troubleshooting table (`RP_ST7796_RGB_ORDER`, `RP_TOUCH_SWAP_XY`, `RP_TOUCH_FLIP_X`, `RP_TOUCH_FLIP_Y`) work here too.

## Accretion v3 variant

Accretion v3 is Accretion v2 (ST7796 480×320, FT6236 touch) plus a **Luckfox Pico Mini B** (Rockchip RV1103) as a second coprocessor next to the ESP32-CAM. The ESP32-S3 is the SPI **slave**, the Luckfox is the **master**, and the microSD card moves to the Luckfox's TF slot. The other boards (Accretion v1, v2 and Aether) are not affected.

Selected with `-DRP_BOARD_ACCRETION_V3` (profile in `display_conf.h`). Display id `accretion3`, OTA channel suffix `-accretion3`, release tag `accretion3-N`, files `firmware-accretion3.bin` and `ren_phone_s3_accretion3_merged.bin`, built by its own job in **Build Firmware Binaries**. Display, touch, sensor, microphone and ESP32-CAM pins are the same as Accretion v2.

| Block | Signal → GPIO |
|---|---|
| Link to Luckfox (SPI3, S3 = slave) | CLK 39 · MOSI 38 (master→slave) · MISO 40 (slave→master) · CS 9 |
| Handshake | HS 8 (S3 → Luckfox, "slave armed") |
| ATTN | AUX 1 (S3 -> Luckfox "request pending"; used by the file RPC test, not yet by the phone firmware) |

GPIO 38/39/40 are the old SDMMC pins and GPIO 9 was the unused XPT2046 CS, which is why v3 only exists as a separate profile. Override with `-DRP_LFX_PIN_CLK / _MOSI / _MISO / _CS / _HS / _AUX`; the build stops with an error if a link pin collides with a display, touch, sensor, microphone, ESP32-CAM, vibration or Neopixel pin.

**SD card (`RP_SD_REMOTE=1`).** The S3 no longer mounts an SD card. Until the file RPC to the Luckfox exists, the phone behaves like a v2 without an SD card (FFat and NVS fallbacks). The link test lives in [`firmware/spi_link`](../firmware/spi_link/README.md).

**Shutdown (`LFX_POWER_V1`, `OK`).** *Daya > Matikan* first asks the Luckfox to shut down over the SPI link (`FS_POWEROFF`): the daemon answers OK, then runs `sync` and `poweroff`, so the card and the filesystem are not cut off mid-write. The phone then waits `RP_LFX_HALT_MS` (default 5000 ms) next to the ESP32-CAM sleep delay, and only then puts the ESP32-S3 into deep sleep. If the Luckfox does not answer, the phone does not wait and shuts down as before. Note: `poweroff` halts Linux but does not cut the board's power, and the Luckfox does **not** boot again when the ESP32-S3 wakes up. It needs a real power cycle (or a reset line from the S3, which the v3 wiring does not have yet).

## Accretion v3 rev1 variant

Same features as Accretion v3 with a different wiring. Build flags `-DRP_BOARD_ACCRETION_V3 -DRP_BOARD_ACCRETION_V3_R1`, CI variant and OTA suffix `accretion3r1`. **Not yet tested on a device.**

| Block | Signal → GPIO |
|---|---|
| Display | SCLK 18, MOSI 8, MISO 16, DC 3, CS 9, RST 12, BL 17 |
| Touch FT6236 (100 kHz) | SDA 6, SCL 15, RST 7 |
| Boot-time pins | 4 held HIGH; 5, 10, 11 inputs |
| Link to Luckfox | CLK 39, MOSI 38, MISO 40, CS 14, HS 21 |
| Sensor bus (`Wire1`) | SDA 1, SCL 2 |
| Microphone | SCK 47, WS 46, SD 45 |
| ESP32-CAM | S3 TX 41, S3 RX 42 |
| Neopixel | 48 |
| Speaker, vibration motor | Not assigned; set them in Developer options |

Touch reads two fingers (13 bytes from register 0x02); the init sequence follows the test sketch. Not yet tested on a device.

## ES3C35P variant

Build flag `-DRP_BOARD_ES3C35P` (CI variant `es3c35p`, OTA channel suffix `-es3c35p`, release tag `es3c35p-N`, merged image `ren_phone_s3_es3c35p_merged.bin`). **Experimental: written from the vendor documentation and open reference projects, not yet compiled or tested on a device.**

The board is the 3.5″ ESP32-S3 display sold as **Elecrow ES3C35P / LCDwiki ES3C35P** (`ES3C35P-NS` = without speaker), also found rebadged as "Hosyond ESP32-S3 Touchscreen Module". Not to be confused with the Waveshare ESP32-S3-Touch-LCD-3.5 (ST7796) or -3.5B (AXS15231B): those are different boards.

| Part | Specification |
|---|---|
| Brain | ESP32-S3 N16R8 (16 MB flash, 8 MB OPI PSRAM), same `app3M_fat9M_16MB` scheme as the other S3 builds |
| Display | 3.5″ IPS 320×480, **ST77922 over QSPI** (not SPI like ST7796). Run as 480×320 landscape through the existing ST7796 code paths |
| Touch | Built into the ST77922 (Sitronix ST7123 family), I2C **0x55**, 16-bit register addresses, up to 2 fingers used |
| Storage | microSD on SDMMC (4-bit wired; the firmware uses 1-bit: CLK/CMD/D0) + internal FFat |
| Audio | ES8311 codec (I2C 0x18) + speaker amplifier + analog microphone. Supported since ES3C35P_AUDIO_V1, **not yet tested on a device** (see below) |
| Extras | WS2812 RGB LED, battery charger with ADC sense, expansion header IO45/IO46, UART0 header |

| Block | Signal → GPIO |
|---|---|
| LCD QSPI | CS 10, SCLK 12, D0 11, D1 13, D2 14, D3 9, backlight 41 (active HIGH), reset = board EN |
| Touch | SDA 38, SCL 39, RST 48, INT 47 (not used, polled) |
| SD (SDMMC) | CLK 5, CMD 4, D0 6, D1 7, D2 2, D3 3 |
| Audio | PA enable 1 (active LOW), MCLK 17, BCLK 18, WS 21, DOUT 15, DIN 16; ES8311 on the touch I2C bus (SDA 38, SCL 39) |
| Other | RGB LED 40, battery ADC 8, sensor bus (Wire1) 45/46, ESP32-CAM link UART 44/43 |

**What differs from the other ST7796 builds**

- The panel driver is `lgfx::Panel_ST77922` (`firmware/phone/lgfx_st77922.h`): LovyanGFX's `Panel_ST77916` (QSPI) with the ST77922 vendor init table (56 entries, checked byte-for-byte against the LCDwiki example table). Needs LovyanGFX with `Panel_ST77916` (1.3.0 or newer).
- **Column-pair rule:** the panel writes columns in pairs, so every window must start at an even x and have an even width. The firmware always draws into full-screen sprites and pushes them, which is safe; small direct writes to the panel with odd x or width come out garbled.
- Maximum QSPI clock is 60 MHz (80 MHz corrupts data); `RP_DISP_SPI_MAX_MHZ` clamps the *SPI overclock* setting. Default start is 40 MHz.
- The LCD reset is tied to the chip's EN pin: after flashing from other firmware the screen can stay black until the board has had **one real power cycle** (unplug USB, plug it in again).
- The USB-C connector goes straight to the S3's native USB, so the build uses `CDCOnBoot=cdc` (serial log over USB-C). UART0 (GPIO43/44) is therefore free and used for the ESP32-CAM link.
- Hardware scroll is off (`RP_HW_SCROLL=0`) because ST7796's vertical scroll registers were not verified on ST77922. Row-diff push stays on (`RP_PUSH_DIFF`), because it only sends full-width bands.
- No IMU, RTC or camera on the board. Motor (vibration) is disabled (GPIO18 is the audio BCLK). The battery ADC divider ratio is unknown: calibrate it in *Developer options*.

**Audio (ES3C35P_AUDIO_V1).** Speaker and microphone go through the ES8311 codec: `es8311_core.h` holds the register sequence (slave, I2S, 16-bit words, MCLK = 256 x fs from GPIO17, so the clock dividers are the same for every sample rate; checked against Espressif's coefficient table) and `es8311_codec.h` the Arduino glue (I2C at 0x18, amplifier enable on GPIO1). The codec is initialised each time an I2S channel opens, with the DAC muted; the amplifier is switched on only while the speaker plays, so a microphone-only session does not hiss. Tests: `sh tests/es8311/run.sh`.

The microphone and the speaker **share BCLK and WS**, and ESP_I2S tears down the first object when a second one claims the same pins, so only one I2S object may hold them at a time:

- The microphone is opened as a duplex `micI2S` (16 kHz, 32-bit slots; the idle transmit side is silent). Opening it stops music that is playing (the Music app shows the usual "stopped" state). The microphone is refused while Voice AI is speaking.
- Music, text-to-speech and the speaker test refuse to start while the microphone is open (the wake-word task is asked to let go first; it stays off while the speaker is busy).
- A phone call plays its 8 kHz audio through the same duplex object (doubled to 16 kHz with linear interpolation) while the microphone is open, and moves back to the normal speaker output when the microphone closes.

Tunables (build flags or `display_conf.h`): `RP_PA_ACTIVE_LEVEL` (default 0, the amplifier is on when GPIO1 is LOW; try 1 if the codec answers but the speaker is silent), `RP_ES8311_DAC_VOL` (0xBF = 0 dB), `RP_ES8311_MIC_GAIN` (0..7, steps of 6 dB on top of the 30 dB analog stage; lower it if recordings clip), `RP_CODEC_ADDR`. The first lines on the serial console after a speaker or microphone starts are `[codec] ES8311 @0x18 menjawab ... init OK`; if it says it does not answer, check the I2C bus first.

Bring-up order for audio: (1) *Test Speaker* in the hardware monitor, (2) the Music app on a file from the SD card, (3) the microphone level meter, (4) a call. Untested hardware assumptions: the amplifier polarity above, the analog gain staging, and the 16-bit codec word inside a 32-bit slot (the existing 16-bit shift in the microphone code relies on it).

**First bring-up checklist** (do these in order, they tell you which part is wrong)

1. Power-cycle the board once after flashing, then check that something appears on the screen. Black screen + log line `[touch] ... TERDETEKSI`: the panel init or the QSPI wiring/driver is the problem, not the touch.
2. Colors negative or pale: set `-DRP_ST7796_INVERT=0`. Red and blue swapped: `-DRP_ST7796_RGB_ORDER=1`.
3. Picture mirrored or upside down in landscape: try `-DRP_DISP_OFFSET_ROT=1..7` (the panel honours the row/column exchange bit but not every mirror bit, so a few values will look wrong).
4. Touch lands in the wrong place or mirrored: fix the picture first, then adjust `-DRP_TOUCH_SWAP_XY`, `-DRP_TOUCH_FLIP_X`, `-DRP_TOUCH_FLIP_Y`.
5. Torn or striped picture: lower *SPI overclock* in Settings (or `-DRP_DISP_SPI_FREQ=30000000`).
6. No SD: check the card is FAT32; the log prints the SD result at boot.

