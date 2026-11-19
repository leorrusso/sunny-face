// Tela de notificacao do rosto (desde a 0.6.0).
// ESPELHADO em tools/preview_notify.py — mesmas medidas e cores.
#include "face.h"
#include <math.h>

namespace {
constexpr int CX = 120;
constexpr float SAFE_R = 106.f;           // texto fica dentro deste raio (anel em 112..118)
constexpr int RING_R0 = 112, RING_R1 = 118;
constexpr int BADGE_Y = 58;
constexpr float BADGE_R = 25.f;
constexpr uint32_t POP_MS = 420;          // icone "pula" ao chegar
constexpr uint32_t FADE_MS = 300;         // texto aparece subindo
constexpr uint32_t COL_EMAIL = 0x2563EB, COL_TEAMS = 0x5B5FC7, COL_GENERIC = 0x0D9488, COL_HIGH = 0xEF4444;

uint32_t lerpC(uint32_t a, uint32_t b, float t) {
  if (t <= 0.f) return a;
  if (t >= 1.f) return b;
  int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255;
  int br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
  return ((uint32_t)(ar + (br - ar) * t) << 16) | ((uint32_t)(ag + (bg - ag) * t) << 8) |
         (uint32_t)(ab + (bb - ab) * t);
}

float easeOutBack(float t) {
  const float c1 = 1.70158f, c3 = c1 + 1.f;
  float u = t - 1.f;
  return 1.f + c3 * u * u * u + c1 * u * u;
}

// largura util de uma linha de texto entre y0 e y1 dentro do circulo
int chordWidth(int y0, int y1) {
  float d = fmaxf(fabsf((float)y0 - CX), fabsf((float)y1 - CX));
  if (d >= SAFE_R) return 0;
  return (int)(2.f * sqrtf(SAFE_R * SAFE_R - d * d)) - 8;
}

int utf8Prev(const String& s, int i) {  // inicio do codepoint antes de i
  i--;
  while (i > 0 && (((uint8_t)s[i]) & 0xC0) == 0x80) i--;
  return i < 0 ? 0 : i;
}

void fitEllipsis(LGFX_Sprite& spr, String& l, int maxW) {
  while (l.length() && spr.textWidth(l + "...") > maxW) l.remove(utf8Prev(l, l.length()));
  l.trim();
  l += "...";
}

// Quebra por palavra respeitando a largura de cada linha (circulo). Palavra maior
// que a linha e cortada por caractere. Sobrou texto -> "..." na ultima linha.
int wrapCircle(LGFX_Sprite& spr, const String& textIn, int y0, int lineH, int maxLines, String* out) {
  String text = textIn;
  text.replace("\n", " ");
  text.trim();
  int n = 0, pos = 0, len = text.length();
  for (int i = 0; i < maxLines; i++) out[i] = "";
  while (pos < len && n < maxLines) {
    int maxW = chordWidth(y0 + n * lineH, y0 + n * lineH + lineH - 4);
    String cur;
    while (pos < len) {
      int sp = text.indexOf(' ', pos);
      int end = sp < 0 ? len : sp;
      String word = text.substring(pos, end);
      String trial = cur.length() ? cur + " " + word : word;
      if (spr.textWidth(trial) <= maxW) {
        cur = trial;
        pos = sp < 0 ? len : sp + 1;
      } else if (!cur.length()) {  // palavra enorme: corta no limite
        int cut = word.length();
        while (cut > 0 && spr.textWidth(word.substring(0, cut)) > maxW) cut = utf8Prev(word, cut);
        if (cut <= 0) cut = 1;
        cur = word.substring(0, cut);
        pos += cut;
        break;
      } else {
        break;
      }
    }
    out[n++] = cur;
  }
  if (pos < len && n > 0) {
    int lw = chordWidth(y0 + (n - 1) * lineH, y0 + n * lineH - 4);
    fitEllipsis(spr, out[n - 1], lw);
  }
  return n;
}

const char* sourceLabel(NotifySource s) {
  switch (s) {
    case NS_EMAIL: return "E-mail";
    case NS_TEAMS: return "Teams";
    case NS_GROKBOT: return "Grok Bot";
    default: return "Aviso";
  }
}
}  // namespace

NotifySource notifySourceFromName(const char* s) {
  String v = s ? s : "";
  v.toLowerCase();
  if (v == "email" || v == "e-mail" || v == "mail" || v == "gmail" || v == "outlook") return NS_EMAIL;
  if (v == "teams" || v == "msteams") return NS_TEAMS;
  if (v == "grokbot" || v == "grok" || v == "sunny") return NS_GROKBOT;
  return NS_GENERIC;
}

NotifyPrio notifyPrioFromName(const char* s) {
  String v = s ? s : "";
  v.toLowerCase();
  if (v == "high" || v == "alta") return NP_HIGH;
  if (v == "low" || v == "baixa") return NP_LOW;
  return NP_NORMAL;
}

