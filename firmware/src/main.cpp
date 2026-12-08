// Sunny: physical face (Waveshare ESP32-S3-Touch-LCD-1.28)
// Shows the expression sent by the server and reacts to touch.
#include <Arduino.h>
#include <time.h>
#include <Preferences.h>
#include "display.h"
#include "face.h"
#include "imu.h"
#include "net.h"
#include "mic_placeholder.h"
#include "ota.h"

static LGFX lcd;
static Face face;

static constexpr uint32_t FRAME_MS = 33;          // ~30 fps
static constexpr uint32_t LONG_PRESS_MS = 4000;   // holding for 4 s opens the portal

// 0.8.2: sleep mode. This is the delay without a touch (and without moving the board).
static constexpr uint32_t BACKLIGHT_IDLE_MS = 60000;
static constexpr uint8_t BL_ON = 200;             // awake brightness (pin 2 PWM)
static constexpr uint8_t BL_SLEEP = 18;           // sleeping brightness; 0 turns it off and pauses drawing
static constexpr uint32_t BL_FADE_MS = 720;       // smooth fade when falling asleep and waking up
static constexpr uint32_t NAP_FRAME_MS = 100;     // sleeping face, ~10 fps
static constexpr uint32_t BL_MOTION_MS = 120;     // accelerometer read period
static constexpr float BL_STILL_G = 0.06f;        // ~3°; table noise stays below
static constexpr float BL_MOTION_G = 0.25f;       // ~14° away from the resting pose
static constexpr float BL_MOTION_BURST_G = 0.50f; // a single jolt already counts
static constexpr uint8_t BL_MOTION_HITS = 2;      // consecutive reads above BL_MOTION_G
static constexpr uint8_t BL_SETTLE_N = 5;         // ~0.6 s in a pose that already counted as moving
static constexpr uint8_t BL_ADOPT_N = 67;         // ~8 s in a smaller deviation becomes the resting pose, without waking

static uint32_t touchStart = 0;
static bool touching = false, longFired = false;
static bool swallowTouch = false;  // touch that woke the screen: lasts until release, no action
static int touchX = 0, touchY = 0;
static uint8_t tapCycle = 0;

static FaceConfig liveCfg;  // sticky: starts from the defaults, only changes field by field
static uint32_t lastRxId = 0;
static bool seenRxId = false;

// ---- screens: face <-> watch (horizontal swipe); balls on vertical swipe --
// userView = what the user chose (saved in NVS), including the balls (0.8.0).
// peekUntil = face appears on top of the watch or the balls (message / reaction).
// Weather gesture (0.8.1): stationary DOUBLE TAP on the WATCH FACE. A single tap does not open it.
// Does not affect tapping the face (reaction), double-tapping the face (usage), tapping
// a notification (ack), or the horizontal swipe.
// Vertical swipe (face or watch) opens the balls; another swipe goes back.
// On the balls screen a tap does not react and does not send /tap. With the weather on screen,
// another tap (after 500 ms) or ~20 s returns to the watch face; a swipe only closes it.
static View userView = VIEW_FACE;
static uint32_t peekUntil = 0;
static String lastText;            // last server text already seen
static bool seenServerView = false;
static String lastServerView;      // config.view (optional): only applied when it changes
static int pendingDir = 0;         // direction of the next transition
static bool pendingVert = false;   // true = slide vertically (balls entering)
static View returnView = VIEW_WATCH;  // where the balls return to on a swipe

static constexpr uint32_t PEEK_MAX_MS = 15000;   // new message: face for up to 15 s
static constexpr uint32_t PEEK_MIN_MS = 4000;    // ... and at least 4 s (if the text disappears earlier)
static uint32_t peekStart = 0;

static void saveView(View v) {
  Preferences p;
  p.begin("sunny-ui", false);
  if (p.getUChar("view", 255) != (uint8_t)v) p.putUChar("view", (uint8_t)v);
  p.end();
}

