#pragma once
#include <Arduino.h>

// QMI8658 (acelerometro) no mesmo I2C do CST816S. Antes da 0.8.0 o chip
// nao era inicializado em lugar nenhum — so o toque usava GPIO6/GPIO7.
// O giroscopio fica desligado. Desde a 0.8.2 o main deixa o acelerometro
// ligado (custa bem menos que o backlight) para a tela apagar e acordar
// quando a placa e mexida. A tela de bolas continua lendo a gravidade.
namespace Imu {
bool begin();  // sonda 0x6A e 0x6B e configura; deixa o sensor desligado
bool ok();
void setRun(bool on);  // liga/desliga so o acelerometro; giroscopio permanece off
bool running();        // acelerometro ligado agora
// Gravidade no plano da tela, em g. +gx puxa para a direita, +gy para baixo.
// shaken dispara uma vez por sacudida. false = sem amostra nova (mantem o ultimo).
bool gravity(float& gx, float& gy, bool& shaken);
// ax, ay, az em g, sem zona morta. Atualiza a referencia da sacudida para
// ela nao disparar depois com amostra velha, mas nao reporta shaken:
// as bolas so espalham quando gravity() e que le. false = desligado,
// ainda acordando, ou leitura falhou.
bool accel(float& ax, float& ay, float& az);
// Ultima amostra boa de accel() ou gravity(), sem nova leitura I2C.
bool lastAccel(float& ax, float& ay, float& az);
}
