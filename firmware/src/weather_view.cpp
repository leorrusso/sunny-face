// Forecast screen (0.7.0). Overlay on the watch face: temperature, icon, and min/max.
// Same palette as the face (cream / ink / accent). The server sends the pt-BR label.
#include "face.h"
#include <math.h>
#include <stdio.h>

namespace {
constexpr int CX = 120;
constexpr uint32_t COL_SUN = 0xF5B942;
constexpr uint32_t COL_SUN_DEEP = 0xF59E0B;
constexpr uint32_t COL_RAIN = 0x3B82F6;
constexpr uint32_t COL_SNOW = 0x7DD3FC;
constexpr int RING_R0 = 111, RING_R1 = 117;

uint32_t lerpC(uint32_t a, uint32_t b, float t) {
  if (t <= 0.f) return a;
  if (t >= 1.f) return b;
  int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255;
  int br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
  return ((uint32_t)(ar + (br - ar) * t) << 16) | ((uint32_t)(ag + (bg - ag) * t) << 8) |
         (uint32_t)(ab + (bb - ab) * t);
}

uint32_t nz(uint32_t t) { return t ? t : 1; }

void fillArcWrap(LGFX_Sprite& spr, float a0, float a1, uint32_t col) {
  while (a0 >= 360.f) {
    a0 -= 360.f;
    a1 -= 360.f;
  }
  if (a1 <= a0) return;
  if (a1 <= 360.f) {
    spr.fillArc(CX, CX, RING_R0, RING_R1, a0, a1, col);
  } else {
    spr.fillArc(CX, CX, RING_R0, RING_R1, a0, 360.f, col);
    spr.fillArc(CX, CX, RING_R0, RING_R1, 0.f, a1 - 360.f, col);
  }
}

WeatherCond condFromName(const char* s) {
  String v = s ? s : "";
  v.trim();
  v.toLowerCase();
  if (v == "clear" || v == "sun" || v == "sol") return WC_CLEAR;
  if (v == "partly" || v == "partial") return WC_PARTLY;
  if (v == "cloudy" || v == "cloud" || v == "nublado") return WC_CLOUDY;
  if (v == "fog" || v == "mist" || v == "neblina") return WC_FOG;
  if (v == "drizzle" || v == "garoa") return WC_DRIZZLE;
  if (v == "rain" || v == "chuva") return WC_RAIN;
  if (v == "snow" || v == "neve") return WC_SNOW;
  if (v == "storm" || v == "thunder" || v == "tempestade") return WC_STORM;
  return WC_CLOUDY;
}

const char* fallbackLabel(WeatherCond c) {
  switch (c) {
    case WC_CLEAR: return "Sol";
    case WC_PARTLY: return "Sol e nuvens";
    case WC_FOG: return "Neblina";
    case WC_DRIZZLE: return "Garoa";
    case WC_RAIN: return "Chuva";
    case WC_SNOW: return "Neve";
    case WC_STORM: return "Tempestade";
    default: return "Nublado";
  }
}
}  // namespace

void Face::armWeather(uint32_t now, uint32_t spanMs) {
  _wStart = nz(now);
  _wSpan = spanMs < 1000 ? 1000 : spanMs;
  _wUntil = _wStart + _wSpan;
}

void Face::ensureWeather(uint32_t now, uint32_t minLeftMs) {
  if ((int32_t)(_wUntil - now) < (int32_t)minLeftMs) armWeather(now, minLeftMs);
}

void Face::showWeather(uint32_t now) {
  bool was = _wOn;
  _wOn = true;
  _wPhase = WP_LOADING;
  _wCond = WC_CLOUDY;
  _wHasMin = _wHasMax = false;
  _wLabel = "";
  _wPlace = "";
  _wOpened = nz(now);
  armWeather(now, 20000);
  cancelReaction();
  if (!was) snapshotForSlide(-1, now);  // enters from the left, like the notification
}

void Face::hideWeather(uint32_t now) {
  if (!_wOn) return;
  _wOn = false;
  snapshotForSlide(+1, now);
}

bool Face::weatherExpired(uint32_t now) const {
  return _wOn && (int32_t)(_wUntil - now) <= 0;
}

bool Face::weatherTapCloses(uint32_t now) const {
  // 500 ms: the second tap of a double tap on the watch face does not close it immediately.
  return _wOn && (int32_t)(now - _wOpened) >= 500;
}

void Face::setWeather(int temp, bool hasMin, int tmin, bool hasMax, int tmax, const char* condition,
                      const char* label, const char* place, uint32_t now) {
  if (!_wOn) return;
  _wPhase = WP_OK;
  _wTemp = temp;
  _wHasMin = hasMin;
  _wHasMax = hasMax;
  _wMin = tmin;
  _wMax = tmax;
  _wCond = condFromName(condition);
  String lb = label ? label : "";
  lb.trim();
  _wLabel = lb.length() ? lb : String(fallbackLabel(_wCond));
  _wPlace = place ? place : "";
  _wPlace.trim();
  ensureWeather(now, 12000);
}