static View loadView() {
  Preferences p;
  View v = VIEW_FACE;
  if (p.begin("sunny-ui", true)) {
    uint8_t n = p.getUChar("view", 0);
    if (n == VIEW_WATCH) v = VIEW_WATCH;
    else if (n == VIEW_BALLS) v = VIEW_BALLS;
    p.end();
  }
  return v;
}

static const char* viewName(View v) {
  if (v == VIEW_WATCH) return "watch";
  if (v == VIEW_BALLS) return "balls";
  return "face";
}

static bool peeking(uint32_t now) { return peekUntil && (int32_t)(peekUntil - now) > 0; }

// ---- touch -----------------------------------------------------------------
// Gesture: tracks the start/end of the finger (> 60 px on the dominant axis, < 900 ms).
// Horizontal toggles face/watch; vertical opens or closes the balls.
// Reinforcement: CST816S register (0x01 up, 0x02 down, 0x03 left, 0x04 right).
// The tap reaction only fires once it is clear that it is NOT a swipe.
static constexpr int SWIPE_MIN_DX = 60;
static constexpr int SWIPE_ARM_DX = 25;    // when the gesture register confirms
static constexpr uint32_t SWIPE_MAX_MS = 900;
static constexpr int STILL_PX = 14;         // up to here it is still "still"
static constexpr uint32_t HOLD_REACT_MS = 220;

// Double tap (0.5.0): 2nd tap starting within 400 ms of releasing the 1st, close to it,
// asks the server for a new weekly usage reading. The 1st tap reacts normally
// (no delay); the 2nd does not react: it becomes the usage request.
static constexpr uint32_t DOUBLE_TAP_MS = 400;
static constexpr int DOUBLE_TAP_PX = 60;
static uint32_t lastTapUp = 0;
static int lastTapX = 0, lastTapY = 0;
static View lastTapView = VIEW_FACE;
static bool dblCandidate = false;

// usage request feedback
static uint32_t usageAskedAt = 0;     // double tap done, waiting for the response
static String usageMsg;               // short message ("tente em 7 min")
static uint32_t usageMsgUntil = 0;

// Forecast: requested only when the screen opens. The response arrives in the network task.
static bool weatherWait = false;
static uint32_t weatherWaitSince = 0;

static void openWeather(uint32_t now) {
  face.showWeather(now);
  lastTapUp = 0;
  if (Net::status() == NET_ONLINE && !Net::otaActive()) {
    weatherWait = true;
    weatherWaitSince = now ? now : 1;
    Net::queueWeather();
    Serial.println("[ui] double tap on watch -> weather");
  } else {
    weatherWait = false;
    face.failWeather(now);
    Serial.println("[ui] weather without network");
  }
}

// ---- notifications (0.6.0) ---------------------------------------------------
// The server sends the 1st pending one in /state ("notify"). Shown for ttl_s; a tap
// (or swipe) closes it earlier. Both cases send POST /notify/ack.
static uint32_t notifShownId = 0;
static uint32_t ackedIds[6] = {0};
static uint8_t ackedPos = 0;

static bool recentlyAcked(uint32_t id) {
  for (uint32_t a : ackedIds)
    if (a == id) return true;
  return false;
}

static void dismissNotify(const char* reason, uint32_t now) {
  if (!notifShownId) return;
  Net::queueNotifyAck(notifShownId, reason);
  ackedIds[ackedPos] = notifShownId;
  ackedPos = (ackedPos + 1) % 6;
  Serial.printf("[notify] #%lu closed (%s)\n", (unsigned long)notifShownId, reason);
  notifShownId = 0;
  face.hideNotify(now);
}

static int startX = 0, startY = 0, maxMove = 0;
static bool reacted = false;
static uint8_t gestStart = 0, gestSeen = 0;
static bool gestChanged = false;

static uint8_t readGesture() {
  uint8_t reg = 0x01, g = 0;
  if (!lgfx::i2c::transactionWriteRead(0, 0x15, &reg, 1, &g, 1, 400000).has_value()) return 0;
  return g;
}

static bool touchAllowed() { return Net::status() != NET_PORTAL && !Net::otaActive(); }

