#include "face.h"
#include <math.h>
#include <time.h>
#include <sys/time.h>

static constexpr int CX = 120;  // center of the round screen
static constexpr uint32_t RX_MS = 2600;
static constexpr uint32_t SLIDE_MS = 280;  // face <-> watch transition

static const char* const kNames[EX_COUNT] = {
    "idle", "happy", "thinking", "listening", "talking", "sleeping", "sad"};

static const char* const kRxNames[RX_COUNT] = {"happy",    "surprised", "giggle", "wink", "hearts",
                                               "dizzy",    "tongue",    "angry",  "yawn"};

// eyeW eyeH eyeY eyeGap radius lookX lookY happy sad blush mouth
static const FaceParams kTargets[EX_COUNT] = {
    /* idle      */ {46, 66, 98, 42, 20, 0, 0, 0, 0, 0, 0},
    /* happy     */ {50, 62, 96, 42, 22, 0, 0, 1, 0, 1, 1},
    /* thinking  */ {42, 56, 94, 42, 18, 12, -12, 0, 0, 0, 0},
    /* listening */ {50, 72, 98, 42, 22, 0, 0, 0, 0, 0, 0},
    /* talking   */ {46, 62, 96, 42, 20, 0, 0, 0, 0, 0, 0},
    /* sleeping  */ {48, 6, 108, 42, 3, 0, 0, 0, 0, 0, 0},
    /* sad       */ {46, 58, 104, 42, 20, 0, 4, 0, 18, 0, -1},
};

// Reaction targets (local). MIRRORED in tools/preview.py.
static const FaceParams kRxTargets[RX_COUNT] = {
    /* happy     */ {50, 62, 96, 42, 22, 0, 0, 1, 0, 1, 1},
    /* surprised */ {56, 80, 90, 40, 28, 0, -2, 0, 0, 0, 0},
    /* giggle    */ {48, 34, 100, 42, 14, 0, 0, 1, 0, 1, 1},
    /* wink      */ {50, 62, 96, 42, 22, 0, 0, 0.35f, 0, 0.7f, 0.9f},
    /* hearts    */ {52, 56, 96, 42, 20, 0, 0, 0, 0, 1, 0.9f},
    /* dizzy     */ {52, 68, 96, 42, 24, 0, 0, 0, 0, 0, 0},
    /* tongue    */ {50, 48, 96, 42, 18, 0, 0, 0.75f, 0, 0.55f, 1},
    /* angry     */ {44, 48, 100, 42, 16, 0, 2, 0, 10, 0, -0.7f},
    /* yawn      */ {50, 14, 102, 42, 6, 0, 4, 0, 0, 0, 0},
};

const char* exprName(Expr e) { return e < EX_COUNT ? kNames[e] : "idle"; }

Expr exprFromName(const char* s) {
  if (!s) return EX_IDLE;
  String v(s);
  v.trim();
  v.toLowerCase();
  for (int i = 0; i < EX_COUNT; i++)
    if (v == kNames[i]) return (Expr)i;
  if (v == "neutro" || v == "normal") return EX_IDLE;
  if (v == "feliz" || v == "alegre") return EX_HAPPY;
  if (v == "pensando") return EX_THINKING;
  if (v == "ouvindo" || v == "escutando") return EX_LISTENING;
  if (v == "falando") return EX_TALKING;
  if (v == "dormindo" || v == "sleep") return EX_SLEEPING;
  if (v == "triste") return EX_SAD;
  return EX_IDLE;
}

const char* reactionName(Reaction r) { return r < RX_COUNT ? kRxNames[r] : ""; }

Reaction reactionFromName(const char* s) {
  if (!s) return RX_COUNT;
  String v(s);
  v.trim();
  v.toLowerCase();
  for (int i = 0; i < RX_COUNT; i++)
    if (v == kRxNames[i]) return (Reaction)i;
  if (v == "feliz" || v == "smile") return RX_HAPPY;
  if (v == "surprised" || v == "surpresa" || v == "surpreso") return RX_SURPRISED;
  if (v == "risadinha" || v == "riso" || v == "rir") return RX_GIGGLE;
  if (v == "piscadela" || v == "piscada" || v == "pisca") return RX_WINK;
  if (v == "love" || v == "coracoes" || v == "coração" || v == "coracao" || v == "amor")
    return RX_HEARTS;
  if (v == "tontinha" || v == "tonto" || v == "espiral") return RX_DIZZY;
  if (v == "lingua" || v == "língua") return RX_TONGUE;
  if (v == "puff" || v == "brava" || v == "raiva" || v == "bufando") return RX_ANGRY;
  if (v == "bocejo" || v == "bocejando") return RX_YAWN;
  return RX_COUNT;
}