void Face::showNotify(NotifySource src, NotifyPrio prio, const String& title, const String& text, uint32_t ttlMs,
                      int pending, uint32_t now) {
  _nSrc = src;
  _nPrio = prio;
  _nTtl = ttlMs < 3000 ? 3000 : ttlMs;
  _nPending = pending < 1 ? 1 : pending;
  _nStart = now ? now : 1;
  _spr.setFont(&fonts::efontJA_16);
  String t = title.length() ? title : text;
  String body = title.length() ? text : String();
  int nt = wrapCircle(_spr, t, 104, 20, 2, _nTitle);
  _spr.setFont(&fonts::efontJA_14);
  int y0 = 104 + nt * 20 + 6;
  int maxL = y0 <= 132 ? 3 : 2;
  wrapCircle(_spr, body, y0, 18, maxL, _nText);
  if (maxL < 3) _nText[2] = "";
  bool was = _nOn;
  _nOn = true;
  cancelReaction();
  if (!was) snapshotForSlide(-1, now);  // entra deslizando da esquerda
}

void Face::hideNotify(uint32_t now) {
  if (!_nOn) return;
  _nOn = false;
  snapshotForSlide(+1, now);  // a notificacao sai pela esquerda, o rosto entra pela direita
}

void Face::drawNotifyIcon(int cx, int cy, float r, uint32_t col) {
  const uint32_t w = 0xFFFFFF;
  _spr.fillSmoothCircle(cx, cy, (int)lroundf(r), col);
  switch (_nSrc) {
    case NS_EMAIL: {  // envelope
      int ew = (int)(r * 1.12f), eh = (int)(r * 0.78f);
      int x0 = cx - ew / 2, y0 = cy - eh / 2;
      _spr.fillSmoothRoundRect(x0, y0, ew, eh, (int)(r * 0.12f) + 1, w);
      float lw = fmaxf(1.f, r * 0.07f);
      _spr.drawWideLine(x0 + 2, y0 + 2, cx, cy + (int)(r * 0.06f), lw, col);
      _spr.drawWideLine(x0 + ew - 3, y0 + 2, cx, cy + (int)(r * 0.06f), lw, col);
      break;
    }
    case NS_TEAMS: {  // quadrado com "T" + cabecinha
      int q = (int)(r * 0.92f);
      int x0 = cx - q / 2 - (int)(r * 0.12f), y0 = cy - q / 2 + (int)(r * 0.04f);
      _spr.fillSmoothCircle(cx + (int)(r * 0.48f), cy - (int)(r * 0.40f), (int)fmaxf(2.f, r * 0.2f), w);
      _spr.fillSmoothRoundRect(x0, y0, q, q, (int)(r * 0.14f) + 1, w);
      int bw = (int)(q * 0.66f), bh = (int)fmaxf(2.f, q * 0.16f);
      _spr.fillRect(x0 + (q - bw) / 2, y0 + (int)(q * 0.2f), bw, bh, col);
      int sw = (int)fmaxf(2.f, q * 0.18f);
      _spr.fillRect(x0 + (q - sw) / 2, y0 + (int)(q * 0.2f), sw, (int)(q * 0.62f), col);
      break;
    }
    case NS_GROKBOT: {  // olhinhos da Sunny + sorriso
      int ew = (int)fmaxf(3.f, r * 0.30f), eh = (int)fmaxf(4.f, r * 0.52f);
      int gap = (int)(r * 0.30f);
      _spr.fillSmoothRoundRect(cx - gap - ew / 2, cy - (int)(r * 0.42f), ew, eh, ew / 2, w);
      _spr.fillSmoothRoundRect(cx + gap - ew / 2, cy - (int)(r * 0.42f), ew, eh, ew / 2, w);
      _spr.fillArc(cx, cy + (int)(r * 0.18f), (int)(r * 0.30f), (int)(r * 0.30f) + (int)fmaxf(2.f, r * 0.1f),
                   30, 150, w);
      break;
    }
    default: {  // sininho
      int bw = (int)(r * 0.9f);
      _spr.fillSmoothCircle(cx, cy - (int)(r * 0.1f), bw / 2, w);
      _spr.fillRect(cx - bw / 2, cy - (int)(r * 0.1f), bw, (int)(r * 0.38f), w);
      _spr.fillSmoothRoundRect(cx - (int)(r * 0.62f), cy + (int)(r * 0.22f), (int)(r * 1.24f),
                               (int)fmaxf(2.f, r * 0.14f), 2, w);
      _spr.fillSmoothCircle(cx, cy + (int)(r * 0.5f), (int)fmaxf(2.f, r * 0.13f), w);
      _spr.fillSmoothCircle(cx, cy - (int)(r * 0.58f), (int)fmaxf(1.f, r * 0.1f), w);
      break;
    }
  }
}

