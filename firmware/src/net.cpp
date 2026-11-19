// Rede: Wi-Fi via portal cativo (WiFiManager), configuracao em NVS,
// polling HTTPS do estado e POST de toques. Nenhuma credencial fica no codigo.
#include "net.h"
#include <WiFi.h>
#include <WiFiManager.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <time.h>
#include <Update.h>
#include <mbedtls/sha256.h>
#include "ota.h"

// Bundle de CAs raiz (Mozilla, gerado por tools/gen_crt_bundle.py) embutido no binario
extern const uint8_t rootca_crt_bundle_start[] asm("_binary_data_cert_x509_crt_bundle_bin_start");

namespace {
constexpr uint32_t POLL_MS = 3000;
constexpr uint16_t HTTP_TIMEOUT_MS = 2500;
constexpr int FAILS_TO_OFFLINE = 2;
constexpr uint32_t OTA_CHECK_MS = 10UL * 60UL * 1000UL;   // checa versao nova a cada 10 min
constexpr uint32_t OTA_MAX_SIZE = 6553600;                // particao app0/app1 (6400K)
constexpr uint32_t OTA_STALL_MS = 20000;                  // sem bytes por 20 s = falha

// Firmware anunciado pelo servidor em /state ("firmware")
struct FwInfo {
  bool has = false;      // veio o objeto
  bool hasId = false;
  uint32_t id = 0;       // contador do botao "Atualizar agora"
  String version, sha256, url;
  uint32_t size = 0;
};
FwInfo fw;
volatile bool otaOn = false;
volatile int otaPct = 0;

WiFiManager wm;
Preferences prefs;
char urlBuf[201] = "";
String baseUrl, token, ap;
WiFiManagerParameter* pUrl = nullptr;
WiFiManagerParameter* pToken = nullptr;

SemaphoreHandle_t mtx;
RemoteState state;
bool haveState = false;
volatile NetStatus st = NET_CONNECTING;
volatile bool portalOn = false;
volatile bool tapPending = false;
volatile int tapX = 0, tapY = 0;
volatile bool usagePending = false;
volatile int usageX = 0, usageY = 0;
volatile bool usageResultNew = false;
volatile uint8_t usageResult = UR_NONE;
volatile uint32_t usageRetryIn = 0;
bool timeStarted = false;

// previsao (GET /weather): um pedido por vez, resposta lida no loop da tela
constexpr uint16_t WEATHER_HTTP_MS = 6000;
volatile bool weatherPending = false;
volatile uint32_t weatherGen = 0;
Net::WeatherInfo weatherSlot;
volatile bool weatherReady = false;

static void copyFit(char* dst, size_t n, const char* src) {
  if (!src) src = "";
  size_t i = 0;
  while (src[i] && i + 1 < n) {
    unsigned char c = (unsigned char)src[i];
    size_t len = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : 4;
    if (i + len >= n) break;
    bool ok = true;
    for (size_t k = 0; k < len; k++)
      if (!src[i + k]) {
        ok = false;
        break;
      }
    if (!ok) break;
    for (size_t k = 0; k < len; k++) dst[i + k] = src[i + k];
    i += len;
  }
  dst[i] = 0;
}

static bool readTemp(JsonVariantConst v, int& out) {
  if (v.isNull() || v.is<bool>()) return false;
  if (!(v.is<int>() || v.is<long>() || v.is<float>() || v.is<double>())) return false;
  float f = v.as<float>();
  if (f != f) return false;  // NaN
  out = (int)(f >= 0.f ? f + 0.5f : f - 0.5f);
  return true;
}

// acks de notificacao (fila pequena; a task de rede manda)
struct AckItem { uint32_t id; char reason[8]; };
constexpr int ACK_Q = 4;
AckItem ackQ[ACK_Q];
volatile int ackHead = 0, ackTail = 0;
portMUX_TYPE ackMux = portMUX_INITIALIZER_UNLOCKED;

String endpoint(const char* path) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  String b = baseUrl;
  xSemaphoreGive(mtx);
  while (b.endsWith("/")) b.remove(b.length() - 1);
  return b + path;
}