static inline uint32_t lerpColor(uint32_t a, uint32_t b, float t) {
  t = constrain(t, 0.f, 1.f);
  int r = ((a >> 16) & 255) + (int)((((b >> 16) & 255) - (int)((a >> 16) & 255)) * t);
  int g = ((a >> 8) & 255) + (int)((((b >> 8) & 255) - (int)((a >> 8) & 255)) * t);
  int bl = (a & 255) + (int)(((b & 255) - (int)(a & 255)) * t);
  return (r << 16) | (g << 8) | bl;
}

void Face::applyPalette() {
  if (_cfg.dark) {
    _bg = 0x16141E;
    _ink = 0xF2EFEA;
    _muted = 0x9A96A8;
    _tongue = 0xFF8AA0;
  } else {
    _bg = 0xFAF7F2;
    _ink = 0x1E1B2E;
    _muted = 0x8A8698;
    _tongue = 0xE85A7A;
  }
  _accent = _cfg.accent;
  _soft = lerpColor(_bg, _accent, 0.38f);
}

void Face::setConfig(const FaceConfig& cfg) {
  _cfg = cfg;
  applyPalette();
}

bool Face::begin(LGFX* lcd) {
  _lcd = lcd;
  applyPalette();
  _spr.setColorDepth(16);
  _spr.setPsram(false);  // internal RAM = faster push
  if (!_spr.createSprite(240, 240)) {
    _spr.setPsram(true);  // fallback: 2 MB PSRAM
    if (!_spr.createSprite(240, 240)) return false;
  }
  // Second buffer (PSRAM) only for the sliding transition; without it the switch is instant.
  _old = new LGFX_Sprite();
  _old->setColorDepth(16);
  _old->setPsram(true);
  if (!_old->createSprite(240, 240)) {
    delete _old;
    _old = nullptr;
  }
  _cur = _tgt = kTargets[EX_IDLE];
  _nextBlink = millis() + 1500;
  _balls.begin();
  return true;
}

void Face::setExpression(Expr e) {
  if (e >= EX_COUNT) e = EX_IDLE;
  _expr = e;
  if (_rxUntil == 0) _tgt = kTargets[e];
}

void Face::startReaction(Reaction r, uint32_t nowMs) {
  if (r >= RX_COUNT) r = RX_HAPPY;
  _rx = r;
  _rxStart = nowMs;
  _rxUntil = nowMs + RX_MS;
  _tgt = kRxTargets[r];
  _cur = _tgt;  // snaps in immediately, no interpolation
  _open = 1.f;
  _saccX = _saccY = 0;
  if (r == RX_WINK) _winkSide = (_winkSide == 1) ? -1 : 1;
  if (r == RX_SURPRISED) {
    _blinkStart = 0;  // eyes wide open, no blink at the start
  }
}

void Face::cancelReaction() {
  if (_rxUntil == 0) return;
  _rxUntil = 0;
  _tgt = kTargets[_expr];
}

// Counts UTF-8 characters and cuts at n codepoints
static String utf8Truncate(const String& s, size_t n, bool* cut) {
  size_t count = 0, i = 0;
  *cut = false;
  while (i < s.length()) {
    uint8_t c = s[i];
    size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
    if (count == n) {
      *cut = true;
      return s.substring(0, i);
    }
    i += len;
    count++;
  }
  return s;
}

void Face::setCaption(const String& textIn) {
  if (textIn == _caption) return;
  _caption = textIn;
  _lines[0] = _lines[1] = "";
  _watchLine = "";
  String text = textIn;
  text.replace("\n", " ");
  text.trim();
  if (!text.length()) return;
  bool cut;
  text = utf8Truncate(text, 40, &cut);
  if (cut) text += "...";

  _spr.setFont(&fonts::efontJA_14);
  const int maxW = 168;
  int line = 0, start = 0;
  String cur;
  while (start < (int)text.length() && line < 2) {
    int sp = text.indexOf(' ', start);
    String word = sp < 0 ? text.substring(start) : text.substring(start, sp);
    String trial = cur.length() ? cur + " " + word : word;
    if (_spr.textWidth(trial) <= maxW || !cur.length()) {
      cur = trial;
      start = sp < 0 ? text.length() : sp + 1;
    } else {
      _lines[line++] = cur;
      cur = "";
    }
  }
  if (line < 2 && cur.length()) _lines[line++] = cur;
  if (start < (int)text.length() && line == 2) {
    String& l = _lines[1];
    while (l.length() && _spr.textWidth(l + "...") > maxW) l.remove(l.length() - 1);
    l += "...";
  }
  // Watch face: a single, narrower line (fits inside the hour marks)
  const int watchW = 150;
  _watchLine = text;
  if (_spr.textWidth(_watchLine) > watchW) {
    while (_watchLine.length() && _spr.textWidth(_watchLine + "...") > watchW) {
      // cuts a whole UTF-8 codepoint
      int i = _watchLine.length() - 1;
      while (i > 0 && (((uint8_t)_watchLine[i]) & 0xC0) == 0x80) i--;
      _watchLine.remove(i);
    }
    _watchLine.trim();
    _watchLine += "...";
  }
}

