#include "ota.h"
#include <esp_ota_ops.h>
#include <Preferences.h>

// Desliga a validacao automatica do core (initArduino marcaria a imagem como valida
// logo no boot). Quem valida e o Ota::onPollOk(), depois da tela + rede funcionando.
extern "C" bool verifyRollbackLater() { return true; }

namespace {
constexpr uint32_t ROLLBACK_DEADLINE_MS = 180000;  // 3 min para provar que funciona
bool pending = false;
volatile bool displayReady = false;
uint32_t deadline = 0;
String bad;
const char* partLabel = "?";

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
bool stPending = false;
String stStatus, stVer, stDetail;

String nvsGet(const char* key) {
  Preferences p;
  p.begin("sunny-ota", true);
  String v = p.getString(key, "");
  p.end();
  return v;
}
void nvsPut(const char* key, const String& v) {
  Preferences p;
  p.begin("sunny-ota", false);
  if (v.length()) p.putString(key, v);
  else p.remove(key);
  p.end();
}
}  // namespace

namespace Ota {

const char* version() { return SUNNY_FW_VERSION; }
const char* partitionLabel() { return partLabel; }
bool pendingVerify() { return pending; }
String badVersion() { return bad; }
void setBadVersion(const String& v) {
  bad = v;
  nvsPut("bad", v);
}

void queueStatus(const char* status, const String& ver, const String& detail) {
  portENTER_CRITICAL(&mux);
  stStatus = status;
  stVer = ver;
  stDetail = detail;
  stPending = true;
  portEXIT_CRITICAL(&mux);
}

bool takeStatus(String& status, String& ver, String& detail) {
  portENTER_CRITICAL(&mux);
  bool h = stPending;
  if (h) {
    status = stStatus;
    ver = stVer;
    detail = stDetail;
    stPending = false;
  }
  portEXIT_CRITICAL(&mux);
  return h;
}

void rememberTarget(const String& ver) {
  nvsPut("tgt", ver);
  nvsPut("from", SUNNY_FW_VERSION);
}

void bootCheck() {
  const esp_partition_t* run = esp_ota_get_running_partition();
  partLabel = run ? run->label : "?";
  esp_ota_img_states_t s;
  pending = run && esp_ota_get_state_partition(run, &s) == ESP_OK && s == ESP_OTA_IMG_PENDING_VERIFY;
  deadline = millis() + ROLLBACK_DEADLINE_MS;
  bad = nvsGet("bad");
  String tgt = nvsGet("tgt");
  Serial.printf("[ota] fw %s em %s%s\n", SUNNY_FW_VERSION, partLabel, pending ? " (pendente de validacao)" : "");
  if (tgt.length() && tgt != SUNNY_FW_VERSION && !pending) {
    // Tinhamos instalado "tgt", mas estamos de volta na versao antiga: rollback.
    const esp_partition_t* inv = esp_ota_get_last_invalid_partition();
    String why = String("a versao ") + tgt + " nao confirmou e o bootloader voltou para " + SUNNY_FW_VERSION;
    if (inv) why += String(" (") + inv->label + " invalida)";
    Serial.println("[ota] rollback detectado: " + why);
    setBadVersion(tgt);
    queueStatus("rolled_back", tgt, why);
    nvsPut("tgt", "");
  }
}

void setDisplayReady() { displayReady = true; }

void onPollOk() {
  if (!pending || !displayReady) return;
  if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
    pending = false;
    String tgt = nvsGet("tgt");
    String from = nvsGet("from");
    Serial.println("[ota] imagem nova validada");
    queueStatus("ok", SUNNY_FW_VERSION, from.length() ? ("atualizada de " + from) : String("validada"));
    nvsPut("tgt", "");
    if (bad == SUNNY_FW_VERSION) setBadVersion("");
  }
}

void tick(bool portalOn) {
  if (!pending) return;
  if (portalOn) {  // usuario mexendo no Wi-Fi: da mais tempo
    deadline = millis() + ROLLBACK_DEADLINE_MS;
    return;
  }
  if ((int32_t)(millis() - deadline) >= 0) {
    Serial.println("[ota] versao nova nao confirmou a tempo -> rollback");
    delay(50);
    esp_ota_mark_app_invalid_rollback_and_reboot();
  }
}

int compareVersions(const String& a, const String& b) {
  int pa[3] = {0, 0, 0}, pb[3] = {0, 0, 0};
  sscanf(a.c_str(), "%d.%d.%d", &pa[0], &pa[1], &pa[2]);
  sscanf(b.c_str(), "%d.%d.%d", &pb[0], &pb[1], &pb[2]);
  for (int i = 0; i < 3; i++)
    if (pa[i] != pb[i]) return pa[i] > pb[i] ? 1 : -1;
  return 0;
}

}  // namespace Ota
