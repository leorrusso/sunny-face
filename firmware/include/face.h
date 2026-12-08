#pragma once
#include <Arduino.h>
#include "balls.h"
#include "display.h"

// Supported expressions (names match the endpoint JSON)
enum Expr : uint8_t {
  EX_IDLE = 0,
  EX_HAPPY,
  EX_THINKING,
  EX_LISTENING,
  EX_TALKING,
  EX_SLEEPING,
  EX_SAD,
  EX_COUNT
};

const char* exprName(Expr e);
// Accepts English names and pt-BR aliases ("feliz", "triste"...). Unknown -> EX_IDLE.
Expr exprFromName(const char* s);

// Local reactions (screen tap or config.reaction from the server).
// They are not part of "expression" in GET /state.
enum Reaction : uint8_t {
  RX_HAPPY = 0,
  RX_SURPRISED,
  RX_GIGGLE,
  RX_WINK,
  RX_HEARTS,
  RX_DIZZY,
  RX_TONGUE,
  RX_ANGRY,
  RX_YAWN,
  RX_COUNT
};

const char* reactionName(Reaction r);
// Accepts English and pt-BR. Unknown -> RX_COUNT (invalid).
Reaction reactionFromName(const char* s);

// Appearance from config (or firmware defaults).
struct FaceConfig {
  uint32_t accent = 0x7C3AED;  // accent color
  bool dark = false;           // theme: "dark" or "light"
  bool clock = false;          // HH:MM clock in idle with no caption
};

// Screens saved in NVS: face, watch, balls (0.8.0).
// Horizontal swipe toggles face <-> watch. Vertical swipe opens the balls.
// The forecast (0.7.0) is not a saved View: it is an overlay on top of the watch face.
enum View : uint8_t { VIEW_FACE = 0, VIEW_WATCH = 1, VIEW_BALLS = 2 };

// GET /weather conditions. The server sends the name; the pt-BR label comes along.
enum WeatherCond : uint8_t {
  WC_CLEAR = 0,
  WC_PARTLY,
  WC_CLOUDY,
  WC_FOG,
  WC_DRIZZLE,
  WC_RAIN,
  WC_SNOW,
  WC_STORM
};

enum WeatherPhase : uint8_t { WP_LOADING = 0, WP_OK, WP_ERROR };

// Notifications (since 0.6.0): the source defines the icon and color.
enum NotifySource : uint8_t { NS_GENERIC = 0, NS_EMAIL, NS_TEAMS, NS_GROKBOT };
enum NotifyPrio : uint8_t { NP_LOW = 0, NP_NORMAL, NP_HIGH };
NotifySource notifySourceFromName(const char* s);
NotifyPrio notifyPrioFromName(const char* s);

// Network indicator drawn on the watch face
enum WatchNet : uint8_t { WN_ONLINE = 0, WN_CONNECTING, WN_OFFLINE };

// Continuous face parameters. Everything is interpolated between expressions,
// so transitions are smooth. MIRRORED in tools/preview.py: if you
// change it here, change it there too.
struct FaceParams {
  float eyeW, eyeH, eyeY, eyeGap, radius;
  float lookX, lookY;
  float happy;   // 0..1  arc cutout (eyes "^ ^")
  float sad;     // px    eyelid tilt (outer corners drooping)
  float blush;   // 0..1  blush
  float mouth;   // -1 sad, 0 none, +1 smile
};

class Face {
 public:
  bool begin(LGFX* lcd);
  void setExpression(Expr e);
  Expr expression() const { return _expr; }
  void setCaption(const String& text);   // max ~40 characters, wraps to 2 lines
  void setOffline(bool off) { _offline = off; }
  void setConfig(const FaceConfig& cfg);
  void setProgress(int pct) { _progress = pct; }  // progress ring (OTA); -1 = hidden
  // Weekly usage ring at the edge of the face. pct < 0 = no ring. refreshing = pulses.
  // note: small text at the bottom ("" = shows "8%"), e.g. "atualizando uso...".
  void setUsage(float pct, bool refreshing, const String& note);
  const FaceConfig& config() const { return _cfg; }
  void startReaction(Reaction r, uint32_t nowMs);  // snaps in immediately (~1 frame)
  void cancelReaction();                           // goes back to interpolating the expression
  bool reacting(uint32_t nowMs) const { return _rxUntil != 0 && nowMs < _rxUntil; }
  void update(uint32_t nowMs);           // advances the animation
  void render(uint32_t nowMs);           // draws into the sprite and sends it to the screen
  // Sleep mode (0.8.2): closed eyes, slow breathing, zZz. Does not touch the
  // expression, the saved screen, or the reaction; waking returns to the normal render().
  void renderNap(uint32_t nowMs);

