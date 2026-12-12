# SPI link: Luckfox Pico Mini B (master) <-> ESP32-S3 (slave)

Throughput / integrity test for the link that will later carry camera frames,
file RPC (SD card on the Luckfox) and NPU results. Standalone: it does not touch
the Ren Phone firmware.

```
Luckfox (Linux, spidev, SPI master) ──SPI mode 0, 4096-B full-duplex frames──▶ ESP32-S3 (spi_slave, SPI3)
                                   ◀──────── HS (data-ready) ────────────────
```

Handshake: the S3 arms a transaction, then raises **HS**. The master only starts
clocking when HS = 1; HS drops when the transaction ends. The S3 never misses a
frame and the master never clocks into nothing.

## Files
| File | What |
|---|---|
| `luckfox/splink.h`, `s3_link_test/splink.h` | Frame format + CRC. **Must be identical** (CI runs `cmp`). |
| `s3_link_test/s3_link_test.ino` | S3 slave sketch (plain S3 board). |
| `luckfox/spi_master_test.c` | Master test program. |
| `tests/splink/test_splink.cpp` | PC test of the framing. |

## Wiring (defaults = Accretion v3 link pins, override with `-DSL_PIN_*`)
| Signal | ESP32-S3 | Luckfox |
|---|---|---|
| CLK | GPIO 39 | SPI0 CLK |
| MOSI (master→slave) | GPIO 38 | SPI0 MOSI |
| MISO (slave→master) | GPIO 40 | SPI0 MISO |
| CS | GPIO 9 | SPI0 CS0 |
| HS (S3 → Luckfox) | GPIO 8 | any free GPIO (input) |
| GND | GND | GND |

All 3.3 V. Keep wires short and the same length; add GND wires between signal wires at higher clocks.
These are the Accretion v3 pins (`RP_LFX_PIN_*` in `display_conf.h`, see `docs/hardware.md`).
GPIO 38/39/40 are the old SD pins, so on a real Accretion v2 phone with the SD card still wired,
test with a bare S3 board or disconnect the SD lines first. Accretion v1 and Aether are not supported by this link.

## Luckfox setup (check against the current Luckfox docs)
1. Enable SPI0 (the on-device `luckfox-config` tool, Advanced Options) and reboot. You should get `/dev/spidev0.0`.
2. HS GPIO number (sysfs): `bank*32 + group*8 + pin`, groups A=0 B=1 C=2 D=3. Example GPIO1_C6 = 54.
   If `/sys/class/gpio` does not exist in your image, the kernel lacks sysfs GPIO; tell me and I will switch to libgpiod.
3. A frame is 4096 B, equal to the default `spidev.bufsiz`. Larger frames need `spidev.bufsiz=...` on the kernel command line.

## Run
```bash
# S3: flash s3_link_test, open the Serial Monitor (115200)
# Luckfox:
./spi_master_test -g 54 -s 10000000 -n 5000
```
Start at **10 MHz**, then try 20 / 30 / 40 MHz. Step up only while the result stays `LULUS`
(0 errors). The SPI3 slave goes through the GPIO matrix, so its ceiling is lower than SPI2;
the test result decides, not the datasheet.

Counters: `sof` slave not ready / noise, `crc` corrupted data, `gap` lost or duplicated frame,
`ack` ack mismatch (expected to lag by one transaction), `xfer` ioctl error, `hs` HS timeout.

## Known limits of this first version
- One transaction in flight on the slave, so the S3 has a short dead time between frames
  (CRC + refill ~0.2 ms). If throughput is limited by that, the next step is a 2-deep queue.
- `Serial.printf` on the S3 every 2 s steals a few ms (~1 %) from the measurement.
- Flow control, message types (file RPC, camera) are not here yet; `SL_T_*` has room for them.

## File RPC (`splfsd` + `s3_fs_test`)
The S3 is the file client, the Luckfox serves one folder (default `/userdata/accretion`).
Extra wire: **ATTN**, S3 GPIO 1 -> Luckfox GPIO1_C7 (gpio55). It is optional (`-a`).

```bash
/root/splfsd -g 54 -a 55 -r /userdata/accretion -s 40000000
```
Flash `s3_fs_test`, open the Serial Monitor (115200). Send any key to run the test again.
In the phone firmware (accretion3) the folder appears as the SD card (`lfx_fs.h`).
Two ops besides the file ones: `FS_SYSINFO` (CPU, temperature, RAM, uptime, load, storage; used by the HWmonitor Luckfox tab) and `FS_POWEROFF` (the daemon sends the OK reply, then runs `sync` and `halt` (falls back to `poweroff`); used by *Daya > Matikan* in the phone firmware). The ATTN wire must match on both sides: `splfsd -a 55` waits for ATTN, so the phone build needs `RP_LFX_PIN_AUX` set to the S3 pin wired to it (default is `-1`, no ATTN), or start the daemon without `-a`.
Autostart: copy `luckfox/S99splfsd` to `/etc/init.d/` and `chmod +x` it.