void Face::drawNotify(uint32_t now) {
  uint32_t t = now - _nStart;
  uint32_t col = _nSrc == NS_EMAIL ? COL_EMAIL : _nSrc == NS_TEAMS ? COL_TEAMS
               : _nSrc == NS_GROKBOT ? _accent : COL_GENERIC;
  uint32_t ringCol = _nPrio == NP_HIGH ? COL_HIGH : col;
  _spr.fillScreen(_bg);

  // anel de tempo: cheio ao chegar, esvazia ate sumir (sentido anti-horario a partir do topo)
  float left = 1.f - (float)t / (float)_nTtl;
  if (left < 0.f) left = 0.f;
  _spr.fillArc(CX, CX, RING_R0 + 2, RING_R1 - 1, 0, 360, lerpC(_bg, _muted, 0.14f));
  float deg = left * 360.f;
  if (deg >= 1.f) {
    float a0 = 270.f, a1 = 270.f + deg;
    if (a1 <= 360.f) _spr.fillArc(CX, CX, RING_R0, RING_R1, a0, a1, ringCol);
    else {
      _spr.fillArc(CX, CX, RING_R0, RING_R1, a0, 360.f, ringCol);
      _spr.fillArc(CX, CX, RING_R0, RING_R1, 0.f, a1 - 360.f, ringCol);
    }
    const float rm = (RING_R0 + RING_R1) / 2.f;
    _spr.fillSmoothCircle(CX, (int)lroundf(CX - rm), 3, ringCol);
    float a = (deg - 90.f) * DEG_TO_RAD;
    _spr.fillSmoothCircle((int)lroundf(CX + cosf(a) * rm), (int)lroundf(CX + sinf(a) * rm), 3, ringCol);
  }

  // halo: onda saindo do icone (a cada 1,6 s; 0,9 s se urgente)
  uint32_t period = _nPrio == NP_HIGH ? 900 : 1600;
  if (_nPrio != NP_LOW && t > POP_MS) {
    float ph = (float)((t - POP_MS) % period) / (float)period;
    int rr = (int)(BADGE_R + 3 + ph * 16.f);
    _spr.fillArc(CX, BADGE_Y, rr, rr + 2, 0, 360, lerpC(_bg, ringCol, 0.55f * (1.f - ph)));
  }

  // icone com "pulo" na chegada
  float k = t >= POP_MS ? 1.f : easeOutBack((float)t / POP_MS);
  if (k < 0.05f) k = 0.05f;
  drawNotifyIcon(CX, BADGE_Y, BADGE_R * k, col);
  // bolinha com a contagem quando tem mais na fila
  if (_nPending > 1 && t > POP_MS / 2) {
    int bx = CX + 19, by = BADGE_Y - 19;
    _spr.fillSmoothCircle(bx, by, 9, _bg);
    _spr.fillSmoothCircle(bx, by, 8, COL_HIGH);
    _spr.setFont(&fonts::efontJA_10);
    _spr.setTextDatum(middle_center);
    _spr.setTextColor(0xFFFFFF);
    _spr.drawString(String(_nPending > 9 ? 9 : _nPending), bx, by + 1);
  }

  // textos sobem e aparecem
  float f = t <= 80 ? 0.f : fminf(1.f, (float)(t - 80) / FADE_MS);
  float e = 1.f - (1.f - f) * (1.f - f);
  int dy = (int)lroundf((1.f - e) * 10.f);

  _spr.setFont(&fonts::efontJA_12);
  _spr.setTextDatum(middle_center);
  _spr.setTextColor(lerpC(_bg, col, e));
  _spr.drawString(sourceLabel(_nSrc), CX, 94 + dy);

  _spr.setFont(&fonts::efontJA_16);
  _spr.setTextDatum(top_center);
  uint32_t ink = lerpC(_bg, _ink, e);
  int y = 104 + dy;
  int nt = 0;
  for (int i = 0; i < 2; i++) {
    if (!_nTitle[i].length()) break;
    _spr.drawString(_nTitle[i], CX, y);
    _spr.drawString(_nTitle[i], CX + 1, y);  // "negrito"
    y += 20;
    nt++;
  }
  _spr.setFont(&fonts::efontJA_14);
  _spr.setTextColor(lerpC(_bg, lerpC(_ink, _muted, 0.45f), e));
  y = 104 + nt * 20 + 6 + dy;
  for (int i = 0; i < 3; i++) {
    if (!_nText[i].length()) break;
    _spr.drawString(_nText[i], CX, y);
    y += 18;
  }

  // dica discreta embaixo
  _spr.setFont(&fonts::efontJA_10);
  _spr.setTextDatum(middle_center);
  _spr.setTextColor(lerpC(_bg, _muted, 0.8f * e));
  _spr.drawString("toque para fechar", CX, 207);
}
