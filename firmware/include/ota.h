#pragma once
#include <Arduino.h>

#ifndef SUNNY_FW_VERSION
#define SUNNY_FW_VERSION "0.0.0-dev"
#endif

// Atualizacao pela rede (OTA "pull") + rollback do bootloader.
//
// Rollback: o arduino-esp32 2.0.17 ja vem com CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y
// (sdkconfig e bootloader prebuilt). Depois de um OTA a imagem nova sobe como
// PENDING_VERIFY; se ela reiniciar (crash, travamento, watchdog, falta de luz) antes
// de ser marcada como valida, o bootloader volta sozinho para a particao anterior.
// O firmware so marca como valida depois que a tela subiu E um GET /state deu certo.
// Se isso nao acontecer em ROLLBACK_DEADLINE_MS, ele mesmo pede o rollback.
namespace Ota {
void bootCheck();            // chamar no setup() antes de Net::begin()
void setDisplayReady();      // tela inicializada
void onPollOk();             // um GET /state deu certo -> valida a imagem se pendente
void tick(bool portalOn);    // prazo do rollback (chamar na task de rede)
bool pendingVerify();
const char* version();
const char* partitionLabel();
String badVersion();         // versao que deu rollback (nao tenta de novo sozinha)
void setBadVersion(const String& v);
// Status a reportar ao servidor (POST /firmware/status). Retorna false se nao ha nada.
bool takeStatus(String& status, String& ver, String& detail);
void queueStatus(const char* status, const String& ver, const String& detail);
// Antes de reiniciar na versao nova: guarda alvo (p/ detectar sucesso/rollback depois).
void rememberTarget(const String& ver);
// Compara "a.b.c" numericamente. >0 se a > b.
int compareVersions(const String& a, const String& b);
}