  // dir: +1 = new screen enters from the right (or from below, if vertical),
  // -1 = enters from the left (or from above), 0 = switch without animation.
  void setView(View v, int dir, uint32_t nowMs, bool vertical = false);
  View view() const { return _view; }
  void setWatchNet(WatchNet n) { _wnet = n; }

  // Notification screen (on top of the face and the watch face). ttlMs = how long it stays on screen.
  void showNotify(NotifySource src, NotifyPrio prio, const String& title, const String& text, uint32_t ttlMs,
                  int pending, uint32_t nowMs);
  void hideNotify(uint32_t nowMs);  // slides back to the face/watch
  bool notifyOn() const { return _nOn; }
  bool notifyExpired(uint32_t nowMs) const { return _nOn && nowMs - _nStart >= _nTtl; }

  // Forecast (0.7.0). Opens on top of the watch face; another tap or the timeout returns the watch face.
  void showWeather(uint32_t nowMs);
  void hideWeather(uint32_t nowMs);
  bool weatherOn() const { return _wOn; }
  bool weatherLoading() const { return _wOn && _wPhase == WP_LOADING; }
  bool weatherExpired(uint32_t nowMs) const;
  // The tap that opens it (and an immediate second tap) does not close it.
  bool weatherTapCloses(uint32_t nowMs) const;
  void setWeather(int temp, bool hasMin, int tmin, bool hasMax, int tmax, const char* condition,
                  const char* label, const char* place, uint32_t nowMs);
  void failWeather(uint32_t nowMs);

 private:
  void applyPalette();
  void drawEye(float cx, float cy, float w, float h, float r, int side, float open, float happy,
               float sad);
  void drawFace(uint32_t now);
  void drawWatch(uint32_t now);
  void drawMiniFace(int cy);
  void drawWifiGlyph(int x, int y);
  void present(uint32_t now);
  void drawHeart(float cx, float cy, float w, float h, uint32_t col);
  void drawMouth(uint32_t now);
  void drawOverlay(uint32_t now);
  void drawCaption();
  void drawClock();
  void drawOfflineIcon();
  void drawProgress();
  void drawUsage(uint32_t now, bool clockShown);
  void drawNotify(uint32_t now);
  void drawNotifyIcon(int cx, int cy, float r, uint32_t col);
  void drawWeather(uint32_t now);
  void drawWeatherChrome(uint32_t now);
  void drawWeatherIcon(int cx, int cy);
  void drawSunIcon(int cx, int cy, int r);
  void drawCloudIcon(int cx, int cy, int sc);
  void armWeather(uint32_t now, uint32_t spanMs);
  void ensureWeather(uint32_t now, uint32_t minLeftMs);
  void snapshotForSlide(int dir, uint32_t now);
  bool drawBalls(uint32_t now, bool force);

  LGFX* _lcd = nullptr;
  LGFX_Sprite _spr;
  Expr _expr = EX_IDLE;
  FaceParams _cur{}, _tgt{};
  FaceConfig _cfg{};
  String _caption, _lines[2], _watchLine;
  View _view = VIEW_FACE;
  WatchNet _wnet = WN_CONNECTING;
  LGFX_Sprite* _old = nullptr;  // copy of the last frame for the transition (PSRAM)
  bool _oldOk = false;
  uint32_t _slideStart = 0;
  int _slideDir = 0;
  bool _slideVert = false;
  bool _ballsHold = false;
  Balls _balls;
  bool _offline = false;
  int _progress = -1;
  float _usage = -1.f;
  bool _usageBusy = false;
  String _usageNote;
  uint32_t _lastMs = 0;
  uint32_t _nextBlink = 0, _blinkStart = 0;
  bool _doubleBlink = false;
  uint32_t _nextSaccade = 0;
  float _saccX = 0, _saccY = 0;
  float _open = 1.0f;

  Reaction _rx = RX_HAPPY;
  uint32_t _rxStart = 0, _rxUntil = 0;
  int _winkSide = 1;  // +1 right, -1 left (alternates)

  bool _nOn = false;
  NotifySource _nSrc = NS_GENERIC;
  NotifyPrio _nPrio = NP_NORMAL;
  uint32_t _nStart = 0, _nTtl = 20000;
  int _nPending = 1;
  String _nTitle[2], _nText[3];

  bool _wOn = false;
  WeatherPhase _wPhase = WP_LOADING;
  WeatherCond _wCond = WC_CLOUDY;
  int _wTemp = 0, _wMin = 0, _wMax = 0;
  bool _wHasMin = false, _wHasMax = false;
  String _wLabel, _wPlace;
  uint32_t _wOpened = 0, _wStart = 0, _wUntil = 0, _wSpan = 20000;

  uint32_t _bg = 0xFAF7F2;
  uint32_t _ink = 0x1E1B2E;
  uint32_t _accent = 0x7C3AED;
  uint32_t _soft = 0xDDD0FB;
  uint32_t _muted = 0x8A8698;
  uint32_t _tongue = 0xE85A7A;
};
