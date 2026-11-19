// Sunny — rosto fisico (Waveshare ESP32-S3-Touch-LCD-1.28)
// Mostra a expressao que o servidor manda e reage ao toque.
#include <Arduino.h>
#include <time.h>
#include <Preferences.h>
#include "display.h"
#include "face.h"
#include "net.h"
#include "mic_placeholder.h"
#include "ota.h"

static LGFX lcd;
static Face face;

static constexpr uint32_t FRAME_MS = 33;          // ~30 fps
static constexpr uint32_t LONG_PRESS_MS = 4000;   // segurar 4 s abre o portal

static uint32_t touchStart = 0;
static bool touching = false, longFired = false;
static int touchX = 0, touchY = 0;
static uint8_t tapCycle = 0;

static FaceConfig liveCfg;  // sticky: comeca nos defaults, so muda campo a campo
static uint32_t lastRxId = 0;
static bool seenRxId = false;

// ---- telas: rosto <-> relogio (arrasto horizontal); bolas no arrasto vertical --
// userView = o que o Leo escolheu (salvo na NVS), inclusive as bolas (0.8.0).
// peekUntil = rosto aparece por cima do relogio ou das bolas (recado / reacao).
// Gesto do tempo (0.8.1): TOQUE DUPLO parado no RELOGIO. Um toque so nao abre.
// Nao mexe no toque do rosto (reacao), no toque duplo do rosto (uso), no toque
// da notificacao (ack) nem no arrasto horizontal.
// Arrasto vertical (rosto ou relogio) abre as bolas; outro arrasto volta.
// Na tela de bolas o toque nao reage e nao manda /tap. Com o tempo na tela,
// outro toque (depois de 500 ms) ou ~20 s volta ao relogio; arrasto so fecha.
static View userView = VIEW_FACE;
static uint32_t peekUntil = 0;
static String lastText;            // ultimo texto do servidor ja visto
static bool seenServerView = false;
static String lastServerView;      // config.view (opcional) — so aplica quando muda
static int pendingDir = 0;         // direcao da proxima transicao
static bool pendingVert = false;   // true = desliza na vertical (entrada das bolas)
static View returnView = VIEW_WATCH;  // para onde as bolas voltam no arrasto

static constexpr uint32_t PEEK_MAX_MS = 15000;   // recado novo: rosto por ate 15 s
static constexpr uint32_t PEEK_MIN_MS = 4000;    // ... e pelo menos 4 s (se o texto sumir antes)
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

// ---- toque -----------------------------------------------------------------
// Gesto: rastreia inicio/fim do dedo (> 60 px no eixo dominante, < 900 ms).
// Horizontal alterna rosto/relogio; vertical abre ou fecha as bolas.
// Reforco: registrador do CST816S (0x01 cima, 0x02 baixo, 0x03 esquerda, 0x04 direita).
// Reacao do toque so dispara quando ja da para saber que NAO e arrasto.
static constexpr int SWIPE_MIN_DX = 60;
static constexpr int SWIPE_ARM_DX = 25;    // com o registrador de gesto confirmando
static constexpr uint32_t SWIPE_MAX_MS = 900;
static constexpr int STILL_PX = 14;         // ate aqui ainda e "parado"
static constexpr uint32_t HOLD_REACT_MS = 220;

// Toque duplo (0.5.0): 2o toque comecando ate 400 ms depois de soltar o 1o, perto dele,
// pede ao servidor uma leitura nova do uso semanal. O 1o toque reage normalmente
// (sem atraso); o 2o nao reage — vira o pedido de uso.
static constexpr uint32_t DOUBLE_TAP_MS = 400;
static constexpr int DOUBLE_TAP_PX = 60;
static uint32_t lastTapUp = 0;
static int lastTapX = 0, lastTapY = 0;
static View lastTapView = VIEW_FACE;
static bool dblCandidate = false;

// feedback do pedido de uso
static uint32_t usageAskedAt = 0;     // toque duplo feito, esperando a resposta
static String usageMsg;               // recado curto ("tente em 7 min")
static uint32_t usageMsgUntil = 0;

