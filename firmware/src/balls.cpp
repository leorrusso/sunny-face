#include "balls.h"
#include "imu.h"
#include <math.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>

// World in pixels. The clock sits in a disk at the center; the balls bounce off it
// and off the round edge, so at rest they frame the time.
static constexpr float CX = 120.f;
static constexpr float WALL_R = 110.f;
static constexpr float HUB_R = 42.f;
static constexpr float G_PX = 1400.f;   // px/s^2 per 1 g: a slight tilt already rolls them
static constexpr float DAMP = 0.95f;    // 1/s; they slide toward the low side
static constexpr float E_HIT = 0.62f;
static constexpr float MAX_V = 720.f;
static constexpr int SUB = 3;
static constexpr float SLEEP_V = 8.f;   // px/s
static constexpr float WAKE_G = 0.02f;  // ~1° change in the vector wakes them immediately
static constexpr int SLEEP_FRAMES = 6;  // ~200 ms really still

// The first color follows the theme accent; the others already exist in the UI
// (usage ring amber, tongue pink) or are saturated enough
// to show up in both light and dark themes.
static const uint32_t kFixed[] = {0xF59E0B, 0xE85A7A, 0x14B8C7, 0x34C759, 0x5B8DEF, 0xF97316};

static inline uint32_t lerpC(uint32_t a, uint32_t b, float t) {
  t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
  int r = ((a >> 16) & 255) + (int)((((b >> 16) & 255) - (int)((a >> 16) & 255)) * t);
  int g = ((a >> 8) & 255) + (int)((((b >> 8) & 255) - (int)((a >> 8) & 255)) * t);
  int bl = (a & 255) + (int)(((b & 255) - (int)(a & 255)) * t);
  return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }

void Balls::begin() {
  Imu::begin();
  reset();
}

void Balls::reset() {
  static const float kR[N] = {12.f, 8.f, 10.f, 7.5f, 9.f, 8.5f, 11.f};
  for (int i = 0; i < N; i++) {
    float a = (i + 0.5f) * 6.2831853f / N;
    float ring = HUB_R + 16.f + kR[i];
    _b[i].x = CX + cosf(a) * ring;
    _b[i].y = CX + sinf(a) * ring;
    _b[i].vx = _b[i].vy = 0;
    _b[i].r = kR[i];
  }
  _asleep = false;
  _painted = false;
  _haveG = false;
  _still = 0;
  _fgx = _fgy = 0;
  _sig = -2;
}

void Balls::setActive(bool on) {
  if (on == _on) return;
  _on = on;
  // 0.8.2: main keeps the accelerometer on (the dimmed screen wakes with it).
  // Turning it off here would reset the shake reference in the middle of a read.
  if (on) {
    _lastMs = 0;
    _asleep = false;
    _haveG = false;
    _painted = false;
    _still = 0;
    _fgx = _fgy = 0;
  }
}

void Balls::scatter() {
  for (int i = 0; i < N; i++) {
    Ball& b = _b[i];
    float dx = b.x - CX, dy = b.y - CX;
    float d = sqrtf(dx * dx + dy * dy);
    float nx = d > 1.f ? dx / d : 1.f;
    float ny = d > 1.f ? dy / d : 0.f;
    float j = (random(-80, 81)) * 0.01f;
    float c = cosf(j), s = sinf(j);
    float ox = nx * c - ny * s;
    float oy = nx * s + ny * c;
    float sp = 240.f + random(0, 200);
    b.vx = ox * sp;
    b.vy = oy * sp;
  }
  _asleep = false;
}

void Balls::collidePair(Ball& a, Ball& b) {
  float dx = b.x - a.x, dy = b.y - a.y;
  float minD = a.r + b.r;
  float d2 = dx * dx + dy * dy;
  if (d2 >= minD * minD || d2 < 0.25f) return;
  float d = sqrtf(d2);
  float nx = dx / d, ny = dy / d;
  float invA = 1.f / (a.r * a.r);
  float invB = 1.f / (b.r * b.r);
  float inv = invA + invB;
  float corr = (minD - d) / inv;
  a.x -= nx * corr * invA;
  a.y -= ny * corr * invA;
  b.x += nx * corr * invB;
  b.y += ny * corr * invB;
  float approach = (a.vx - b.vx) * nx + (a.vy - b.vy) * ny;
  if (approach <= 0.f) return;
  float e = approach > 28.f ? E_HIT : (approach > 10.f ? 0.28f : 0.f);
  float j = (1.f + e) * approach / inv;
  a.vx -= j * invA * nx;
  a.vy -= j * invA * ny;
  b.vx += j * invB * nx;
  b.vy += j * invB * ny;
}