void Face::failWeather(uint32_t now) {
  if (!_wOn) return;
  _wPhase = WP_ERROR;
  ensureWeather(now, 10000);
}

void Face::drawSunIcon(int cx, int cy, int r) {
  _spr.fillSmoothCircle(cx, cy, r, COL_SUN);
  _spr.fillSmoothCircle(cx - r / 5, cy - r / 5, r / 3, lerpC(COL_SUN, 0xFFFFFF, 0.45f));
  for (int i = 0; i < 8; i++) {
    float a = (i * 45) * DEG_TO_RAD;
    int x0 = (int)lroundf(cx + cosf(a) * (r + 4));
    int y0 = (int)lroundf(cy + sinf(a) * (r + 4));
    int x1 = (int)lroundf(cx + cosf(a) * (r + 12));
    int y1 = (int)lroundf(cy + sinf(a) * (r + 12));
    _spr.drawWideLine(x0, y0, x1, y1, 2.6f, COL_SUN_DEEP);
  }
}

void Face::drawCloudIcon(int cx, int cy, int sc) {
  uint32_t fill = lerpC(_bg, 0xFFFFFF, _cfg.dark ? 0.16f : 0.0f);
  if (!_cfg.dark) fill = 0xFFFFFF;
  uint32_t edge = lerpC(_bg, _ink, _cfg.dark ? 0.55f : 0.22f);
  auto blob = [&](int x, int y, int r) {
    _spr.fillSmoothCircle(x, y, r + 2, edge);
    _spr.fillSmoothCircle(x, y, r, fill);
  };
  blob(cx - sc, cy + sc / 5, sc);
  blob(cx + sc, cy + sc / 6, (int)(sc * 0.92f));
  blob(cx, cy - sc / 3, (int)(sc * 1.15f));
  int w = sc * 3, h = sc + 2;
  _spr.fillSmoothRoundRect(cx - w / 2, cy, w, h, h / 2, edge);
  _spr.fillSmoothRoundRect(cx - w / 2 + 2, cy + 2, w - 4, h - 4, h / 2, fill);
}

void Face::drawWeatherIcon(int cx, int cy) {
  switch (_wCond) {
    case WC_CLEAR:
      drawSunIcon(cx, cy, 16);
      break;
    case WC_PARTLY:
      drawSunIcon(cx + 12, cy - 10, 11);
      drawCloudIcon(cx - 4, cy + 6, 11);
      break;
    case WC_FOG: {
      uint32_t bar = lerpC(_bg, _muted, 0.72f);
      for (int i = 0; i < 4; i++) {
        int w = (i % 2) ? 40 : 58;
        int y = cy - 16 + i * 11;
        _spr.fillSmoothRoundRect(cx - w / 2, y, w, 6, 3, bar);
      }
      break;
    }
    case WC_DRIZZLE:
    case WC_RAIN: {
      drawCloudIcon(cx, cy - 6, 12);
      int n = _wCond == WC_DRIZZLE ? 3 : 4;
      int len = _wCond == WC_DRIZZLE ? 7 : 11;
      for (int i = 0; i < n; i++) {
        int x = cx - 14 + i * 10;
        int y = cy + 12;
        _spr.fillSmoothRoundRect(x, y, 3, len, 2, COL_RAIN);
      }
      break;
    }
    case WC_SNOW:
      drawCloudIcon(cx, cy - 8, 12);
      for (int i = 0; i < 3; i++) {
        int x = cx - 12 + i * 12;
        int y = cy + 16;
        _spr.drawWideLine(x - 4, y, x + 4, y, 1.6f, COL_SNOW);
        _spr.drawWideLine(x, y - 4, x, y + 4, 1.6f, COL_SNOW);
        _spr.fillSmoothCircle(x, y, 2, COL_SNOW);
      }
      break;
    case WC_STORM:
      drawCloudIcon(cx, cy - 8, 12);
      _spr.fillTriangle(cx + 2, cy + 4, cx - 8, cy + 16, cx + 1, cy + 16, COL_SUN_DEEP);
      _spr.fillTriangle(cx + 1, cy + 14, cx + 10, cy + 14, cx - 3, cy + 28, COL_SUN_DEEP);
      break;
    default:
      drawCloudIcon(cx, cy, 13);
      break;
  }
}