void Face::update(uint32_t now) {
  float dt = _lastMs ? (now - _lastMs) / 1000.f : 0.016f;
  _lastMs = now;
  if (dt > 0.2f) dt = 0.2f;
  float k = 1.f - expf(-dt * 12.f);

  if (_rxUntil && now >= _rxUntil) {
    _rxUntil = 0;
    _tgt = kTargets[_expr];
  }

  bool rx = _rxUntil && now < _rxUntil;

  // random little glances when idle/listening (not during a reaction)
  if (!rx && (_expr == EX_IDLE || _expr == EX_LISTENING) && now >= _nextSaccade) {
    _saccX = random(-8, 9);
    _saccY = random(-5, 6);
    if (random(3) == 0) _saccX = _saccY = 0;
    _nextSaccade = now + random(1800, 5000);
  } else if (rx || !(_expr == EX_IDLE || _expr == EX_LISTENING)) {
    if (!rx || _rx != RX_DIZZY) _saccX = _saccY = 0;
  }

  FaceParams t = _tgt;
  if (!rx) {
    t.lookX += _saccX;
    t.lookY += _saccY;
  }
  if (!rx && _expr == EX_SLEEPING) t.eyeY += sinf(now / 900.f) * 2.f;
  if (rx && _rx == RX_GIGGLE) t.eyeY += sinf(now * 0.035f) * 3.f;
  if (rx && _rx == RX_DIZZY) {
    float a = (now - _rxStart) * 0.012f;
    t.lookX = cosf(a) * 8.f;
    t.lookY = sinf(a) * 6.f;
  }
  if (rx && _rx == RX_YAWN) t.eyeH = 10.f + 6.f * (0.5f + 0.5f * sinf((now - _rxStart) * 0.004f));

  float* c = &_cur.eyeW;
  const float* g = &t.eyeW;
  for (size_t i = 0; i < sizeof(FaceParams) / sizeof(float); i++) c[i] += (g[i] - c[i]) * k;

  // blinking: suspended during reactions that already control the eyelid
  bool holdOpen = rx && (_rx == RX_SURPRISED || _rx == RX_WINK || _rx == RX_HEARTS ||
                         _rx == RX_DIZZY || _rx == RX_YAWN || _rx == RX_GIGGLE);
  if (!holdOpen && _expr != EX_SLEEPING && now >= _nextBlink) {
    _blinkStart = now;
    if (_doubleBlink) {
      _doubleBlink = false;
      _nextBlink = now + random(2200, 6500);
    } else if (random(5) == 0) {
      _doubleBlink = true;
      _nextBlink = now + 260;
    } else {
      _nextBlink = now + random(2200, 6500);
    }
  }
  float bt = (now - _blinkStart) / 160.f;
  if (holdOpen) {
    _open = 1.f;
  } else {
    _open = (bt < 1.f && _expr != EX_SLEEPING) ? fmaxf(0.06f, fabsf(1.f - 2.f * bt)) : 1.f;
  }
}

void Face::drawHeart(float cx, float cy, float w, float h, uint32_t col) {
  int r = (int)(w * 0.28f);
  _spr.fillSmoothCircle((int)(cx - w * 0.22f), (int)(cy - h * 0.10f), r, col);
  _spr.fillSmoothCircle((int)(cx + w * 0.22f), (int)(cy - h * 0.10f), r, col);
  _spr.fillTriangle((int)(cx - w * 0.50f), (int)(cy - h * 0.02f), (int)(cx + w * 0.50f),
                    (int)(cy - h * 0.02f), (int)cx, (int)(cy + h * 0.55f), col);
}

void Face::drawEye(float cx, float cy, float w, float h, float r, int side, float open, float happy,
                   float sad) {
  float he = fmaxf(4.f, h * open);
  float rr = fminf(r, he / 2.f);
  _spr.fillSmoothRoundRect((int)(cx - w / 2), (int)(cy - he / 2), (int)w, (int)he, (int)rr, _ink);

  if (happy > 0.02f) {
    float ecy = cy + h * (0.35f + (1.f - happy) * 1.0f);
    _spr.fillEllipse((int)cx, (int)ecy, (int)(w * 0.62f), (int)(h * 0.55f), _bg);
  }
  if (sad > 0.5f) {
    float top = cy - he / 2;
    float outer = cx + side * (w / 2 + 2);
    float inner = cx - side * (w / 2 + 2);
    _spr.fillTriangle((int)outer, (int)(top - 2), (int)inner, (int)(top - 2), (int)outer,
                      (int)(top + sad * open), _bg);
  }
}

