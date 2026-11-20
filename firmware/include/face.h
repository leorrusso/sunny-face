#pragma once
#include <Arduino.h>
#include "balls.h"
#include "display.h"

// Expressoes suportadas (nomes iguais aos do JSON do endpoint)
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
// Aceita nomes em ingles e apelidos em pt-BR ("feliz", "triste"...). Desconhecido -> EX_IDLE.
Expr exprFromName(const char* s);

// Reacoes locais (toque na tela ou config.reaction do servidor).
// Nao fazem parte de "expression" do GET /state.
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
// Aceita ingles e pt-BR. Desconhecido -> RX_COUNT (invalido).
Reaction reactionFromName(const char* s);

// Aparencia vinda de config (ou defaults do firmware).
struct FaceConfig {
  uint32_t accent = 0x7C3AED;  // cor de destaque
  bool dark = false;           // theme: "dark" ou "light"
  bool clock = false;          // relogio HH:MM no idle sem legenda
};

// Telas salvas na NVS: rosto, relogio, bolas (0.8.0).
// Arrasto horizontal alterna rosto <-> relogio. Arrasto vertical abre as bolas.
// A previsao (0.7.0) nao e uma View salva: e um overlay por cima do relogio.
enum View : uint8_t { VIEW_FACE = 0, VIEW_WATCH = 1, VIEW_BALLS = 2 };

// Condicoes do GET /weather. O servidor manda o nome; o rotulo pt-BR vem junto.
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

// Notificacoes (desde a 0.6.0): fonte define icone e cor.
enum NotifySource : uint8_t { NS_GENERIC = 0, NS_EMAIL, NS_TEAMS, NS_GROKBOT };
enum NotifyPrio : uint8_t { NP_LOW = 0, NP_NORMAL, NP_HIGH };
NotifySource notifySourceFromName(const char* s);
NotifyPrio notifyPrioFromName(const char* s);

// Indicador de rede desenhado na watchface
enum WatchNet : uint8_t { WN_ONLINE = 0, WN_CONNECTING, WN_OFFLINE };

// Parametros continuos do rosto. Tudo e interpolado entre expressoes,
// entao as transicoes ficam suaves. ESPELHADO em tools/preview.py — se
// mudar aqui, mude la tambem.
struct FaceParams {
  float eyeW, eyeH, eyeY, eyeGap, radius;
  float lookX, lookY;
  float happy;   // 0..1  recorte em arco (olhos "^ ^")
  float sad;     // px    inclinacao da palpebra (cantos externos caidos)
  float blush;   // 0..1  bochechas
  float mouth;   // -1 tristinho, 0 nada, +1 sorriso
};

class Face {
 public:
  bool begin(LGFX* lcd);
  void setExpression(Expr e);
  Expr expression() const { return _expr; }
  void setCaption(const String& text);   // max ~40 caracteres, quebra em 2 linhas
  void setOffline(bool off) { _offline = off; }
  void setConfig(const FaceConfig& cfg);
  void setProgress(int pct) { _progress = pct; }  // anel de progresso (OTA); -1 = esconde
  // Anel do uso semanal na borda do rosto. pct < 0 = sem anel. refreshing = pulsa.
  // note: texto pequeno embaixo ("" = mostra "8%"), ex.: "atualizando uso...".
  void setUsage(float pct, bool refreshing, const String& note);
  const FaceConfig& config() const { return _cfg; }
  void startReaction(Reaction r, uint32_t nowMs);  // encaixa na hora (~1 quadro)
  void cancelReaction();                           // volta a interpolar a expressao
  bool reacting(uint32_t nowMs) const { return _rxUntil != 0 && nowMs < _rxUntil; }
  void update(uint32_t nowMs);           // avanca animacao
  void render(uint32_t nowMs);           // desenha no sprite e envia para a tela
  // Modo sono (0.8.2): olhos fechados, respiracao lenta, zZz. Nao mexe na
  // expressao, na tela salva nem na reacao — acordar volta ao render() normal.
  void renderNap(uint32_t nowMs);

  // dir: +1 = tela nova entra pela direita (ou por baixo, se vertical),
  // -1 = entra pela esquerda (ou por cima), 0 = troca sem animacao.
  void setView(View v, int dir, uint32_t nowMs, bool vertical = false);
  View view() const { return _view; }
  void setWatchNet(WatchNet n) { _wnet = n; }

  // Tela de notificacao (por cima do rosto e do relogio). ttlMs = quanto fica na tela.
  void showNotify(NotifySource src, NotifyPrio prio, const String& title, const String& text, uint32_t ttlMs,
                  int pending, uint32_t nowMs);
  void hideNotify(uint32_t nowMs);  // desliza de volta para o rosto/relogio
  bool notifyOn() const { return _nOn; }
  bool notifyExpired(uint32_t nowMs) const { return _nOn && nowMs - _nStart >= _nTtl; }

  // Previsao (0.7.0). Abre por cima da watchface; toque de novo ou o prazo devolve o relogio.
  void showWeather(uint32_t nowMs);
  void hideWeather(uint32_t nowMs);
  bool weatherOn() const { return _wOn; }
  bool weatherLoading() const { return _wOn && _wPhase == WP_LOADING; }
  bool weatherExpired(uint32_t nowMs) const;
  // O toque que abre (e um segundo toque imediato) nao fecha.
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
  LGFX_Sprite* _old = nullptr;  // copia do ultimo quadro p/ transicao (PSRAM)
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
  int _winkSide = 1;  // +1 direita, -1 esquerda (alterna)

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
