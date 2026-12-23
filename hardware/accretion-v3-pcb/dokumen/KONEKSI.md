# Tabel koneksi (dibuat otomatis dari desain)

## ESP32-S3 (U1)

| Pin | Net | Tersambung ke |
|---|---|---|
| 1 | GND | bidang ground |
| 2 | 3V3 | rail 3V3 |
| 3 | EN | R10.2, C12.1, J9.1 |
| 4 | SNS_SCL | U2.5, U7.5, U8.13, R31.2 |
| 5 | SNS_SDA | U2.6, U7.6, U8.14, R30.2 |
| 6 | T_SDA | J2.12, R32.2 |
| 7 | T_SCL | J2.10, R33.2 |
| 8 | SPK_DIN | U6.1 |
| 9 | SPK_BCLK | U6.16 |
| 10 | SPK_LRC | U6.14 |
| 11 | VIB | R17.1 |
| 12 | HS_S3 | R24.1 |
| 13 | USB_DN | J1.B7, J1.A7, U5.1, U5.6 |
| 14 | USB_DP | J1.A6, J1.B6, U5.3, U5.4 |
| 15 | LFX_EN | Q2.1, R15.2 |
| 16 | MIC_WS | J11.4 |
| 17 | CS_S3 | R20.1 |
| 18 | LCD_CS | J2.3 |
| 19 | LCD_MOSI | J2.6 |
| 20 | LCD_SCK | J2.7 |
| 21 | LCD_MISO | J2.9 |
| 22 | LCD_RST | J2.4 |
| 23 | LCD_BL | J2.8 |
| 24 | MIC_SCK | J11.5 |
| 25 | NPX | LED2.4 |
| 26 | MIC_SD | J11.3 |
| 27 | BOOT | J9.3 |
| 31 | MOSI_S3 | R22.1 |
| 32 | CLK_S3 | R21.1 |
| 33 | MISO_S3 | R23.1 |
| 34 | CAM_RXD | J4.4 |
| 35 | CAM_TXD | J4.6 |
| 36 | VOLM_IO | R37.2 |
| 37 | VOLP_IO | R36.2 |
| 38 | LCD_DC | J2.5 |
| 39 | PWR_KEY | D5.1, R35.2 |
| 40 | GND | bidang ground |
| 41 | GND | bidang ground |

## Header layar (J2)

| Pin | Net | Tersambung ke |
|---|---|---|
| 1 | 5V | J4.1, D2.2, C20.1, C21.1, C22.1, R11.1, C25.1, Q1.2, R13.1, C28.1, U6.7, U6.8, C30.1, C31.1, R16.1, D3.2 |
| 2 | GND | bidang ground |
| 3 | LCD_CS | U1.18 |
| 4 | LCD_RST | U1.22 |
| 5 | LCD_DC | U1.38 |
| 6 | LCD_MOSI | U1.19 |
| 7 | LCD_SCK | U1.20 |
| 8 | LCD_BL | U1.23 |
| 9 | LCD_MISO | U1.21 |
| 10 | T_SCL | U1.7, R33.2 |
| 11 | T_RST | R34.2 |
| 12 | T_SDA | U1.6, R32.2 |

## Luckfox Pico Mini B (J3)

| Pin | Net | Tersambung ke |
|---|---|---|
| 1 | LFX_5V | Q1.3, C29.1 |
| 2 | GND | bidang ground |
| 6 | CS_LFX | R20.2 |
| 7 | CLK_LFX | R21.2 |
| 8 | MOSI_LFX | R22.2 |
| 9 | MISO_LFX | R23.2 |
| 16 | HS_LFX | R24.2 |
| 21 | GND | bidang ground |

## ESP32-CAM (J4)

| Pin | Net | Tersambung ke |
|---|---|---|
| 1 | 5V | J2.1, D2.2, C20.1, C21.1, C22.1, R11.1, C25.1, Q1.2, R13.1, C28.1, U6.7, U6.8, C30.1, C31.1, R16.1, D3.2 |
| 2 | GND | bidang ground |
| 4 | CAM_RXD | U1.34 |
| 6 | CAM_TXD | U1.35 |
| 11 | CAM_IO0 | J10.3 |
| 12 | GND | bidang ground |
| 14 | CAM_U0R | J10.2 |
| 15 | CAM_U0T | J10.1 |
| 16 | GND | bidang ground |

## Mikrofon INMP441 (J11)

| Pin | Net | Tersambung ke |
|---|---|---|
| 1 | 3V3 | rail 3V3 |
| 2 | GND | bidang ground |
| 3 | MIC_SD | U1.26 |
| 4 | MIC_WS | U1.16 |
| 5 | MIC_SCK | U1.24 |
| 6 | GND | bidang ground |

## Pad flash ESP32-CAM (J10)

| Pin | Net | Tersambung ke |
|---|---|---|
| 1 | CAM_U0T | J4.15 |
| 2 | CAM_U0R | J4.14 |
| 3 | CAM_IO0 | J4.11 |
| 4 | GND | bidang ground |