void Face::drawMouth(uint32_t now) {
  const int my = 152;
  bool rx = _rxUntil && now < _rxUntil;

  if (rx && _rx == RX_SURPRISED) {
    _spr.fillEllipse(CX, my + 2, 8, 11, _ink);
    return;
  }
  if (rx && _rx == RX_YAWN) {
    float p = fminf(1.f, (now - _rxStart) / 400.f);
    int rxw = 8 + (int)(10 * p), ry = 6 + (int)(18 * p);
    _spr.fillEllipse(CX, my + 2, rxw, ry, _ink);
    _spr.fillEllipse(CX, my + 4, (int)(rxw * 0.55f), (int)(ry * 0.55f), lerpColor(_ink, _bg, 0.35f));
    return;
  }
  if (rx && _rx == RX_TONGUE) {
    _spr.fillArc(CX, my - 12, 13, 17, 35, 145, _ink);
    _spr.fillEllipse(CX + 4, my + 6, 8, 11, _tongue);
    _spr.drawFastVLine(CX + 4, my + 1, 10, lerpColor(_tongue, _ink, 0.25f));
    return;
  }
  if (rx && _rx == RX_DIZZY) {
    _spr.fillArc(CX, my - 8, 8, 11, 40, 140, _ink);
    return;
  }

  if (_expr == EX_TALKING && !rx) {
    float o = 0.5f + 0.5f * sinf(now * 0.019f) * sinf(now * 0.0071f + 1.3f);
    int ry = 3 + (int)(9 * fabsf(o));
    _spr.fillEllipse(CX, my, 12, ry, _ink);
    return;
  }
  if (_cur.mouth > 0.5f) {
    _spr.fillArc(CX, my - 12, 13, 17, 35, 145, _ink);
  } else if (_cur.mouth < -0.5f) {
    _spr.fillArc(CX, my + 14, 13, 17, 215, 325, _ink);
  }
}

void Face::drawOverlay(uint32_t now) {
  bool rx = _rxUntil && now < _rxUntil;

  if (_cur.blush > 0.05f) {
    uint32_t col = lerpColor(_bg, _soft, _cur.blush);
    _spr.fillEllipse(CX - 66, 136, 13, 7, col);
    _spr.fillEllipse(CX + 66, 136, 13, 7, col);
  }

  if (rx && _rx == RX_ANGRY) {
    // puffed cheeks
    uint32_t puff = lerpColor(_bg, _tongue, 0.45f);
    _spr.fillEllipse(CX - 70, 132, 16, 11, puff);
    _spr.fillEllipse(CX + 70, 132, 16, 11, puff);
    // eyebrows \ /
    float y = _cur.eyeY + _cur.lookY;
    float lx = CX - _cur.eyeGap + _cur.lookX;
    float rxeye = CX + _cur.eyeGap + _cur.lookX;
    int up = (int)(y - _cur.eyeH * 0.72f);
    _spr.drawWideLine((int)(lx - 18), up - 6, (int)(lx + 16), up + 4, 3.2f, _ink);
    _spr.drawWideLine((int)(rxeye + 18), up - 6, (int)(rxeye - 16), up + 4, 3.2f, _ink);
    return;
  }

  if (rx) return;  // reactions do not show "..." / waves / zzz

  switch (_expr) {
    case EX_THINKING: {
      int active = (now / 280) % 3;
      for (int i = 0; i < 3; i++) {
        int x = CX - 16 + i * 16;
        int y = 152 - (i == active ? 4 : 0);
        _spr.fillSmoothCircle(x, y, 5, i == active ? _accent : _soft);
      }
      break;
    }
    case EX_LISTENING: {
      int phase = (now / 350) % 2;
      for (int ring = 0; ring < 2; ring++) {
        uint32_t col = (ring == phase) ? _accent : _soft;
        int r0 = 90 + ring * 11, r1 = r0 + 4;
        _spr.fillArc(CX, 98, r0, r1, -20, 20, col);
        _spr.fillArc(CX, 98, r0, r1, 160, 200, col);
      }
      break;
    }
    case EX_SLEEPING: {
      float p = (now % 2400) / 2400.f;
      _spr.setTextDatum(middle_center);
      _spr.setTextColor(_accent);
      _spr.setFont(&fonts::FreeSansBold9pt7b);
      _spr.drawString("z", 158, (int)(72 - p * 10));
      _spr.setFont(&fonts::FreeSansBold12pt7b);
      _spr.drawString("Z", 176, (int)(54 - p * 10));
      break;
    }
    default:
      break;
  }
}

