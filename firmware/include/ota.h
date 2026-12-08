#pragma once
#include <Arduino.h>

#ifndef SUNNY_FW_VERSION
#define SUNNY_FW_VERSION "0.0.0-dev"
#endif

// Over-the-air update ("pull" OTA) + bootloader rollback.
//
// Rollback: arduino-esp32 2.0.17 already ships with CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y
// (sdkconfig and prebuilt bootloader). After an OTA the new image boots as
// PENDING_VERIFY; if it reboots (crash, hang, watchdog, power loss) before
// being marked valid, the bootloader rolls back to the previous partition on its own.
// The firmware only marks it valid after the display has started AND a GET /state succeeded.
// If that does not happen within ROLLBACK_DEADLINE_MS, it requests the rollback itself.
namespace Ota {
void bootCheck();            // call in setup() before Net::begin()
void setDisplayReady();      // display initialized
void onPollOk();             // a GET /state succeeded -> validate the image if pending
void tick(bool portalOn);    // rollback deadline (call from the network task)
bool pendingVerify();
const char* version();
const char* partitionLabel();
String badVersion();         // version that was rolled back (does not retry on its own)
void setBadVersion(const String& v);
// Status to report to the server (POST /firmware/status). Returns false if there is nothing.
bool takeStatus(String& status, String& ver, String& detail);
void queueStatus(const char* status, const String& ver, const String& detail);
// Before rebooting into the new version: stores the target (to detect success/rollback later).
void rememberTarget(const String& ver);
// Compares "a.b.c" numerically. >0 if a > b.
int compareVersions(const String& a, const String& b);
}
