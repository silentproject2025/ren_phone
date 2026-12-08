// Pin Cardputer ADV (sumber: docs.m5stack.com/en/core/Cardputer-Adv)
#pragma once
// LCD ST7789V2 240x135
#define CPA_LCD_BL    38   // juga PWR_EN LED RGB
#define CPA_LCD_RST   33
#define CPA_LCD_DC    34
#define CPA_LCD_MOSI  35
#define CPA_LCD_SCK   36
#define CPA_LCD_CS    37
// I2C bersama: keyboard TCA8418, codec ES8311, IMU BMI270
#define CPA_I2C_SDA    8
#define CPA_I2C_SCL    9
#define CPA_KB_INT    11
// Audio I2S (ES8311)
#define CPA_I2S_BCLK  41
#define CPA_I2S_WS    43
#define CPA_I2S_DOUT  42   // ke speaker
#define CPA_I2S_DIN   46   // dari mikrofon
// microSD
#define CPA_SD_CS     12
#define CPA_SD_MOSI   14
#define CPA_SD_SCK    40
#define CPA_SD_MISO   39
// Lain-lain
#define CPA_BAT_ADC   10
#define CPA_IR_TX     44
#define CPA_GROVE_G1   1
#define CPA_GROVE_G2   2