void Balls::collideWall(Ball& b) {
  float dx = b.x - CX, dy = b.y - CX;
  float d = sqrtf(dx * dx + dy * dy);
  float limit = WALL_R - b.r;
  if (d > limit && d > 0.5f) {
    float nx = dx / d, ny = dy / d;
    b.x = CX + nx * limit;
    b.y = CX + ny * limit;
    float vn = b.vx * nx + b.vy * ny;
    if (vn > 0.f) {
      float e = vn > 28.f ? E_HIT : (vn > 10.f ? 0.28f : 0.f);
      b.vx -= (1.f + e) * vn * nx;
      b.vy -= (1.f + e) * vn * ny;
    }
    float tx = -ny, ty = nx;
    float vt = b.vx * tx + b.vy * ty;
    b.vx -= tx * vt * 0.035f;
    b.vy -= ty * vt * 0.035f;
  }
  d = sqrtf((b.x - CX) * (b.x - CX) + (b.y - CX) * (b.y - CX));
  float minD = HUB_R + b.r;
  if (d < minD) {
    float nx, ny;
    if (d < 0.5f) {
      nx = 1.f;
      ny = 0.f;
    } else {
      nx = (b.x - CX) / d;
      ny = (b.y - CX) / d;
    }
    b.x = CX + nx * minD;
    b.y = CX + ny * minD;
    float vn = b.vx * nx + b.vy * ny;
    if (vn < 0.f) {
      float e = -vn > 28.f ? E_HIT : (-vn > 10.f ? 0.28f : 0.f);
      b.vx -= (1.f + e) * vn * nx;
      b.vy -= (1.f + e) * vn * ny;
    }
  }
}

void Balls::simulate() {
  uint32_t now = millis();
  float dt = _lastMs ? (now - _lastMs) / 1000.f : 0.016f;
  _lastMs = now;
  dt = clampf(dt, 0.001f, 0.05f);

  // Reads the IMU every frame, even while asleep: waking must not wait for the filter.
  float rgx = _fgx, rgy = _fgy;
  bool shaken = false;
  bool haveSample = false;
  if (Imu::ok() && Imu::gravity(rgx, rgy, shaken)) {
    haveSample = true;
    _lastImu = now;
    if (!_haveG) {
      _fgx = rgx;
      _fgy = rgy;
      _haveG = true;
    } else {
      _fgx = _fgx * 0.40f + rgx * 0.60f;
      _fgy = _fgy * 0.40f + rgy * 0.60f;
    }
  }
  if (!Imu::ok()) {
    // No chip: a very gentle rotation, just so the screen does not look dead.
    float t = now * 0.0011f;
    rgx = cosf(t) * 0.14f;
    rgy = sinf(t) * 0.14f;
    _fgx = rgx;
    _fgy = rgy;
    _haveG = true;
    shaken = false;
  }

  bool tiltChanged = false;
  if (_asleep && haveSample) {
    float dx = rgx - _restGx, dy = rgy - _restGy;
    if (sqrtf(dx * dx + dy * dy) > WAKE_G) tiltChanged = true;
  }
  if (shaken) scatter();
  if (tiltChanged) {
    // The new sample goes in almost entirely: the tilt applies in this frame.
    _fgx = _fgx * 0.20f + rgx * 0.80f;
    _fgy = _fgy * 0.20f + rgy * 0.80f;
    _asleep = false;
    _still = 0;
  } else if (_asleep && !shaken) {
    return;
  }

  float gx = _fgx, gy = _fgy;
  float h = dt / SUB;
  float damp = expf(-DAMP * h);
  float ax = gx * G_PX, ay = gy * G_PX;
  for (int s = 0; s < SUB; s++) {
    for (int i = 0; i < N; i++) {
      Ball& b = _b[i];
      b.vx = (b.vx + ax * h) * damp;
      b.vy = (b.vy + ay * h) * damp;
      float sp = sqrtf(b.vx * b.vx + b.vy * b.vy);
      if (sp > MAX_V) {
        b.vx *= MAX_V / sp;
        b.vy *= MAX_V / sp;
      }
      b.x += b.vx * h;
      b.y += b.vy * h;
      if (!isfinite(b.x) || !isfinite(b.y)) {
        reset();
        return;
      }
    }
    for (int k = 0; k < 2; k++) {
      for (int i = 0; i < N; i++)
        for (int j = i + 1; j < N; j++) collidePair(_b[i], _b[j]);
      for (int i = 0; i < N; i++) collideWall(_b[i]);
    }
  }

  bool moving = false;
  float gl = sqrtf(gx * gx + gy * gy);
  for (int i = 0; i < N; i++) {
    Ball& b = _b[i];
    if (b.vx * b.vx + b.vy * b.vy > SLEEP_V * SLEEP_V) moving = true;
    // Unstable equilibrium: a ball resting on the top side of the central disk
    // gets stuck if its velocity reaches zero exactly there. A small tangential
    // nudge makes it roll down.
    if (gl > 0.08f && b.vx * b.vx + b.vy * b.vy < 30.f * 30.f) {
      float dx = b.x - CX, dy = b.y - CX;
      float d = sqrtf(dx * dx + dy * dy);
      if (d < HUB_R + b.r + 1.2f && d > 0.5f) {
        float nx = dx / d, ny = dy / d;
        float align = (nx * gx + ny * gy) / gl;
        if (align < 0.45f) {
          float tx = -ny, ty = nx;
          if (tx * gx + ty * gy < 0.f) {
            tx = -tx;
            ty = -ty;
          }
          b.vx += tx * 36.f;
          b.vy += ty * 36.f;
          moving = true;
        }
      }
    }
  }
  if (!moving && !shaken && Imu::ok() && haveSample) {
    if (_still < 255) _still++;
    if (_still >= SLEEP_FRAMES) {
      _asleep = true;
      _restGx = rgx;
      _restGy = rgy;
      for (int i = 0; i < N; i++) _b[i].vx = _b[i].vy = 0;
    }
  } else {
    _still = 0;
  }
}