void Face::drawCaption() {
  if (!_lines[0].length()) return;
  _spr.setFont(&fonts::efontJA_14);
  _spr.setTextDatum(top_center);
  _spr.setTextColor(_ink);
  int y = 176;
  for (int i = 0; i < 2; i++) {
    if (!_lines[i].length()) break;
    _spr.drawString(_lines[i], CX, y);
    y += 18;
  }
}

void Face::drawClock() {
  time_t t = time(nullptr);
  if (t < 1700000000) return;  // NTP has not synced yet
  struct tm tm;
  localtime_r(&t, &tm);
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", tm.tm_hour, tm.tm_min);
  _spr.setFont(&fonts::efontJA_16);
  _spr.setTextDatum(middle_center);
  _spr.setTextColor(_muted);
  _spr.drawString(buf, CX, 214);
}

void Face::drawOfflineIcon() {
  const int x = CX, y = 46;
  _spr.fillArc(x, y, 15, 18, 225, 315, _muted);
  _spr.fillArc(x, y, 8, 11, 225, 315, _muted);
  _spr.fillSmoothCircle(x, y - 2, 2, _muted);
  _spr.drawWideLine(x - 12, y - 22, x + 12, y + 2, 1.6f, _accent);
}

void Face::drawProgress() {
  if (_progress < 0) return;
  int p = _progress > 100 ? 100 : _progress;
  _spr.fillArc(CX, CX, 112, 118, 0, 360, _soft);
  int end = 270 + (int)(p * 3.6f);  // starts at the top, clockwise
  if (p > 0) _spr.fillArc(CX, CX, 112, 118, 270, end > 360 ? 360 : end, _accent);
  if (end > 360) _spr.fillArc(CX, CX, 112, 118, 0, end - 360, _accent);
}

// ---- weekly usage ring (0.5.0), MIRRORED in tools/preview.py (usage_ring)
static constexpr int USAGE_R0 = 114, USAGE_R1 = 118;  // thin ring at the edge
static constexpr uint32_t USAGE_AMBER = 0xF59E0B, USAGE_RED = 0xEF4444;

void Face::setUsage(float pct, bool refreshing, const String& note) {
  _usage = pct;
  _usageBusy = refreshing;
  _usageNote = note;
}

static void fillArcDeg(LGFX_Sprite& spr, int r0, int r1, float a0, float a1, uint32_t col) {
  // LovyanGFX angles: 0 = 3 o'clock, clockwise. Wraps at 360.
  while (a0 >= 360.f) { a0 -= 360.f; a1 -= 360.f; }
  if (a1 <= a0) return;
  if (a1 <= 360.f) {
    spr.fillArc(CX, CX, r0, r1, a0, a1, col);
  } else {
    spr.fillArc(CX, CX, r0, r1, a0, 360.f, col);
    spr.fillArc(CX, CX, r0, r1, 0.f, a1 - 360.f, col);
  }
}

void Face::drawUsage(uint32_t now, bool clockShown) {
  if (_usage < 0.f && !_usageBusy) return;
  float p = _usage < 0.f ? 0.f : (_usage > 100.f ? 100.f : _usage);
  uint32_t col = p >= 90.f ? USAGE_RED : p >= 75.f ? USAGE_AMBER : _accent;
  const float rm = (USAGE_R0 + USAGE_R1) / 2.f;
  // discreet track
  _spr.fillArc(CX, CX, USAGE_R0, USAGE_R1, 0, 360, lerpColor(_bg, _muted, 0.14f));
  uint32_t fill = col;
  if (_usageBusy) {  // "breathes" while updating
    float k = 0.5f + 0.5f * sinf(now * 0.006f);
    fill = lerpColor(lerpColor(_bg, col, 0.35f), col, k);
  }
  float deg = p * 3.6f;
  if (deg >= 1.f) {
    fillArcDeg(_spr, USAGE_R0, USAGE_R1, 270.f, 270.f + deg, fill);
    // rounded ends
    _spr.fillSmoothCircle(CX, (int)lroundf(CX - rm), 2, fill);
    float a = (deg - 90.f) * DEG_TO_RAD;
    _spr.fillSmoothCircle((int)lroundf(CX + cosf(a) * rm), (int)lroundf(CX + sinf(a) * rm), 2, fill);
  }
  if (_usageBusy) {  // comet running along the track
    float head = fmodf(now * 0.24f, 360.f);
    fillArcDeg(_spr, USAGE_R0, USAGE_R1, 270.f + head, 270.f + head + 26.f, col);
  }
  // small label at the bottom, only without a caption
  if (_lines[0].length()) return;
  String txt = _usageNote;
  if (!txt.length() && _usage >= 0.f) txt = String((int)lroundf(_usage)) + "%";
  if (!txt.length()) return;
  _spr.setFont(&fonts::efontJA_12);
  _spr.setTextDatum(middle_center);
  _spr.setTextColor(_usageNote.length() ? _ink : (p >= 75.f ? col : _muted));
  _spr.drawString(txt, CX, clockShown ? 196 : 210);
}