static void doTapReaction(uint32_t now) {
  if (face.notifyOn() || face.weatherOn()) return;
  if (face.view() != VIEW_FACE || !touchAllowed()) return;  // watch face: tap does not react
  face.startReaction((Reaction)(tapCycle % RX_COUNT), now);
  tapCycle = (uint8_t)((tapCycle + 1) % RX_COUNT);
  face.update(now);
  face.render(now);
}

// ---- sleep mode (0.8.2) ------------------------------------------------------
// After BACKLIGHT_IDLE_MS without a touch and without moving the board, the pin 2 PWM
// goes down to BL_SLEEP and the screen shows the sleeping face (closed eyes,
// slow breathing, zZz). BL_SLEEP == 0 turns it off completely and pauses drawing.
// Waking (a touch that does not become a gesture, a new notify, or the accelerometer) restores
// the brightness to BL_ON and the screen that was showing (watch, face, balls).
// Polling, OTA, and NTP keep running in the network task in both cases.
//
// The gyroscope stays off. The accelerometer (±4 g, 62 Hz) stays on
// as long as the chip responds: tens of µA and one read every 120 ms, little
// compared to the LED. On the balls screen gravity() does the reading; here that sample
// is only reused. Without the chip, moving the board does not wake it.
static bool blAsleep = false;
static bool blForceFrame = false;
static uint32_t lastActivity = 0;
static uint32_t blT0 = 0;
static uint8_t blCur = BL_ON, blFrom = BL_ON, blTo = BL_ON;
static uint32_t motLast = 0;
static float motAx = 0, motAy = 0, motAz = 0;
static float motPx = 0, motPy = 0, motPz = 0;
static bool motHave = false;
static uint8_t motHits = 0, motSettle = 0;

static bool ballsSampling() {
  return !blAsleep && face.view() == VIEW_BALLS && !face.notifyOn() && !face.weatherOn();
}

static void blSetTarget(uint8_t to, uint32_t now) {
  if (to == blTo) return;
  blFrom = blCur;
  blTo = to;
  blT0 = now;
}

static void blFade(uint32_t now) {
  if (blCur == blTo) return;
  uint32_t dt = now - blT0;
  uint8_t next;
  if (dt >= BL_FADE_MS) {
    next = blTo;
  } else {
    int span = (int)blTo - (int)blFrom;
    int v = (int)blFrom + span * (int)dt / (int)BL_FADE_MS;
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    next = (uint8_t)v;
  }
  if (next == blCur) return;
  blCur = next;
  lcd.setBrightness(blCur);
}

static bool blBlank() { return blAsleep && BL_SLEEP == 0; }

static void blWake(uint32_t now, const char* why) {
  lastActivity = now;
  if (!blAsleep && blTo == BL_ON) return;
  blAsleep = false;
  blForceFrame = true;  // draw the real screen right away, without waiting for the frame
  blSetTarget(BL_ON, now);
  Serial.printf("[bl] woke up (%s)\n", why);
}

static void blSleep(uint32_t now) {
  if (blAsleep) return;
  blAsleep = true;
  blSetTarget(BL_SLEEP, now);
  Serial.println(BL_SLEEP ? "[bl] fell asleep" : "[bl] turned off");
}

