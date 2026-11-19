#pragma once
#include <Arduino.h>

// QMI8658 (acelerometro) no mesmo I2C do CST816S. Antes da 0.8.0 o chip
// nao era inicializado em lugar nenhum — so o toque usava GPIO6/GPIO7.
namespace Imu {
bool begin();  // sonda 0x6A e 0x6B e configura; deixa o sensor desligado
bool ok();
void setRun(bool on);  // liga/desliga so o acelerometro (fora da tela fica off)
// Gravidade no plano da tela, em g. +gx puxa para a direita, +gy para baixo.
// shaken dispara uma vez por sacudida. false = sem amostra nova (mantem o ultimo).
bool gravity(float& gx, float& gy, bool& shaken);
}
