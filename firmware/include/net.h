#pragma once
#include <Arduino.h>
#include "face.h"

// State from the endpoint (GET {base}/state)
struct RemoteState {
  Expr expr = EX_IDLE;
  String text;
  uint32_t until = 0;   // epoch (s); 0 = no deadline

  // Optional config fields: flags say whether they came in this poll.
  // If a field is omitted, the firmware keeps the previous value
  // (starting from the defaults: accent #7C3AED, theme light, clock off).
  bool cfgAccent = false;
  bool cfgTheme = false;
  bool cfgClock = false;
  bool cfgView = false;   // optional config.view: "face" | "watch" | "balls"
  String view;
  uint32_t accent = 0x7C3AED;
  bool dark = false;
  bool clock = false;

  // Triggers a reaction once when "id" changes (it is not the reaction index).
  bool hasReaction = false;
  bool reactionOk = false;
  uint32_t reactionId = 0;
  Reaction reaction = RX_HAPPY;

  // Weekly usage ("usage" object in /state, since 0.5.0). pct < 0 = no data.
  bool hasUsage = false;
  float usagePct = -1.f;
  bool usageRefreshing = false;

  // Pending notification ("notify" object in /state, since 0.6.0). notifyId 0 = none.
  uint32_t notifyId = 0;
  String notifySource, notifyTitle, notifyText, notifyPriority;
  uint32_t notifyTtl = 20;  // s on screen
  int notifyPending = 0;
};

// Server response to the double tap (POST /tap event "usage_refresh")
enum UsageResult : uint8_t {
  UR_NONE = 0,
  UR_STARTED,        // request sent to the routine
  UR_RATE_LIMITED,   // requested less than 10 min ago (retryIn = seconds)
  UR_NOT_CONFIGURED, // webhook not configured on the page
  UR_FAILED          // no response / HTTP != 200
};

enum NetStatus : uint8_t {
  NET_CONNECTING,   // trying the saved Wi-Fi
  NET_PORTAL,       // configuration portal open (AP "Sunny-XXXX")
  NET_NO_URL,       // Wi-Fi ok, but endpoint URL not configured
  NET_ONLINE,       // last poll OK
  NET_OFFLINE       // no Wi-Fi or endpoint unreachable
};

namespace Net {
void begin();                 // loads NVS, starts WiFiManager (non-blocking) and the network task
void loop();                  // call from loop(): serves the portal
void startPortal();           // opens the portal on demand (long press)
NetStatus status();
String apName();
bool getState(RemoteState& out);  // copies the last valid state; false if none was ever received
void queueTap(int x, int y);      // POST {base}/tap in the background (failures ignored)
void queueUsageRefresh(int x, int y);  // POST /tap {"event":"usage_refresh"} (double tap)
// Result of the last usage request; true once per response.
bool takeUsageResult(UsageResult& r, uint32_t& retryIn);
// Acknowledges the notification (POST /notify/ack). reason: "tap" | "timeout" | "swipe".
void queueNotifyAck(uint32_t id, const char* reason);

// On-demand forecast (GET /weather), requested when the watch face is double-tapped.
struct WeatherInfo {
  bool ok = false;
  int temp = 0;
  bool hasMin = false;
  bool hasMax = false;
  int tempMin = 0;
  int tempMax = 0;
  char condition[16] = {0};
  char label[48] = {0};
  char place[32] = {0};
};
void queueWeather();
bool takeWeather(WeatherInfo& out);  // true once per response
bool otaActive();                 // downloading/writing new firmware
int otaProgress();                // 0..100
}