// true = moved enough to count as activity (postpone or wake).
// The resting pose sticks through the noise. Away from it, the tilt accumulates: a
// slow pickup also passes BL_MOTION_G. Only a truly still pose
// becomes the new resting pose (quickly if it already counted as moving, slowly if it was little).
static bool blPollMotion(uint32_t now) {
  if (!Imu::ok()) return false;
  if (!Imu::running()) {
    Imu::setRun(true);
    return false;
  }
  if (motLast && (uint32_t)(now - motLast) < BL_MOTION_MS) return false;

  float ax, ay, az;
  if (ballsSampling()) {
    // gravity() of the balls screen already read in this frame (or the previous one).
    if (!Imu::lastAccel(ax, ay, az)) return false;
  } else if (!Imu::accel(ax, ay, az)) {
    return false;
  }
  motLast = now;

  float mag2 = ax * ax + ay * ay + az * az;
  if (mag2 < 0.25f) return false;  // sensor just turned on, no gravity yet

  if (!motHave) {
    motAx = motPx = ax;
    motAy = motPy = ay;
    motAz = motPz = az;
    motHave = true;
    motHits = 0;
    motSettle = 0;
    return false;
  }

  float dx = ax - motAx, dy = ay - motAy, dz = az - motAz;
  float d2 = dx * dx + dy * dy + dz * dz;
  float vx = ax - motPx, vy = ay - motPy, vz = az - motPz;
  float v2 = vx * vx + vy * vy + vz * vz;
  motPx = ax;
  motPy = ay;
  motPz = az;

  if (d2 < BL_STILL_G * BL_STILL_G) {
    motAx = ax;
    motAy = ay;
    motAz = az;
    motHits = 0;
    motSettle = 0;
    return false;
  }

  bool moved = false;
  if (d2 >= BL_MOTION_BURST_G * BL_MOTION_BURST_G) {
    moved = true;
  } else if (d2 >= BL_MOTION_G * BL_MOTION_G) {
    if (motHits < 255) motHits++;
    if (motHits >= BL_MOTION_HITS) moved = true;
  } else {
    motHits = 0;
  }

  // The long counter (small deviation) must not reset the pose at the same
  // moment the tilt has just passed the threshold.
  if (d2 >= BL_MOTION_G * BL_MOTION_G && motSettle > BL_SETTLE_N) motSettle = 0;

  if (v2 < BL_STILL_G * BL_STILL_G) {
    // Pose that already counts as "moving": adopt quickly, otherwise the light will not sleep in your hand.
    // Smaller deviation: only adopt after a long time, so a slow pickup
    // can still pass BL_MOTION_G and count.
    uint8_t need = (d2 >= BL_MOTION_G * BL_MOTION_G) ? BL_SETTLE_N : BL_ADOPT_N;
    if (++motSettle >= need) {
      motAx = ax;
      motAy = ay;
      motAz = az;
      motHits = 0;
      motSettle = 0;
    }
  } else {
    motSettle = 0;
  }
  return moved;
}

static void blBegin(uint32_t now) {
  lastActivity = now;
  blCur = blFrom = blTo = BL_ON;
  blAsleep = false;
  lcd.setBrightness(BL_ON);
}

// dx/dy: the axis that is not the gesture is set to 0. Horizontal keeps toggling face and
// watch. Vertical (and any swipe with the balls on screen) enters or leaves them.
static void onSwipe(int dx, int dy, uint32_t now) {
  if (!touchAllowed()) return;
  if (face.notifyOn()) {  // swiping also closes the notification (without switching screens)
    dismissNotify("swipe", now);
    return;
  }
  if (face.weatherOn()) {  // closes the forecast and stays on the screen below (the watch face)
    face.hideWeather(now);
    weatherWait = false;
    Serial.println("[ui] swipe closes weather");
    return;
  }
  View shown = face.view();
  bool vertical = dy != 0 && dx == 0;
  if (shown == VIEW_BALLS || vertical) {
    if (shown == VIEW_BALLS) {
      userView = returnView == VIEW_WATCH ? VIEW_WATCH : VIEW_FACE;
    } else {
      returnView = shown;
      userView = VIEW_BALLS;
    }
    peekUntil = 0;
    pendingVert = vertical;
    if (vertical) pendingDir = dy < 0 ? +1 : -1;  // finger up -> screen enters from below
    else pendingDir = dx < 0 ? +1 : -1;
    face.cancelReaction();
    saveView(userView);
    Serial.printf("[ui] arrasto -> %s\n", viewName(userView));
    return;
  }
  userView = (shown == VIEW_FACE) ? VIEW_WATCH : VIEW_FACE;
  peekUntil = 0;
  pendingVert = false;
  pendingDir = dx < 0 ? +1 : -1;  // swiped left -> new screen enters from the right
  face.cancelReaction();
  saveView(userView);
  Serial.printf("[ui] arrasto dx=%d -> %s\n", dx, viewName(userView));
}

