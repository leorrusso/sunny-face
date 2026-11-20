#pragma once
#include <Arduino.h>
#include "display.h"

// Tela "bolas" (0.8.0, eixos corrigidos na 0.8.1): gravidade do QMI8658.
// Desenha no sprite que o Face ja usa (um buffer so, sem flicker).
class Balls {
 public:
  void begin();
  void setActive(bool on);  // fora da tela: para a fisica. O acelerometro fica com o main.
  // force redesenha mesmo com as bolas paradas (transicao deslizando).
  // Devolve false se o sprite nao mudou — da para pular o push.
  bool draw(LGFX_Sprite& spr, uint32_t bg, uint32_t ink, uint32_t accent, uint32_t muted, bool force);

 private:
  struct Ball {
    float x, y, vx, vy, r;
  };

  void reset();
  void simulate();
  void scatter();
  void paint(LGFX_Sprite& spr, uint32_t bg, uint32_t ink, uint32_t accent, uint32_t muted);
  int clockSig() const;
  static void collidePair(Ball& a, Ball& b);
  static void collideWall(Ball& b);

  static constexpr int N = 7;
  Ball _b[N]{};
  bool _on = false;
  bool _asleep = false;
  bool _painted = false;
  uint32_t _lastMs = 0;
  uint32_t _lastImu = 0;
  float _fgx = 0, _fgy = 0;
  float _restGx = 0, _restGy = 0;
  bool _haveG = false;
  uint8_t _still = 0;
  int _sig = -2;
};