bool Face::drawBalls(uint32_t now, bool force) {
  (void)now;
  return _balls.draw(_spr, _bg, _ink, _accent, _muted, force);
}

void Face::renderNap(uint32_t now) {
  // Nearly black background on purpose: with the PWM this low, it is the light pixels that
  // light up the room. The gray of the eyes is still readable in the dark.
  const uint32_t bg = 0x0C0A12;
  const uint32_t ink = 0xC2BCCE;
  const uint32_t zdim = 0x8A8498;
  _spr.fillScreen(bg);

  // ~4 s per breath, a few pixels. Does not use _cur: the real expression stays stored.
  float breath = sinf(now * 0.00157f);
  int y = 108 + (int)lroundf(breath * 3.5f);
  auto lid = [&](int cx) {
    for (int i = -18; i <= 18; i += 2) {
      float u = i / 18.f;
      int yy = y + (int)lroundf(u * u * 6.f);  // center higher, ends lower: closed eyelid
      _spr.fillSmoothCircle(cx + i, yy, 3, ink);
    }
  };
  lid(CX - 42);
  lid(CX + 42);

  // zZz rising slowly, one at a time, without the accent color.
  float phase = fmodf(now * 0.00018f, 1.f);  // ~5,5 s
  const char* letters[3] = {"z", "Z", "z"};
  const int sizes[3] = {0, 1, 0};  // 0 = 9pt, 1 = 12pt
  for (int i = 0; i < 3; i++) {
    float t = phase - i * 0.22f;
    if (t < 0.f) t += 1.f;
    if (t > 0.82f) continue;
    float a = sinf(t / 0.82f * 3.1415926f);
    uint32_t col = lerpColor(bg, i == 1 ? ink : zdim, 0.25f + 0.75f * a);
    _spr.setTextDatum(middle_center);
    _spr.setTextColor(col);
    _spr.setFont(sizes[i] ? &fonts::FreeSansBold12pt7b : &fonts::FreeSansBold9pt7b);
    _spr.drawString(letters[i], 156 + i * 16, (int)lroundf(78.f - t * 34.f));
  }
  _spr.pushSprite(_lcd, 0, 0);
}

void Face::render(uint32_t now) {
  bool showBalls = _view == VIEW_BALLS && !_nOn && !_wOn;
  _balls.setActive(showBalls);
  bool sliding = _slideDir && (uint32_t)(now - _slideStart) < SLIDE_MS;
  _ballsHold = false;
  if (_nOn) drawNotify(now);
  else if (_wOn) drawWeather(now);
  else if (_view == VIEW_BALLS) _ballsHold = !drawBalls(now, sliding);
  else if (_view == VIEW_WATCH) drawWatch(now);
  else drawFace(now);
  if (sliding) _ballsHold = false;
  present(now);
}

void Face::drawFace(uint32_t now) {
  _spr.fillScreen(_bg);
  bool rx = _rxUntil && now < _rxUntil;
  float lx = CX - _cur.eyeGap + _cur.lookX;
  float rxe = CX + _cur.eyeGap + _cur.lookX;
  float y = _cur.eyeY + _cur.lookY;

  if (rx && _rx == RX_HEARTS) {
    drawHeart(lx, y, _cur.eyeW + 4, _cur.eyeH, _accent);
    drawHeart(rxe, y, _cur.eyeW + 4, _cur.eyeH, _accent);
  } else if (rx && _rx == RX_DIZZY) {
    for (int side = 0; side < 2; side++) {
      float cx = side ? rxe : lx;
      int er = (int)(_cur.radius + 2);
      _spr.fillSmoothCircle((int)cx, (int)y, er + 6, _ink);
      _spr.fillSmoothCircle((int)cx, (int)y, er + 1, _bg);
      float ang = (now - _rxStart) * 0.01f + (side ? 1.2f : 0);
      for (int i = 0; i < 14; i++) {
        float a = ang + i * 0.48f;
        float rad = 2.f + i * 1.05f;
        int pr = (i > 9) ? 3 : 2;
        _spr.fillSmoothCircle((int)(cx + cosf(a) * rad), (int)(y + sinf(a) * rad), pr, _ink);
      }
    }
  } else {
    float happyL = _cur.happy, happyR = _cur.happy;
    float openL = _open, openR = _open;
    if (rx && _rx == RX_WINK) {
      if (_winkSide < 0) {
        openL = 1.f;
        happyL = 1.f;
      } else {
        openR = 1.f;
        happyR = 1.f;
      }
    }
    drawEye(lx, y, _cur.eyeW, _cur.eyeH, _cur.radius, -1, openL, happyL, _cur.sad);
    drawEye(rxe, y, _cur.eyeW, _cur.eyeH, _cur.radius, +1, openR, happyR, _cur.sad);
  }

  drawMouth(now);
  drawOverlay(now);
  drawCaption();
  bool clockShown = _cfg.clock && _expr == EX_IDLE && !_lines[0].length() && !rx;
  if (clockShown) drawClock();
  if (_offline) drawOfflineIcon();
  if (_progress < 0) drawUsage(now, clockShown);
  drawProgress();
}