static void handleTouch(uint32_t now) {
  lgfx::touch_point_t tp;
  bool down = lcd.getTouch(&tp) > 0;
  // Sleep mode (or off, if BL_SLEEP is 0): this contact only wakes.
  // No reaction, no /tap, does not open the weather, does not acknowledge notify, and does not
  // count as a swipe.
  if (blAsleep) {
    if (down) {
      swallowTouch = true;
      touching = false;
      dblCandidate = false;
      lastTapUp = 0;
      blWake(now, "touch");
    }
    return;
  }
  if (swallowTouch) {
    if (down) {
      lastActivity = now;  // finger still down: do not dim in the middle of the touch
      return;
    }
    swallowTouch = false;
    touching = false;
    dblCandidate = false;
    return;
  }
  if (down) lastActivity = now;
  if (down) {
    if (!touching) {
      touching = true;
      longFired = false;
      reacted = false;
      touchStart = now;
      startX = tp.x;
      startY = tp.y;
      maxMove = 0;
      gestStart = gestSeen = readGesture();
      gestChanged = false;
      dblCandidate = lastTapUp && lastTapView == VIEW_FACE && (now - lastTapUp) <= DOUBLE_TAP_MS &&
                     abs(startX - lastTapX) <= DOUBLE_TAP_PX && abs(startY - lastTapY) <= DOUBLE_TAP_PX &&
                     face.view() == VIEW_FACE && touchAllowed() && !face.notifyOn() && !face.weatherOn();
    } else {
      uint8_t g = readGesture();
      if (g != gestStart) gestChanged = true;
      if (g) gestSeen = g;
    }
    touchX = tp.x;
    touchY = tp.y;
    int mv = max(abs(touchX - startX), abs(touchY - startY));
    if (mv > maxMove) maxMove = mv;
    // holding still: reacts as before (without waiting for release)
    // (2nd tap of a possible double: only reacts if held longer, then it is no longer a double)
    if (dblCandidate && now - touchStart >= 500) dblCandidate = false;
    if (!reacted && !dblCandidate && maxMove <= STILL_PX && now - touchStart >= HOLD_REACT_MS) {
      reacted = true;
      doTapReaction(now);
    }
    if (!longFired && maxMove <= STILL_PX * 2 && now - touchStart >= LONG_PRESS_MS && !Net::otaActive()) {
      longFired = true;
      face.cancelReaction();
      if (face.weatherOn()) {
        face.hideWeather(now);
        weatherWait = false;
      }
      Net::startPortal();
    }
  } else if (touching) {
    touching = false;
    uint8_t g = readGesture();
    if (g != gestStart) gestChanged = true;
    if (g) gestSeen = g;
    uint32_t dur = now - touchStart;
    int dx = touchX - startX, dy = touchY - startY;
    bool horiz = abs(dx) > abs(dy) * 3 / 2;
    bool vert = abs(dy) > abs(dx) * 3 / 2;
    bool gestLR = (gestSeen == 0x03 || gestSeen == 0x04) && gestChanged;
    bool gestUD = (gestSeen == 0x01 || gestSeen == 0x02) && gestChanged;  // CST816S: up / down
    bool swipeH = !longFired && dur < SWIPE_MAX_MS &&
                  ((abs(dx) >= SWIPE_MIN_DX && horiz) || (gestLR && abs(dx) >= SWIPE_ARM_DX && horiz));
    bool swipeV = !longFired && dur < SWIPE_MAX_MS &&
                  ((abs(dy) >= SWIPE_MIN_DX && vert) || (gestUD && abs(dy) >= SWIPE_ARM_DX && vert));
    if (swipeH || swipeV) {
      if (reacted) face.cancelReaction();  // (rare) held still and then swiped
      if (swipeH) onSwipe(dx != 0 ? dx : (gestSeen == 0x03 ? -1 : 1), 0, now);
      else onSwipe(0, dy != 0 ? dy : (gestSeen == 0x01 ? -1 : 1), now);
    } else if (!longFired && dur < 800 && maxMove <= STILL_PX * 2) {
      // short tap: with a notification on screen = close (ack); otherwise reacts and notifies the server
      if (face.notifyOn()) {
        dismissNotify("tap", now);
        lastTapUp = 0;
      } else if (face.weatherOn()) {
        if (face.weatherTapCloses(now)) {
          face.hideWeather(now);
          weatherWait = false;
          Serial.println("[ui] tap -> closes weather");
        }
        lastTapUp = 0;
      } else if (face.view() == VIEW_WATCH && touchAllowed()) {
        // 0.8.1: a single tap on the watch face does not open the weather (it got mixed up with other gestures).
        bool second = lastTapUp && lastTapView == VIEW_WATCH && (now - lastTapUp) <= DOUBLE_TAP_MS &&
                      abs(touchX - lastTapX) <= DOUBLE_TAP_PX && abs(touchY - lastTapY) <= DOUBLE_TAP_PX;
        if (second) {
          lastTapUp = 0;
          openWeather(now);
        } else {
          lastTapUp = now;
          lastTapX = touchX;
          lastTapY = touchY;
          lastTapView = VIEW_WATCH;
        }
      } else if (face.view() == VIEW_BALLS) {
        lastTapUp = 0;  // tap on the balls does not react and does not send /tap
      } else if (face.view() == VIEW_FACE && touchAllowed()) {
        if (dblCandidate && !reacted) {
          lastTapUp = 0;  // a triple tap does not become two double taps
          usageAskedAt = now ? now : 1;
          usageMsgUntil = 0;
          Net::queueUsageRefresh(touchX, touchY);
          Serial.println("[ui] double tap -> refresh usage");
        } else {
          if (!reacted) doTapReaction(now);
          Net::queueTap(touchX, touchY);
          lastTapUp = now;
          lastTapX = touchX;
          lastTapY = touchY;
          lastTapView = VIEW_FACE;
        }
      }
    } else {
      lastTapUp = 0;
    }
    dblCandidate = false;
  }
}