// Previsao: pedida so quando a tela abre. A resposta chega na task de rede.
static bool weatherWait = false;
static uint32_t weatherWaitSince = 0;

static void openWeather(uint32_t now) {
  face.showWeather(now);
  lastTapUp = 0;
  if (Net::status() == NET_ONLINE && !Net::otaActive()) {
    weatherWait = true;
    weatherWaitSince = now ? now : 1;
    Net::queueWeather();
    Serial.println("[ui] toque duplo no relogio -> tempo");
  } else {
    weatherWait = false;
    face.failWeather(now);
    Serial.println("[ui] tempo sem rede");
  }
}

// ---- notificacoes (0.6.0) ---------------------------------------------------
// O servidor manda a 1a pendente em /state ("notify"). Mostra por ttl_s; toque
// (ou arrasto) fecha antes. Os dois casos mandam POST /notify/ack.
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
  Serial.printf("[notify] #%lu fechada (%s)\n", (unsigned long)notifShownId, reason);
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
  if (face.view() != VIEW_FACE || !touchAllowed()) return;  // watchface: toque nao reage
  face.startReaction((Reaction)(tapCycle % RX_COUNT), now);
  tapCycle = (uint8_t)((tapCycle + 1) % RX_COUNT);
  face.update(now);
  face.render(now);
}

// dx/dy: o eixo que nao e o gesto fica 0. Horizontal segue alternando rosto e
// relogio. Vertical (e qualquer arrasto com as bolas na tela) entra ou sai delas.
static void onSwipe(int dx, int dy, uint32_t now) {
  if (!touchAllowed()) return;
  if (face.notifyOn()) {  // arrastar tambem fecha a notificacao (sem trocar de tela)
    dismissNotify("swipe", now);
    return;
  }
  if (face.weatherOn()) {  // fecha a previsao e fica na tela de baixo (o relogio)
    face.hideWeather(now);
    weatherWait = false;
    Serial.println("[ui] arrasto fecha o tempo");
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
    if (vertical) pendingDir = dy < 0 ? +1 : -1;  // dedo p/ cima -> tela entra por baixo
    else pendingDir = dx < 0 ? +1 : -1;
    face.cancelReaction();
    saveView(userView);
    Serial.printf("[ui] arrasto -> %s\n", viewName(userView));
    return;
  }
  userView = (shown == VIEW_FACE) ? VIEW_WATCH : VIEW_FACE;
  peekUntil = 0;
  pendingVert = false;
  pendingDir = dx < 0 ? +1 : -1;  // arrastou p/ esquerda -> tela nova entra pela direita
  face.cancelReaction();
  saveView(userView);
  Serial.printf("[ui] arrasto dx=%d -> %s\n", dx, viewName(userView));
}