// ---------------------------------------------------------------- watchface
// MIRRORED in tools/preview.py (watch_frame): same measurements.

void Face::snapshotForSlide(int dir, uint32_t now) {
  if (dir && _old && _old->getBuffer() && _spr.getBuffer()) {
    memcpy(_old->getBuffer(), _spr.getBuffer(), _spr.bufferLength());
    _oldOk = true;
    _slideDir = dir > 0 ? 1 : -1;
    _slideStart = now;
  } else {
    _slideDir = 0;
  }
}

void Face::setView(View v, int dir, uint32_t now, bool vertical) {
  if (v == _view) return;
  _view = v;
  if (_nOn) return;  // notification in front: switch behind it, no animation
  if (dir && _old && _old->getBuffer() && _spr.getBuffer()) {
    // _spr still holds the last frame shown: it becomes the "old" screen that exits
    memcpy(_old->getBuffer(), _spr.getBuffer(), _spr.bufferLength());
    _oldOk = true;
    _slideDir = dir > 0 ? 1 : -1;
    _slideVert = vertical;
    _slideStart = now;
  } else {
    _slideDir = 0;
    _slideVert = false;
  }
}

void Face::present(uint32_t now) {
  if (_slideDir && _oldOk && now - _slideStart < SLIDE_MS) {
    float t = (now - _slideStart) / (float)SLIDE_MS;
    float e = 1.f - (1.f - t) * (1.f - t) * (1.f - t);  // ease-out cubic
    int along = (int)(_slideDir * 240 * (1.f - e));
    int nx = 0, ny = 0, ox = 0, oy = 0;
    if (_slideVert) {
      ny = along;
      oy = along - _slideDir * 240;
    } else {
      nx = along;
      ox = along - _slideDir * 240;
    }
    // together they cover the whole screen -> no trails or flicker
    _old->pushSprite(_lcd, ox, oy);
    _spr.pushSprite(_lcd, nx, ny);
    return;
  }
  _slideDir = 0;
  _slideVert = false;
  if (_ballsHold) {  // balls still and same time: the screen is already correct
    _ballsHold = false;
    return;
  }
  _spr.pushSprite(_lcd, 0, 0);
}

static const char* const kWeekdays[7] = {"dom", "seg", "ter", "qua", "qui", "sex", "s\xC3\xA1" "b"};
static const char* const kMonths[12] = {"jan", "fev", "mar", "abr", "mai", "jun",
                                        "jul", "ago", "set", "out", "nov", "dez"};

void Face::drawMiniFace(int cy) {
  // Sunny's miniature eyes: they follow the server expression and blink along.
  const float k = 0.30f;
  float w = fmaxf(6.f, _cur.eyeW * k), h = fmaxf(3.f, _cur.eyeH * k), r = _cur.radius * k;
  float gap = _cur.eyeGap * 0.34f;
  float y = cy + (_cur.eyeY - 98.f) * k + _cur.lookY * k;
  float x0 = CX + _cur.lookX * k;
  drawEye(x0 - gap, y, w, h, r, -1, _open, _cur.happy, _cur.sad * k);
  drawEye(x0 + gap, y, w, h, r, +1, _open, _cur.happy, _cur.sad * k);
  if (_cur.blush > 0.3f) {
    uint32_t col = lerpColor(_bg, _soft, _cur.blush);
    _spr.fillEllipse((int)(CX - gap - 9), cy + 9, 4, 2, col);
    _spr.fillEllipse((int)(CX + gap + 9), cy + 9, 4, 2, col);
  }
}

void Face::drawWifiGlyph(int x, int y) {
  uint32_t col = _wnet == WN_ONLINE ? _accent : _muted;
  if (_wnet == WN_CONNECTING) col = lerpColor(_bg, _muted, 0.6f);
  _spr.fillArc(x, y, 10, 12, 225, 315, col);
  _spr.fillArc(x, y, 5, 7, 225, 315, col);
  _spr.fillSmoothCircle(x, y - 1, 2, col);
  if (_wnet == WN_OFFLINE) _spr.drawWideLine(x - 8, y - 14, x + 8, y + 1, 1.4f, _tongue);
}