void setup() {
  Serial.begin(115200);
  Ota::bootCheck();
  randomSeed(esp_random());
  lcd.init();
  lcd.setRotation(0);
  blBegin(millis());
  lcd.fillScreen(0xFAF7F2u);
  if (!face.begin(&lcd)) {
    lcd.setTextColor(TFT_RED);
    lcd.drawString("sem memoria p/ sprite", 40, 110);
    for (;;) delay(1000);
  }
  userView = loadView();
  returnView = userView == VIEW_BALLS ? VIEW_WATCH : userView;
#ifdef SUNNY_QEMU
  userView = VIEW_WATCH;  // QEMU test: starts on the watch face
  returnView = VIEW_WATCH;
#endif
  face.setView(userView, 0, millis());
  Ota::setDisplayReady();
  Mic::begin();  // placeholder, does nothing yet
  Net::begin();
  lastActivity = millis();  // autoConnect may have blocked; the minute starts now
}

void loop() {
  static uint32_t lastFrame = 0;
  uint32_t now = millis();
  Net::loop();
  handleTouch(now);
  if (blPollMotion(now)) {
    if (blAsleep) blWake(now, "motion");
    else lastActivity = now;  // tilting or picking up: do not dim in the middle
  }
  blFade(now);

  uint32_t gap = (blAsleep && BL_SLEEP > 0) ? NAP_FRAME_MS : FRAME_MS;
  if (!blForceFrame && (uint32_t)(now - lastFrame) < gap) {
    // Fully off (BL_SLEEP == 0): eases the CPU. During the fade and sleep the step
    // stays short so the PWM is smooth and touch/IMU do not wait for the frame.
    delay(blBlank() && blCur == 0 ? 8 : (blAsleep ? 4 : 1));
    return;
  }
  blForceFrame = false;
  lastFrame = now;

  // 1) decide expression + caption
  Expr expr = EX_IDLE;
  String caption;
  NetStatus ns = Net::status();
  RemoteState rs;
  bool offline = false;

  if (Net::otaActive()) ns = NET_CONNECTING;  // drawn below
  switch (ns) {
    case NET_PORTAL:
      caption = "Wi-Fi: conecte em " + Net::apName();
      expr = EX_LISTENING;
      face.cancelReaction();
      break;
    case NET_NO_URL:
      caption = "Falta a URL. Segure 4s p/ configurar";
      offline = true;
      break;
    case NET_OFFLINE:
      offline = true;
      break;
    case NET_CONNECTING:
      break;
    case NET_ONLINE:
      if (Net::getState(rs)) {
        time_t t = time(nullptr);
        bool expired = rs.until && t > 1700000000 && (uint32_t)t >= rs.until;
        if (!expired) {
          expr = rs.expr;
          caption = rs.text;
        }
        // new message while on the watch face -> shows the face for a bit
        if (caption.length() && caption != lastText && userView != VIEW_FACE) {
          peekStart = now;
          peekUntil = now + PEEK_MAX_MS;
          pendingDir = -1;
        }
        lastText = caption;
        if (rs.cfgView) {
          if (seenServerView && rs.view != lastServerView) {
            View v = rs.view == "watch" ? VIEW_WATCH : rs.view == "balls" ? VIEW_BALLS : VIEW_FACE;
            if (v != userView) {
              userView = v;
              if (v != VIEW_BALLS) returnView = v;
              peekUntil = 0;
              pendingVert = false;
              pendingDir = v == VIEW_FACE ? -1 : +1;
              saveView(userView);
            }
          }
          lastServerView = rs.view;
          seenServerView = true;
        }
        if (rs.cfgAccent) liveCfg.accent = rs.accent;
        if (rs.cfgTheme) liveCfg.dark = rs.dark;
        if (rs.cfgClock) liveCfg.clock = rs.clock;
        face.setConfig(liveCfg);
        if (rs.hasReaction) {
          // The first id seen is only recorded (avoids repeating the last reaction at boot).
          if (seenRxId && rs.reactionId != lastRxId && rs.reactionOk) {
            face.startReaction(rs.reaction, now);
            if (userView != VIEW_FACE) {  // remote reaction appears on the face and returns
              uint32_t until = now + 2800;
              if (!peeking(now) || (int32_t)(until - peekUntil) > 0) {
                if (!peeking(now)) peekStart = now;
                peekUntil = until;
              }
              pendingDir = -1;
            }
          }
          lastRxId = rs.reactionId;
          seenRxId = true;
        }
      }
      break;
  }
  // The local reaction is drawn by Face and is not overwritten by the poll.

  if (Net::otaActive()) {
    int pct = Net::otaProgress();
    expr = EX_THINKING;
    caption = "Atualizando... " + String(pct) + "%";
    offline = false;
    face.cancelReaction();
    face.setProgress(pct);
  } else {
    face.setProgress(-1);
  }

  face.setExpression(expr);
  face.setCaption(caption);
  face.setOffline(offline);

  // weekly usage ring (face only; hidden without server data)
  {
    UsageResult ur;
    uint32_t retry = 0;
    if (Net::takeUsageResult(ur, retry)) {
      usageAskedAt = 0;
      usageMsg = "";
      if (ur == UR_RATE_LIMITED) {
        uint32_t m = (retry + 59) / 60;
        usageMsg = m > 1 ? "uso: tente em " + String(m) + " min" : "uso: tente em 1 min";
      } else if (ur == UR_NOT_CONFIGURED) {
        usageMsg = "uso: falta o webhook";
      } else if (ur == UR_FAILED) {
        usageMsg = "uso: sem resposta";
      }
      usageMsgUntil = usageMsg.length() ? now + 3500 : 0;
    }
    if (usageAskedAt && now - usageAskedAt > 8000) usageAskedAt = 0;
    if (usageMsgUntil && (int32_t)(usageMsgUntil - now) <= 0) { usageMsgUntil = 0; usageMsg = ""; }
    bool haveU = ns == NET_ONLINE && rs.hasUsage;
    float pct = haveU ? rs.usagePct : -1.f;
    bool busy = usageAskedAt || (haveU && rs.usageRefreshing);
    String note = usageMsg.length() ? usageMsg : (busy ? String("atualizando uso...") : String());
    if (ns != NET_ONLINE) { pct = -1.f; busy = false; note = ""; }
    face.setUsage(pct, busy, note);
  }

  // notification: shows the pending one from the server (never during portal/OTA/missing URL)
  {
    bool blocked = Net::otaActive() || ns == NET_PORTAL || ns == NET_NO_URL;
    if (face.notifyOn() && (blocked || face.notifyExpired(now))) {
      if (blocked) {  // does not acknowledge: it shows up again later
        notifShownId = 0;
        face.hideNotify(now);
      } else {
        dismissNotify("timeout", now);
      }
    } else if (!blocked && ns == NET_ONLINE && rs.notifyId && rs.notifyId != notifShownId &&
               !recentlyAcked(rs.notifyId) && !face.notifyOn()) {
      notifShownId = rs.notifyId;
      if (face.weatherOn()) {
        face.hideWeather(now);
        weatherWait = false;
      }
      face.showNotify(notifySourceFromName(rs.notifySource.c_str()), notifyPrioFromName(rs.notifyPriority.c_str()),
                      rs.notifyTitle, rs.notifyText, rs.notifyTtl * 1000UL, rs.notifyPending, now);
      blWake(now, "notify");  // wakes, or restarts the 15 s to give time to read
      Serial.printf("[notify] #%lu %s: %s\n", (unsigned long)rs.notifyId, rs.notifySource.c_str(),
                    rs.notifyTitle.c_str());
    }
  }

  // forecast: result of GET /weather, gives up if it takes too long, closes by itself
  {
    Net::WeatherInfo wi;
    if (Net::takeWeather(wi)) {
      weatherWait = false;
      if (face.weatherOn()) {
        if (wi.ok)
          face.setWeather(wi.temp, wi.hasMin, wi.tempMin, wi.hasMax, wi.tempMax, wi.condition, wi.label,
                          wi.place, now);
        else
          face.failWeather(now);
      }
    }
    bool blocked = Net::otaActive() || ns == NET_PORTAL || ns == NET_NO_URL;
    if (blocked && face.weatherOn()) {
      face.hideWeather(now);
      weatherWait = false;
    } else if (face.weatherOn() && weatherWait && weatherWaitSince && now - weatherWaitSince > 10000) {
      weatherWait = false;
      face.failWeather(now);
    } else if (face.weatherOn() && face.weatherExpired(now)) {
      face.hideWeather(now);
      weatherWait = false;
    }
  }

  // 2) which screen to show
  if (peeking(now) && !caption.length() && !face.reacting(now) && now - peekStart >= PEEK_MIN_MS)
    peekUntil = 0;  // message gone: back to the watch face
  if (peekUntil && !peeking(now)) peekUntil = 0;
  bool forceFace = Net::otaActive() || ns == NET_PORTAL || ns == NET_NO_URL;
  View want = (!forceFace && !peeking(now)) ? userView : VIEW_FACE;
  if (want != face.view()) {
    int dir = pendingDir ? pendingDir : (want == VIEW_FACE ? -1 : +1);
    bool vert = pendingVert && !forceFace;
    face.setView(want, forceFace ? 0 : dir, now, vert);
    pendingDir = 0;
    pendingVert = false;
  }
  face.setWatchNet(ns == NET_ONLINE ? WN_ONLINE : ns == NET_CONNECTING ? WN_CONNECTING : WN_OFFLINE);

  // The portal, "Falta a URL", and OTA stay at normal brightness: they are the working screen.
  if (forceFace && blAsleep) blWake(now, "status");
  else if (!blAsleep && !forceFace && !touching && !swallowTouch &&
           (uint32_t)(now - lastActivity) >= BACKLIGHT_IDLE_MS)
    blSleep(now);

  // 3) animate and draw (full sprite -> no flicker).
  // BL_SLEEP == 0: does not draw; the panel keeps the last frame. Polling, OTA, and
  // NTP already ran. With sleep brightness, the sleeping face runs at ~10 fps and the
  // real screen (watch, face, balls) returns on waking, already up to date.
  if (blBlank()) return;
  if (blAsleep) {
    face.renderNap(now);
    return;
  }
  blForceFrame = false;
  face.update(now);
  face.render(now);
}