static void handleTouch(uint32_t now) {
  lgfx::touch_point_t tp;
  bool down = lcd.getTouch(&tp) > 0;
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
    // segurando parado: reage como antes (sem esperar soltar)
    // (2o toque de um possivel duplo: so reage se segurar mais, ai deixa de ser duplo)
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
    bool gestUD = (gestSeen == 0x01 || gestSeen == 0x02) && gestChanged;  // CST816S: cima / baixo
    bool swipeH = !longFired && dur < SWIPE_MAX_MS &&
                  ((abs(dx) >= SWIPE_MIN_DX && horiz) || (gestLR && abs(dx) >= SWIPE_ARM_DX && horiz));
    bool swipeV = !longFired && dur < SWIPE_MAX_MS &&
                  ((abs(dy) >= SWIPE_MIN_DX && vert) || (gestUD && abs(dy) >= SWIPE_ARM_DX && vert));
    if (swipeH || swipeV) {
      if (reacted) face.cancelReaction();  // (raro) segurou parado e depois arrastou
      if (swipeH) onSwipe(dx != 0 ? dx : (gestSeen == 0x03 ? -1 : 1), 0, now);
      else onSwipe(0, dy != 0 ? dy : (gestSeen == 0x01 ? -1 : 1), now);
    } else if (!longFired && dur < 800 && maxMove <= STILL_PX * 2) {
      // toque curto: com notificacao na tela = fechar (ack); senao reage e avisa o servidor
      if (face.notifyOn()) {
        dismissNotify("tap", now);
        lastTapUp = 0;
      } else if (face.weatherOn()) {
        if (face.weatherTapCloses(now)) {
          face.hideWeather(now);
          weatherWait = false;
          Serial.println("[ui] toque -> fecha tempo");
        }
        lastTapUp = 0;
      } else if (face.view() == VIEW_WATCH && touchAllowed()) {
        // 0.8.1: um toque so no relogio nao abre o tempo (confundia com outros gestos).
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
        lastTapUp = 0;  // toque nas bolas nao reage e nao manda /tap
      } else if (face.view() == VIEW_FACE && touchAllowed()) {
        if (dblCandidate && !reacted) {
          lastTapUp = 0;  // um triplo nao vira dois duplos
          usageAskedAt = now ? now : 1;
          usageMsgUntil = 0;
          Net::queueUsageRefresh(touchX, touchY);
          Serial.println("[ui] toque duplo -> atualizar uso");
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
  lcd.setBrightness(200);
  lcd.fillScreen(0xFAF7F2u);
  if (!face.begin(&lcd)) {
    lcd.setTextColor(TFT_RED);
    lcd.drawString("sem memoria p/ sprite", 40, 110);
    for (;;) delay(1000);
  }
  userView = loadView();
  returnView = userView == VIEW_BALLS ? VIEW_WATCH : userView;
#ifdef SUNNY_QEMU
  userView = VIEW_WATCH;  // teste no QEMU: comeca no relogio
  returnView = VIEW_WATCH;
#endif
  face.setView(userView, 0, millis());
  Ota::setDisplayReady();
  Mic::begin();  // placeholder, nao faz nada ainda
  Net::begin();
}

void loop() {
  static uint32_t lastFrame = 0;
  uint32_t now = millis();
  Net::loop();
  handleTouch(now);

  if (now - lastFrame < FRAME_MS) {
    delay(1);
    return;
  }
  lastFrame = now;

  // 1) decide expressao + legenda
  Expr expr = EX_IDLE;
  String caption;
  NetStatus ns = Net::status();
  RemoteState rs;
  bool offline = false;

  if (Net::otaActive()) ns = NET_CONNECTING;  // desenhado abaixo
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
        // recado novo enquanto esta na watchface -> mostra o rosto um pouco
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
          // Primeiro id visto so e registrado (evita repetir a ultima reacao no boot).
          if (seenRxId && rs.reactionId != lastRxId && rs.reactionOk) {
            face.startReaction(rs.reaction, now);
            if (userView != VIEW_FACE) {  // reacao remota aparece no rosto e volta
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
  // A reacao local e desenhada pelo Face e nao e sobrescrita pelo poll.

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

  // anel do uso semanal (so no rosto; some sem dado do servidor)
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

  // notificacao: mostra a pendente do servidor (nunca durante portal/OTA/sem URL)
  {
    bool blocked = Net::otaActive() || ns == NET_PORTAL || ns == NET_NO_URL;
    if (face.notifyOn() && (blocked || face.notifyExpired(now))) {
      if (blocked) {  // nao confirma: volta a aparecer depois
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
      Serial.printf("[notify] #%lu %s: %s\n", (unsigned long)rs.notifyId, rs.notifySource.c_str(),
                    rs.notifyTitle.c_str());
    }
  }

  // previsao: resultado do GET /weather, desiste se demorar, some sozinha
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

  // 2) qual tela mostrar
  if (peeking(now) && !caption.length() && !face.reacting(now) && now - peekStart >= PEEK_MIN_MS)
    peekUntil = 0;  // recado sumiu: volta ao relogio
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

  // 3) anima e desenha (sprite inteiro -> sem flicker)
  face.update(now);
  face.render(now);
}
