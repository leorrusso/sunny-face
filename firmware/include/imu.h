#pragma once
#include <Arduino.h>

// QMI8658 (accelerometer) on the same I2C bus as the CST816S. Before 0.8.0 the chip
// was not initialized anywhere; only touch used GPIO6/GPIO7.
// The gyroscope stays off. Since 0.8.2 main keeps the accelerometer
// on (it costs much less than the backlight) so the screen can dim and wake
// when the board is moved. The balls screen keeps reading gravity.
namespace Imu {
bool begin();  // probes 0x6A and 0x6B and configures; leaves the sensor off
bool ok();
void setRun(bool on);  // turns only the accelerometer on/off; the gyroscope stays off
bool running();        // accelerometer currently on
// Gravity in the screen plane, in g. +gx pulls right, +gy pulls down.
// shaken fires once per shake. false = no new sample (keeps the last one).
bool gravity(float& gx, float& gy, bool& shaken);
// ax, ay, az in g, no dead zone. Updates the shake reference so
// it does not fire later on a stale sample, but does not report shaken:
// the balls only scatter when gravity() does the reading. false = off,
// still starting up, or the read failed.
bool accel(float& ax, float& ay, float& az);
// Last good sample from accel() or gravity(), without a new I2C read.
bool lastAccel(float& ax, float& ay, float& az);
}
