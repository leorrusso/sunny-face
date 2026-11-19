#pragma once
#include <Arduino.h>
#include "face.h"

// Estado vindo do endpoint (GET {base}/state)
struct RemoteState {
  Expr expr = EX_IDLE;
  String text;
  uint32_t until = 0;   // epoch (s); 0 = sem prazo

  // Campos opcionais de config: flags dizem se vieram neste poll.
  // Se um campo vier omitido, o firmware mantem o valor anterior
  // (comecando nos defaults: accent #7C3AED, theme light, clock off).
  bool cfgAccent = false;
  bool cfgTheme = false;
  bool cfgClock = false;
  bool cfgView = false;   // config.view opcional: "face" | "watch" | "balls"
  String view;
  uint32_t accent = 0x7C3AED;
  bool dark = false;
  bool clock = false;

  // Dispara reacao uma vez quando "id" muda (nao e o indice da reacao).
  bool hasReaction = false;
  bool reactionOk = false;
  uint32_t reactionId = 0;
  Reaction reaction = RX_HAPPY;

  // Uso semanal (objeto "usage" do /state, desde a 0.5.0). pct < 0 = sem dado.
  bool hasUsage = false;
  float usagePct = -1.f;
  bool usageRefreshing = false;

  // Notificacao pendente (objeto "notify" do /state, desde a 0.6.0). notifyId 0 = nenhuma.
  uint32_t notifyId = 0;
  String notifySource, notifyTitle, notifyText, notifyPriority;
  uint32_t notifyTtl = 20;  // s na tela
  int notifyPending = 0;
};

// Resposta do servidor ao toque duplo (POST /tap event "usage_refresh")
enum UsageResult : uint8_t {
  UR_NONE = 0,
  UR_STARTED,        // pedido enviado para a rotina
  UR_RATE_LIMITED,   // pediu ha menos de 10 min (retryIn = segundos)
  UR_NOT_CONFIGURED, // webhook nao configurado na pagina
  UR_FAILED          // sem resposta / HTTP != 200
};

enum NetStatus : uint8_t {
  NET_CONNECTING,   // tentando Wi-Fi salvo
  NET_PORTAL,       // portal de configuracao aberto (AP "Sunny-XXXX")
  NET_NO_URL,       // Wi-Fi ok, mas URL do endpoint nao configurada
  NET_ONLINE,       // ultimo poll OK
  NET_OFFLINE       // sem Wi-Fi ou endpoint inacessivel
};

namespace Net {
void begin();                 // carrega NVS, sobe WiFiManager (nao bloqueante) e a task de rede
void loop();                  // chamar no loop() — atende o portal
void startPortal();           // abre o portal sob demanda (toque longo)
NetStatus status();
String apName();
bool getState(RemoteState& out);  // copia o ultimo estado valido; false se nunca recebeu
void queueTap(int x, int y);      // POST {base}/tap em segundo plano (falhas ignoradas)
void queueUsageRefresh(int x, int y);  // POST /tap {"event":"usage_refresh"} (toque duplo)
// Resultado do ultimo pedido de uso; true uma vez por resposta.
bool takeUsageResult(UsageResult& r, uint32_t& retryIn);
// Confirma a notificacao (POST /notify/ack). reason: "tap" | "timeout" | "swipe".
void queueNotifyAck(uint32_t id, const char* reason);

// Previsao sob demanda (GET /weather), pedida quando o relogio e tocado.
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
bool takeWeather(WeatherInfo& out);  // true uma vez por resposta
bool otaActive();                 // baixando/gravando firmware novo
int otaProgress();                // 0..100
}