void loadPrefs() {
  prefs.begin("sunny", true);
  baseUrl = prefs.getString("url", "");
  token = prefs.getString("token", "");
  prefs.end();
  baseUrl.toCharArray(urlBuf, sizeof(urlBuf));
}

void saveParams() {
  String u = pUrl ? String(pUrl->getValue()) : baseUrl;
  String t = pToken ? String(pToken->getValue()) : "";
  u.trim();
  t.trim();
  prefs.begin("sunny", false);
  prefs.putString("url", u);
  xSemaphoreTake(mtx, portMAX_DELAY);
  if (t == "-") {               // "-" apaga o token salvo
    prefs.remove("token");
    token = "";
  } else if (t.length()) {      // vazio = mantem o token atual
    prefs.putString("token", t);
    token = t;
  }
  baseUrl = u;
  xSemaphoreGive(mtx);
  prefs.end();
  Serial.println("[net] configuracao salva (token nao e exibido)");
}

bool parseHexColor(const char* s, uint32_t& out) {
  if (!s || !*s) return false;
  if (*s == '#') s++;
  unsigned v = 0;
  for (int i = 0; i < 6; i++) {
    char c = s[i];
    if (!c) return false;
    int n;
    if (c >= '0' && c <= '9') n = c - '0';
    else if (c >= 'a' && c <= 'f') n = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') n = c - 'A' + 10;
    else return false;
    v = (v << 4) | (unsigned)n;
  }
  if (s[6] != 0) return false;
  out = v;
  return true;
}

