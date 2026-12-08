#pragma once
// ============================================================================
//  MS4030 MICROPHONE (I2S MEMS): PLACEHOLDER, NOT IMPLEMENTED YET
// ============================================================================
//  Nothing here initializes hardware. The file only documents the wiring and reserves
//  the pins for the next step (I2S capture + audio streaming).
//
//  Board SH1.0 connector: 6 free GPIOs = 15, 16, 17, 18, 21, 33
//  (+ power and GND on the same connector; check the physical order of the wires
//   against the Waveshare silkscreen/schematic before connecting).
//
//  Proposed wiring (standard I2S microphone, same scheme as the INMP441):
//
//     MS4030        ESP32-S3-Touch-LCD-1.28
//     ------        -----------------------
//     VDD   ------> 3V3   (NEVER 5 V / VSYS)
//     GND   ------> GND
//     SCK   ------> GPIO15   (BCLK, bit clock)
//     WS    ------> GPIO16   (LRCLK, channel select)
//     SD    ------> GPIO17   (microphone data -> ESP32)
//     L/R   ------> GND      (left channel; if the breakout has that pin)
//
//  Pin budget (there are only 6):
//     mic I2S   = 3 pins (15, 16, 17)
//     servos    = 1 pin per SG90 (signal) -> 18, 21, and 33 left
//     => mic + 2 servos + 1 free fit; mic + 2 servos + 6-key keypad do
//        NOT fit at the same time, unless the keypad is I2C (reusing
//        GPIO6/7 from touch) or USB. A speaker (MAX98357A) needs one more
//        data pin (BCLK/WS can be shared with the mic) -> it would use
//        GPIO33.
//     SG90 servos draw up to ~700 mA at peaks: power them from a separate 5 V supply
//     (common GND), never from the board 3V3.
//
//  Next step (when implementing):
//     - I2S driver (driver/i2s.h in core 2.x), 16 kHz, 32 bits -> 16 bits
//     - only stream while expression == "listening" or while a touch is held
// ============================================================================

#define MIC_I2S_SCK  15
#define MIC_I2S_WS   16
#define MIC_I2S_SD   17
#define MIC_SAMPLE_RATE 16000

namespace Mic {
// Does nothing for now; exists so main.cpp already has the entry point.
inline void begin() {}
inline bool available() { return false; }
}
