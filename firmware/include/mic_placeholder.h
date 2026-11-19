#pragma once
// ============================================================================
//  MICROFONE MS4030 (I2S MEMS) — PLACEHOLDER, AINDA NAO IMPLEMENTADO
// ============================================================================
//  Nada aqui inicializa hardware. O arquivo so documenta a ligacao e reserva
//  os pinos para a proxima etapa (captura I2S + envio de audio).
//
//  Conector SH1.0 da placa: 6 GPIOs livres = 15, 16, 17, 18, 21, 33
//  (+ alimentacao e GND no mesmo conector; confirme a ordem fisica dos fios
//   pela serigrafia/esquematico da Waveshare antes de ligar).
//
//  Ligacao proposta (microfone I2S padrao, mesmo esquema do INMP441):
//
//     MS4030        ESP32-S3-Touch-LCD-1.28
//     ------        -----------------------
//     VDD   ------> 3V3   (NUNCA 5 V / VSYS)
//     GND   ------> GND
//     SCK   ------> GPIO15   (BCLK, clock de bit)
//     WS    ------> GPIO16   (LRCLK, seleciona canal)
//     SD    ------> GPIO17   (dados do microfone -> ESP32)
//     L/R   ------> GND      (canal esquerdo; se a plaquinha tiver esse pino)
//
//  Orcamento de pinos (so existem 6):
//     mic I2S   = 3 pinos (15, 16, 17)
//     servos    = 1 pino cada SG90 (sinal) -> sobram 18, 21 e 33
//     => mic + 2 servos + 1 livre cabem; mic + 2 servos + teclado de 6 teclas
//        NAO cabem ao mesmo tempo, a menos que o teclado seja I2C (aproveitando
//        GPIO6/7 do touch) ou USB. Alto-falante (MAX98357A) precisa de mais
//        1 pino de dados (BCLK/WS podem ser compartilhados com o mic) -> usaria
//        o GPIO33.
//     Servos SG90 puxam ate ~700 mA nos picos: alimentar por fonte 5 V separada
//     (GND comum), nunca pelo 3V3 da placa.
//
//  Proxima etapa (quando for implementar):
//     - driver I2S (driver/i2s.h no core 2.x), 16 kHz, 32 bits -> 16 bits
//     - so transmitir enquanto expressao == "listening" ou com toque segurado
// ============================================================================

#define MIC_I2S_SCK  15
#define MIC_I2S_WS   16
#define MIC_I2S_SD   17
#define MIC_SAMPLE_RATE 16000

namespace Mic {
// Nao faz nada por enquanto; existe para o main.cpp ja ter o ponto de entrada.
inline void begin() {}
inline bool available() { return false; }
}
