#pragma once
// Waveshare ESP32-S3-Touch-LCD-1.28 — pinos conforme a wiki oficial
// https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.28 (tabela "Pin connection")

// LCD GC9A01 240x240 (SPI)
#define PIN_LCD_DC    8
#define PIN_LCD_CS    9
#define PIN_LCD_SCLK 10
#define PIN_LCD_MOSI 11
#define PIN_LCD_MISO 12
#define PIN_LCD_RST  14
#define PIN_LCD_BL    2

// Touch CST816S (0x15) e IMU QMI8658 (0x6A ou 0x6B), o mesmo I2C
#define PIN_I2C_SDA   6
#define PIN_I2C_SCL   7
#define PIN_TP_INT    5
#define PIN_TP_RST   13

// Bateria (divisor 200k/100k)
#define PIN_BAT_ADC   1

// Conector SH1.0 — os 6 GPIOs livres: 15, 16, 17, 18, 21, 33
// Reserva proposta (ver mic_placeholder.h):
//   15, 16, 17 -> microfone I2S MS4030 (SCK, WS, SD)
//   18, 21     -> 2 servos SG90 (futuro)
//   33         -> livre (botao/LED/teclado futuro)
#define PIN_EXT_1    15
#define PIN_EXT_2    16
#define PIN_EXT_3    17
#define PIN_EXT_4    18
#define PIN_EXT_5    21
#define PIN_EXT_6    33