uint32_t parseUntil(JsonVariantConst v) {
  if (v.is<uint32_t>() || v.is<int64_t>()) {
    int64_t n = v.as<int64_t>();
    if (n > 100000000000LL) n /= 1000;  // aceita milissegundos
    return n > 0 ? (uint32_t)n : 0;
  }
  if (v.is<const char*>()) {  // ISO 8601 UTC: 2026-11-18T19:30:00Z
    int Y, M, D, h, m, s = 0;
    if (sscanf(v.as<const char*>(), "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &s) >= 5) {
      // dias desde 1970 (algoritmo civil -> dias)
      Y -= M <= 2;
      int era = (Y >= 0 ? Y : Y - 399) / 400;
      unsigned yoe = (unsigned)(Y - era * 400);
      unsigned doy = (153 * (M + (M > 2 ? -3 : 9)) + 2) / 5 + D - 1;
      unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
      int64_t days = (int64_t)era * 146097 + (int64_t)doe - 719468;
      return (uint32_t)(days * 86400 + h * 3600 + m * 60 + s);
    }
  }
  return 0;
}

bool doRequest(HTTPClient& http, WiFiClient*& cli, const String& url, uint16_t timeoutMs = HTTP_TIMEOUT_MS) {
  static WiFiClientSecure tls;
  static WiFiClient plain;
  if (url.startsWith("https://")) {
    tls.setCACertBundle(rootca_crt_bundle_start);
    cli = &tls;
  } else {
    cli = &plain;  // http:// so faz sentido em rede local
  }
  http.setConnectTimeout(timeoutMs);
  http.setTimeout(timeoutMs);
  if (!http.begin(*cli, url)) return false;
  http.addHeader("Accept", "application/json");
  http.addHeader("X-Sunny-Device", ap);
  http.addHeader("X-Sunny-FW", SUNNY_FW_VERSION);
  xSemaphoreTake(mtx, portMAX_DELAY);
  String tk = token;
  xSemaphoreGive(mtx);
  if (tk.length()) http.addHeader("Authorization", "Bearer " + tk);
  return true;
}

void parseNotify(JsonVariantConst v, RemoteState& s) {
  s.notifyId = 0;
  if (!v.is<JsonObjectConst>()) return;
  JsonObjectConst n = v.as<JsonObjectConst>();
  int64_t id = n["id"] | (int64_t)0;
  if (id <= 0) return;
  s.notifyId = (uint32_t)id;
  s.notifySource = String(n["source"] | "generic");
  s.notifyTitle = String(n["title"] | "");
  s.notifyText = String(n["text"] | "");
  s.notifyPriority = String(n["priority"] | "normal");
  int ttl = n["ttl_s"] | 20;
  s.notifyTtl = ttl < 3 ? 3 : (ttl > 600 ? 600 : ttl);
  s.notifyPending = n["pending"] | 1;
}

void poll(int& fails) {
  HTTPClient http;
  WiFiClient* cli;
  if (!doRequest(http, cli, endpoint("/state"))) { fails++; return; }
  int code = http.GET();
  bool ok = false;
  if (code == 200 && http.getSize() < 8192) {
    JsonDocument doc;
    if (!deserializeJson(doc, http.getString())) {
      RemoteState s;
      s.expr = exprFromName(doc["expression"] | "idle");
      s.text = String(doc["text"] | "");
      s.until = parseUntil(doc["until"]);
      if (doc["config"].is<JsonObject>()) {
        JsonObjectConst c = doc["config"];
        if (c["accent"].is<const char*>()) {
          uint32_t col;
          if (parseHexColor(c["accent"].as<const char*>(), col)) {
            s.accent = col;
            s.cfgAccent = true;
          }
        }
        if (!c["theme"].isNull()) {
          String th = String(c["theme"] | "light");
          th.trim();
          th.toLowerCase();
          s.dark = (th == "dark" || th == "escuro");
          s.cfgTheme = true;
        }
        if (!c["clock"].isNull()) {
          s.clock = c["clock"].as<bool>();
          s.cfgClock = true;
        }
        if (c["view"].is<const char*>()) {
          String v = c["view"].as<const char*>();
          v.trim();
          v.toLowerCase();
          if (v == "watch" || v == "relogio" || v == "relógio") s.view = "watch";
          else if (v == "balls" || v == "bolas") s.view = "balls";
          else s.view = "face";
          s.cfgView = true;
        }
        if (c["reaction"].is<JsonObject>()) {
          JsonObjectConst r = c["reaction"];
          s.hasReaction = !r["id"].isNull();
          if (s.hasReaction) {
            int64_t id = r["id"].as<int64_t>();
            s.reactionId = id < 0 ? 0 : (uint32_t)id;
          }
          const char* nm = r["name"] | "";
          s.reaction = reactionFromName(nm);
          s.reactionOk = s.reaction < RX_COUNT;
        }
      }
      if (doc["usage"].is<JsonObject>()) {
        JsonObjectConst u = doc["usage"];
        s.hasUsage = true;
        s.usagePct = u["pct"].is<float>() ? u["pct"].as<float>() : -1.f;
        s.usageRefreshing = u["refreshing"] | false;
      }
      parseNotify(doc["notify"], s);
      FwInfo f;
      if (doc["firmware"].is<JsonObject>()) {
        JsonObjectConst o = doc["firmware"];
        f.has = true;
        f.hasId = !o["id"].isNull();
        if (f.hasId) {
          int64_t id = o["id"].as<int64_t>();
          f.id = id < 0 ? 0 : (uint32_t)id;
        }
        f.version = String(o["version"] | "");
        f.sha256 = String(o["sha256"] | "");
        f.sha256.toLowerCase();
        f.url = String(o["url"] | "");
        f.size = o["size"] | 0;
      }
      fw = f;
      xSemaphoreTake(mtx, portMAX_DELAY);
      state = s;
      haveState = true;
      xSemaphoreGive(mtx);
      ok = true;
    }
  }
  http.end();
  if (ok) Ota::onPollOk();
  if (ok) fails = 0; else fails++;
  if (!ok) Serial.printf("[net] poll falhou (HTTP %d)\n", code);
}

void postTap(int x, int y) {
  HTTPClient http;
  WiFiClient* cli;
  if (!doRequest(http, cli, endpoint("/tap"))) return;
  http.addHeader("Content-Type", "application/json");
  char body[160];
  snprintf(body, sizeof(body),
           "{\"event\":\"tap\",\"x\":%d,\"y\":%d,\"device\":\"%s\",\"uptime_ms\":%lu,\"fw\":\"%s\"}", x, y,
           ap.c_str(), (unsigned long)millis(), SUNNY_FW_VERSION);
  http.POST((uint8_t*)body, strlen(body));  // resultado ignorado de proposito
  http.end();
}

// Toque duplo: pede ao servidor para chamar a rotina que le o uso semanal.
// A resposta diz se comecou, se esta no limite de 10 min ou se falta o webhook.
void postUsageRefresh(int x, int y) {
  HTTPClient http;
  WiFiClient* cli;
  UsageResult r = UR_FAILED;
  uint32_t retry = 0;
  if (doRequest(http, cli, endpoint("/tap"))) {
    http.addHeader("Content-Type", "application/json");
    char body[180];
    snprintf(body, sizeof(body),
             "{\"event\":\"usage_refresh\",\"x\":%d,\"y\":%d,\"device\":\"%s\",\"uptime_ms\":%lu,\"fw\":\"%s\"}",
             x, y, ap.c_str(), (unsigned long)millis(), SUNNY_FW_VERSION);
    int code = http.POST((uint8_t*)body, strlen(body));
    if (code == 200 && http.getSize() < 4096) {
      JsonDocument doc;
      if (!deserializeJson(doc, http.getString())) {
        String res = String(doc["usage_refresh"] | "");
        if (res == "started") r = UR_STARTED;
        else if (res == "rate_limited") r = UR_RATE_LIMITED;
        else if (res == "not_configured") r = UR_NOT_CONFIGURED;
        retry = doc["retry_in"] | 0;
        if (doc["usage"].is<JsonObject>()) {
          xSemaphoreTake(mtx, portMAX_DELAY);
          if (haveState) {
            state.hasUsage = true;
            if (doc["usage"]["pct"].is<float>()) state.usagePct = doc["usage"]["pct"].as<float>();
            state.usageRefreshing = doc["usage"]["refreshing"] | false;
          }
          xSemaphoreGive(mtx);
        }
      }
    }
    http.end();
    Serial.printf("[uso] pedido de atualizacao: HTTP %d -> %d\n", code, (int)r);
  }
  usageRetryIn = retry;
  usageResult = r;
  usageResultNew = true;
}

// GET {base}/weather — so quando a tela de previsao abre. Bloqueia a task de rede
// por no maximo WEATHER_HTTP_MS (o /state espera); o cache do servidor deixa o
// segundo toque rapido.
void fetchWeather() {
  xSemaphoreTake(mtx, portMAX_DELAY);
  uint32_t gen = weatherGen;
  xSemaphoreGive(mtx);

  Net::WeatherInfo info;
  HTTPClient http;
  WiFiClient* cli = nullptr;
  int code = -1;
  if (doRequest(http, cli, endpoint("/weather"), WEATHER_HTTP_MS)) {
    code = http.GET();
    int sz = http.getSize();
    if (code == 200 && (sz < 0 || sz < 4096)) {
      String body = http.getString();
      if (body.length() > 0 && body.length() < 4096) {
        JsonDocument doc;
        if (!deserializeJson(doc, body) && (doc["ok"] | false)) {
          int t = 0;
          if (readTemp(doc["temp"], t)) {
            info.ok = true;
            info.temp = t;
            int m = 0;
            if (readTemp(doc["temp_min"], m)) {
              info.hasMin = true;
              info.tempMin = m;
            }
            if (readTemp(doc["temp_max"], m)) {
              info.hasMax = true;
              info.tempMax = m;
            }
            const char* cond = doc["condition"] | "";
            const char* label = doc["label"] | "";
            const char* place = doc["place"] | "";
            copyFit(info.condition, sizeof(info.condition), cond);
            copyFit(info.label, sizeof(info.label), label);
            copyFit(info.place, sizeof(info.place), place);
          }
        }
      }
    }
    http.end();
  }
  Serial.printf("[weather] HTTP %d ok=%d %s\n", code, info.ok ? 1 : 0, info.condition);

  xSemaphoreTake(mtx, portMAX_DELAY);
  if (gen == weatherGen) {
    weatherSlot = info;
    weatherReady = true;
  }
  xSemaphoreGive(mtx);
}

// POST {base}/notify/ack — a resposta ja traz a proxima notificacao (sem esperar o poll)
void postNotifyAck(uint32_t id, const char* reason) {
  HTTPClient http;
  WiFiClient* cli;
  if (!doRequest(http, cli, endpoint("/notify/ack"))) return;
  http.addHeader("Content-Type", "application/json");
  char body[96];
  snprintf(body, sizeof(body), "{\"id\":%lu,\"reason\":\"%s\"}", (unsigned long)id, reason);
  int code = http.POST((uint8_t*)body, strlen(body));
  if (code == 200 && http.getSize() < 4096) {
    JsonDocument doc;
    if (!deserializeJson(doc, http.getString())) {
      xSemaphoreTake(mtx, portMAX_DELAY);
      if (haveState) parseNotify(doc["notify"], state);
      xSemaphoreGive(mtx);
    }
  }
  http.end();
  Serial.printf("[notify] ack #%lu (%s) -> HTTP %d\n", (unsigned long)id, reason, code);
}

// POST {base}/firmware/status — o que aconteceu com a atualizacao (resultado ignorado)
void postStatus(const String& status, const String& ver, const String& detail) {
  HTTPClient http;
  WiFiClient* cli;
  if (!doRequest(http, cli, endpoint("/firmware/status"))) return;
  http.addHeader("Content-Type", "application/json");
  JsonDocument d;
  d["device"] = ap;
  d["fw"] = SUNNY_FW_VERSION;
  d["partition"] = Ota::partitionLabel();
  d["status"] = status;
  d["version"] = ver;
  d["detail"] = detail;
  d["pct"] = (int)otaPct;
  String body;
  serializeJson(d, body);
  http.POST(body);
  http.end();
  Serial.printf("[ota] status %s %s %s\n", status.c_str(), ver.c_str(), detail.c_str());
}

String absUrl(const String& u) {
  if (u.startsWith("http://") || u.startsWith("https://")) return u;
  if (u.startsWith("/")) return endpoint(u.c_str());
  return endpoint(("/" + u).c_str());
}

// Baixa e grava na particao livre. So troca a particao de boot se tamanho e SHA-256
// baterem (e o Update.end() validar a imagem). Retorna "" se ok, senao o motivo.
String doOta(const FwInfo& f) {
  if (!f.version.length() || f.size == 0 || f.size > OTA_MAX_SIZE || f.sha256.length() != 64)
    return "anuncio de firmware invalido";
  HTTPClient http;
  WiFiClient* cli;
  if (!doRequest(http, cli, absUrl(f.url.length() ? f.url : ("/firmware/download/" + f.version))))
    return "url invalida";
  http.setTimeout(15000);
  int code = http.GET();
  if (code != 200) {
    http.end();
    return "download HTTP " + String(code);
  }
  int len = http.getSize();
  if (len != (int)f.size) {
    http.end();
    return "tamanho diferente (" + String(len) + " != " + String(f.size) + ")";
  }
  if (!Update.begin(f.size, U_FLASH)) {
    http.end();
    return String("Update.begin: ") + Update.errorString();
  }
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts_ret(&sha, 0);
  static uint8_t buf[4096];
  WiFiClient* stream = http.getStreamPtr();
  uint32_t got = 0, lastData = millis();
  String err;
  while (got < f.size) {
    size_t avail = stream->available();
    if (avail) {
      size_t want = f.size - got;
      if (want > sizeof(buf)) want = sizeof(buf);
      if (avail < want) want = avail;
      int n = stream->readBytes(buf, want);
      if (n <= 0) continue;
      mbedtls_sha256_update_ret(&sha, buf, n);
      if (Update.write(buf, n) != (size_t)n) {
        err = String("gravacao: ") + Update.errorString();
        break;
      }
      got += n;
      otaPct = (int)((uint64_t)got * 100 / f.size);
      lastData = millis();
    } else {
      if (!http.connected() && !stream->available()) {
        err = "conexao caiu em " + String(got) + " bytes";
        break;
      }
      if (millis() - lastData > OTA_STALL_MS) {
        err = "download parado em " + String(got) + " bytes";
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(5));
    }
  }
  http.end();
  uint8_t dig[32];
  mbedtls_sha256_finish_ret(&sha, dig);
  mbedtls_sha256_free(&sha);
  if (err.length()) {
    Update.abort();
    return err;
  }
  char hex[65];
  for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", dig[i]);
  if (f.sha256 != hex) {
    Update.abort();
    return "SHA-256 nao confere";
  }
  if (!Update.end()) {  // valida a imagem e define a particao de boot
    return String("Update.end: ") + Update.errorString();
  }
  return "";
}

void netTask(void*) {
  int fails = 0;
  uint32_t lastPoll = 0;
  uint32_t lastOtaCheck = 0;
  bool otaChecked = false, seenOtaId = false;
  uint32_t lastOtaId = 0;
  for (;;) {
    Ota::tick(portalOn);
    bool wifi = WiFi.status() == WL_CONNECTED;
    if (wifi && !timeStarted) {
      configTzTime("<-03>3", "pool.ntp.org", "time.google.com");
      timeStarted = true;
    }
    xSemaphoreTake(mtx, portMAX_DELAY);
    bool hasUrl = baseUrl.length() > 0;
    xSemaphoreGive(mtx);
    if (portalOn) {
      st = NET_PORTAL;
    } else if (!wifi) {
      fails = 0;
      st = millis() < 20000 ? NET_CONNECTING : NET_OFFLINE;
    } else if (!hasUrl) {
      st = NET_NO_URL;
    } else {
      if (tapPending) {
        tapPending = false;
        postTap(tapX, tapY);
      }
      if (usagePending) {
        usagePending = false;
        postUsageRefresh(usageX, usageY);
      }
      if (weatherPending) {
        weatherPending = false;
        fetchWeather();
      }
      while (ackHead != ackTail) {
        AckItem it;
        portENTER_CRITICAL(&ackMux);
        it = ackQ[ackTail];
        ackTail = (ackTail + 1) % ACK_Q;
        portEXIT_CRITICAL(&ackMux);
        postNotifyAck(it.id, it.reason);
      }
      if (millis() - lastPoll >= POLL_MS || lastPoll == 0) {
        lastPoll = millis();
        poll(fails);
        // --- OTA: no 1o estado do boot, a cada 10 min, ou quando o botao muda o id
        bool online = fails == 0 && haveState;
        if (online) {
          String sst, sver, sdet;
          if (Ota::takeStatus(sst, sver, sdet)) postStatus(sst, sver, sdet);
        }
        if (online && fw.has && !Ota::pendingVerify()) {
          bool forced = fw.hasId && seenOtaId && fw.id != lastOtaId;
          if (fw.hasId) {
            lastOtaId = fw.id;
            seenOtaId = true;
          }
          bool due = !otaChecked || millis() - lastOtaCheck >= OTA_CHECK_MS || forced;
          if (due) {
            otaChecked = true;
            lastOtaCheck = millis();
            bool newer = fw.version.length() && Ota::compareVersions(fw.version, SUNNY_FW_VERSION) > 0;
            bool skip = !forced && fw.version == Ota::badVersion();
            if (newer && !skip) {
              Serial.printf("[ota] atualizando %s -> %s\n", SUNNY_FW_VERSION, fw.version.c_str());
              otaPct = 0;
              otaOn = true;
              postStatus("downloading", fw.version, String("de ") + SUNNY_FW_VERSION);
              String err = doOta(fw);
              if (!err.length()) {
                Ota::rememberTarget(fw.version);
                otaPct = 100;
                postStatus("installed", fw.version, "reiniciando na versao nova");
                vTaskDelay(pdMS_TO_TICKS(800));
                ESP.restart();
              }
              otaOn = false;
              postStatus("failed", fw.version, err);
            } else if (forced) {
              postStatus(newer ? "skipped" : "up_to_date", fw.version,
                         newer ? "versao marcada como ruim" : String("ja estou na ") + SUNNY_FW_VERSION);
            }
          }
        }
      }
      st = fails >= FAILS_TO_OFFLINE ? NET_OFFLINE : (haveState ? NET_ONLINE : NET_CONNECTING);
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}
}  // namespace

namespace Net {

void begin() {
  mtx = xSemaphoreCreateMutex();
  loadPrefs();
  uint64_t mac = ESP.getEfuseMac();
  char name[16];
  snprintf(name, sizeof(name), "Sunny-%04X", (uint16_t)(mac >> 32));
  ap = name;

  WiFi.mode(WIFI_STA);
  WiFi.setHostname("sunny-rosto");
  pUrl = new WiFiManagerParameter("url", "URL base do endpoint (ex.: https://exemplo.com/sunny)", urlBuf, 200);
  pToken = new WiFiManagerParameter("token", "Token (vazio = manter o atual, \"-\" = apagar)", "", 200,
                                    "type='password' autocomplete='off'");
  wm.addParameter(pUrl);
  wm.addParameter(pToken);
  wm.setSaveParamsCallback(saveParams);
  wm.setConfigPortalBlocking(false);
  wm.setConfigPortalTimeout(600);
  wm.setConnectTimeout(20);
  wm.setTitle("Sunny");
  std::vector<const char*> menu = {"wifi", "param", "info", "restart"};
  wm.setMenu(menu);
  wm.setAPCallback([](WiFiManager*) { portalOn = true; });

  if (wm.autoConnect(ap.c_str())) {
    portalOn = false;
  }
  xTaskCreatePinnedToCore(netTask, "net", 12288, nullptr, 1, nullptr, 0);
}

void loop() {
  if (portalOn) {
    wm.process();
    if (!wm.getConfigPortalActive() && !wm.getWebPortalActive()) {
      portalOn = false;
      if (WiFi.status() != WL_CONNECTED) {  // portal expirou: volta a tentar a rede salva
        WiFi.mode(WIFI_STA);
        WiFi.begin();
      }
    }
  }
}

void startPortal() {
  if (portalOn) return;
  portalOn = true;
  wm.startConfigPortal(ap.c_str());
}

NetStatus status() { return st; }
String apName() { return ap; }

bool getState(RemoteState& out) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  bool h = haveState;
  if (h) out = state;
  xSemaphoreGive(mtx);
  return h;
}

void queueNotifyAck(uint32_t id, const char* reason) {
  portENTER_CRITICAL(&ackMux);
  int next = (ackHead + 1) % ACK_Q;
  if (next != ackTail) {  // cheia: descarta (o servidor expira sozinho)
    ackQ[ackHead].id = id;
    strncpy(ackQ[ackHead].reason, reason ? reason : "tap", sizeof(ackQ[ackHead].reason) - 1);
    ackQ[ackHead].reason[sizeof(ackQ[ackHead].reason) - 1] = 0;
    ackHead = next;
  }
  portEXIT_CRITICAL(&ackMux);
}

bool otaActive() { return otaOn; }
int otaProgress() { return otaPct; }

void queueTap(int x, int y) {
  tapX = x;
  tapY = y;
  tapPending = true;
}

void queueUsageRefresh(int x, int y) {
  usageX = x;
  usageY = y;
  usagePending = true;
}

void queueWeather() {
  xSemaphoreTake(mtx, portMAX_DELAY);
  weatherGen++;
  weatherReady = false;
  xSemaphoreGive(mtx);
  weatherPending = true;
}

bool takeWeather(WeatherInfo& out) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  bool r = weatherReady;
  if (r) {
    out = weatherSlot;
    weatherReady = false;
  }
  xSemaphoreGive(mtx);
  return r;
}

bool takeUsageResult(UsageResult& r, uint32_t& retryIn) {
  if (!usageResultNew) return false;
  usageResultNew = false;
  r = (UsageResult)usageResult;
  retryIn = usageRetryIn;
  return true;
}

}  // namespace Net