void Face::drawWatch(uint32_t now) {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  time_t t = tv.tv_sec;
  bool synced = t > 1700000000;
  struct tm tm;
  localtime_r(&t, &tm);

  _spr.fillScreen(_bg);
  const uint32_t track = lerpColor(_bg, _muted, 0.16f);
  const uint32_t tick = lerpColor(_bg, _muted, 0.55f);

  // seconds track + hour marks
  _spr.fillArc(CX, CX, 111, 117, 0, 360, track);
  for (int i = 0; i < 12; i++) {
    float a = (i * 30 - 90) * DEG_TO_RAD;
    bool q = (i % 3) == 0;
    _spr.fillSmoothCircle((int)lroundf(CX + cosf(a) * 102), (int)lroundf(CX + sinf(a) * 102), q ? 3 : 2,
                          q ? _muted : tick);
  }

  // seconds: smooth progress ring (starts at the top) with a small dot at the tip
  if (synced) {
    float sec = tm.tm_sec + tv.tv_usec / 1e6f;
    float deg = sec * 6.f;
    if (deg > 0.5f) {
      float end = 270.f + deg;
      if (end <= 360.f) {
        _spr.fillArc(CX, CX, 111, 117, 270, end, _accent);
      } else {
        _spr.fillArc(CX, CX, 111, 117, 270, 360, _accent);
        _spr.fillArc(CX, CX, 111, 117, 0, end - 360.f, _accent);
      }
      _spr.fillSmoothCircle(CX, CX - 114, 3, _accent);  // rounded tip at the top
    }
    float a = (deg - 90.f) * DEG_TO_RAD;
    int hx = (int)lroundf(CX + cosf(a) * 114), hy = (int)lroundf(CX + sinf(a) * 114);
    _spr.fillSmoothCircle(hx, hy, 6, _accent);
    _spr.fillSmoothCircle(hx, hy, 2, _bg);
  }

  drawMiniFace(58);

  // large HH:MM (DejaVu56, "bold" by drawing twice offset by 1 px)
  char hh[3], mm[3];
  if (synced) {
    snprintf(hh, sizeof(hh), "%02d", tm.tm_hour);
    snprintf(mm, sizeof(mm), "%02d", tm.tm_min);
  } else {
    strcpy(hh, "--");
    strcpy(mm, "--");
  }
  _spr.setFont(&fonts::DejaVu56);
  _spr.setTextDatum(baseline_left);
  int wh = _spr.textWidth(hh), wc = _spr.textWidth(":"), wm = _spr.textWidth(mm);
  int x = CX - (wh + wc + wm + 1) / 2;
  const int base = 132;
  uint32_t ink = synced ? _ink : _muted;
  // colon in the accent color, "breathes" every second
  float pulse = synced ? (tv.tv_usec < 500000 ? 1.f : 0.45f) : 1.f;
  uint32_t colon = lerpColor(_bg, _accent, pulse);
  for (int b = 0; b < 2; b++) {
    _spr.setTextColor(ink);
    _spr.drawString(hh, x + b, base);
    _spr.setTextColor(colon);
    _spr.drawString(":", x + wh + b, base - 2);
    _spr.setTextColor(ink);
    _spr.drawString(mm, x + wh + wc + b, base);
  }

  // weekday + date in pt-BR: "qua, 18 nov"
  _spr.setFont(&fonts::efontJA_16);
  _spr.setTextDatum(middle_left);
  if (synced) {
    String wd = kWeekdays[tm.tm_wday % 7];
    String rest = ", " + String(tm.tm_mday) + " " + kMonths[tm.tm_mon % 12];
    int w1 = _spr.textWidth(wd), w2 = _spr.textWidth(rest);
    int dx = CX - (w1 + w2) / 2;
    _spr.setTextColor(_accent);
    _spr.drawString(wd, dx, 156);
    _spr.setTextColor(_muted);
    _spr.drawString(rest, dx + w1, 156);
  } else {
    _spr.setTextDatum(middle_center);
    _spr.setTextColor(_muted);
    _spr.drawString("acertando a hora...", CX, 156);
  }

  // server message (1 line); the face already showed it in full when it arrived
  if (_watchLine.length()) {
    _spr.setFont(&fonts::efontJA_14);
    _spr.setTextDatum(middle_center);
    _spr.setTextColor(_ink);
    _spr.drawString(_watchLine, CX, 180);
  }

  drawWifiGlyph(CX, 207);
  drawProgress();
}
