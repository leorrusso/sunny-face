#pragma once
// Exemplo dos valores que o portal cativo (WiFiManager) grava na NVS da placa.
// O firmware NÃO inclui este arquivo — SSID, senha, URL e token NÃO ficam
// compilados no código. Configure tudo na tela "Wi-Fi: conecte em Sunny-XXXX".
//
// Se for experimentar um config.h local, copie este arquivo para
// firmware/include/config.h (está no .gitignore) e NÃO faça commit.

#define WIFI_SSID          "<WIFI_SSID>"
#define WIFI_PASSWORD      "<WIFI_PASSWORD>"
#define SERVER_URL         "<SERVER_URL>"
#define SUNNY_FACE_TOKEN   "<SUNNY_FACE_TOKEN>"