void Face::drawWeatherChrome(uint32_t now) {
  const uint32_t track = lerpC(_bg, _muted, 0.16f);
  _spr.fillArc(CX, CX, RING_R0, RING_R1, 0, 360, track);
  if (_wPhase == WP_LOADING) {
    float head = fmodf(now * 0.22f, 360.f);
    fillArcWrap(_spr, 270.f + head, 270.f + head + 32.f, _accent);
    return;
  }
  float left = _wSpan ? (float)(int32_t)(_wUntil - now) / (float)_wSpan : 0.f;
  if (left < 0.f) left = 0.f;
  if (left > 1.f) left = 1.f;
  uint32_t col = _wPhase == WP_ERROR ? lerpC(_bg, _muted, 0.65f) : _accent;
  float deg = left * 360.f;
  if (deg >= 1.f) {
    fillArcWrap(_spr, 270.f, 270.f + deg, col);
    const float rm = (RING_R0 + RING_R1) / 2.f;
    _spr.fillSmoothCircle(CX, (int)lroundf(CX - rm), 3, col);
    float a = (deg - 90.f) * DEG_TO_RAD;
    _spr.fillSmoothCircle((int)lroundf(CX + cosf(a) * rm), (int)lroundf(CX + sinf(a) * rm), 3, col);
  }
}

void Face::drawWeather(uint32_t now) {
  _spr.fillScreen(_bg);
  drawWeatherChrome(now);

  if (_wPlace.length()) {
    _spr.setFont(&fonts::efontJA_12);
    _spr.setTextDatum(middle_center);
    _spr.setTextColor(_muted);
    if (_spr.textWidth(_wPlace) <= 150) _spr.drawString(_wPlace, CX, 34);
  }

  _spr.setFont(&fonts::efontJA_10);
  _spr.setTextDatum(middle_center);
  _spr.setTextColor(lerpC(_bg, _muted, 0.9f));
  _spr.drawString("toque para voltar", CX, 208);

  if (_wPhase == WP_LOADING) {
    int active = (now / 280) % 3;
    for (int i = 0; i < 3; i++) {
      int x = CX - 18 + i * 18;
      int y = 96 - (i == active ? 4 : 0);
      _spr.fillSmoothCircle(x, y, 5, i == active ? _accent : _soft);
    }
    _spr.setFont(&fonts::efontJA_16);
    _spr.setTextDatum(middle_center);
    _spr.setTextColor(_ink);
    _spr.drawString("buscando o tempo...", CX, 132);
    return;
  }

  if (_wPhase == WP_ERROR) {
    drawCloudIcon(CX, 86, 13);
    _spr.drawWideLine(CX - 18, 70, CX + 18, 104, 2.4f, _tongue);
    _spr.setFont(&fonts::efontJA_16);
    _spr.setTextDatum(middle_center);
    _spr.setTextColor(_ink);
    _spr.drawString("sem previs\xC3\xA3o agora", CX, 148);
    _spr.setFont(&fonts::efontJA_12);
    _spr.setTextColor(_muted);
    _spr.drawString("tente de novo j\xC3\xA1 j\xC3\xA1", CX, 170);
    return;
  }

  drawWeatherIcon(CX, 72);

  char num[8];
  snprintf(num, sizeof(num), "%d", _wTemp);
  _spr.setFont(&fonts::DejaVu40);
  _spr.setTextDatum(baseline_left);
  int tw = _spr.textWidth(num);
  const int base = 148;
  int x = CX - (tw + 16) / 2;
  _spr.setTextColor(_ink);
  _spr.drawString(num, x, base);
  _spr.drawString(num, x + 1, base);
  int gx = x + tw + 8;
  int gy = base - 30;
  _spr.drawCircle(gx, gy, 4, _ink);
  _spr.drawCircle(gx, gy, 3, _ink);

  _spr.setFont(&fonts::efontJA_16);
  if (_spr.textWidth(_wLabel) > 176) _spr.setFont(&fonts::efontJA_14);
  _spr.setTextDatum(middle_center);
  _spr.setTextColor(_accent);
  _spr.drawString(_wLabel, CX, 166);

  if (_wHasMin || _wHasMax) {
    char buf[48];
    if (_wHasMin && _wHasMax) {
      snprintf(buf, sizeof(buf), "m\xC3\xADn %d\xC2\xB0   m\xC3\xA1x %d\xC2\xB0", _wMin, _wMax);
    } else if (_wHasMin) {
      snprintf(buf, sizeof(buf), "m\xC3\xADn %d\xC2\xB0", _wMin);
    } else {
      snprintf(buf, sizeof(buf), "m\xC3\xA1x %d\xC2\xB0", _wMax);
    }
    _spr.setFont(&fonts::efontJA_14);
    _spr.setTextColor(_muted);
    _spr.drawString(buf, CX, 188);
  }
}
