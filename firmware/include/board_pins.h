#pragma once
// Waveshare ESP32-S3-Touch-LCD-1.28: pins according to the official wiki
// https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.28 ("Pin connection" table)

// LCD GC9A01 240x240 (SPI)
#define PIN_LCD_DC    8
#define PIN_LCD_CS    9
#define PIN_LCD_SCLK 10
#define PIN_LCD_MOSI 11
#define PIN_LCD_MISO 12
#define PIN_LCD_RST  14
#define PIN_LCD_BL    2

// Touch CST816S (0x15) and IMU QMI8658 (0x6A or 0x6B), same I2C bus
#define PIN_I2C_SDA   6
#define PIN_I2C_SCL   7
#define PIN_TP_INT    5
#define PIN_TP_RST   13

// Battery (200k/100k divider)
#define PIN_BAT_ADC   1

// SH1.0 connector: the 6 free GPIOs are 15, 16, 17, 18, 21, 33
// Proposed reservation (see mic_placeholder.h):
//   15, 16, 17 -> MS4030 I2S microphone (SCK, WS, SD)
//   18, 21     -> 2 SG90 servos (future)
//   33         -> free (future button/LED/keypad)
#define PIN_EXT_1    15
#define PIN_EXT_2    16
#define PIN_EXT_3    17
#define PIN_EXT_4    18
#define PIN_EXT_5    21
#define PIN_EXT_6    33