int Balls::clockSig() const {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  if (tv.tv_sec < 1700000000) return -1;
  struct tm tm;
  localtime_r(&tv.tv_sec, &tm);
  // Half a second: the colon "breathes" while the balls are still,
  // without redrawing at 30 fps.
  int half = tv.tv_usec < 500000 ? 0 : 1;
  return (tm.tm_hour * 60 + tm.tm_min) * 2 + half;
}

void Balls::paint(LGFX_Sprite& spr, uint32_t bg, uint32_t ink, uint32_t accent, uint32_t muted) {
  spr.fillScreen(bg);
  spr.fillArc((int)CX, (int)CX, 112, 117, 0, 360, lerpC(bg, muted, 0.16f));
  spr.fillSmoothCircle((int)CX, (int)CX, (int)HUB_R, lerpC(bg, accent, 0.12f));

  uint32_t cols[N];
  cols[0] = accent;
  for (int i = 1; i < N; i++) cols[i] = kFixed[i - 1];
  for (int i = 0; i < N; i++) {
    const Ball& b = _b[i];
    int x = (int)lroundf(b.x), y = (int)lroundf(b.y), r = (int)lroundf(b.r);
    spr.fillSmoothCircle(x, y, r, cols[i]);
    int hr = r > 4 ? (r * 3) / 8 : 2;
    if (hr < 2) hr = 2;
    spr.fillSmoothCircle(x - r / 3, y - r / 3, hr, lerpC(cols[i], 0xFFFFFFu, 0.62f));
  }

  struct timeval tv;
  gettimeofday(&tv, nullptr);
  time_t t = tv.tv_sec;
  bool synced = t > 1700000000;
  struct tm tm;
  localtime_r(&t, &tm);
  char hh[3], mm[3];
  if (synced) {
    snprintf(hh, sizeof(hh), "%02d", tm.tm_hour);
    snprintf(mm, sizeof(mm), "%02d", tm.tm_min);
  } else {
    strcpy(hh, "--");
    strcpy(mm, "--");
  }
  spr.setTextDatum(baseline_left);
  spr.setFont(&fonts::DejaVu40);
  int wh = spr.textWidth(hh), wc = spr.textWidth(":"), wm = spr.textWidth(mm);
  bool big = true;
  if (wh + wc + wm > 150) {
    big = false;
    spr.setFont(&fonts::DejaVu24);
    wh = spr.textWidth(hh);
    wc = spr.textWidth(":");
    wm = spr.textWidth(mm);
  }
  int x = (int)CX - (wh + wc + wm + 1) / 2;
  const int base = big ? 136 : 130;
  uint32_t num = synced ? ink : muted;
  float pulse = 1.f;
  if (synced) pulse = tv.tv_usec < 500000 ? 1.f : 0.42f;
  uint32_t colon = lerpC(bg, accent, pulse);
  for (int pass = 0; pass < 2; pass++) {
    spr.setTextColor(num);
    spr.drawString(hh, x + pass, base);
    spr.setTextColor(colon);
    spr.drawString(":", x + wh + pass, base - 2);
    spr.setTextColor(num);
    spr.drawString(mm, x + wh + wc + pass, base);
  }
}

bool Balls::draw(LGFX_Sprite& spr, uint32_t bg, uint32_t ink, uint32_t accent, uint32_t muted, bool force) {
  if (!_on) return false;
  bool wasAsleep = _asleep;
  simulate();
  int sig = clockSig();
  bool clock = sig != _sig;
  // Woke up, still rolling, or the time (and the colon) changed.
  bool need = force || !_painted || !wasAsleep || !_asleep || clock;
  if (!need) return false;
  paint(spr, bg, ink, accent, muted);
  _painted = true;
  _sig = sig;
  return true;
}
