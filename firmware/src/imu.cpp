#include "imu.h"
#include "display.h"
#include <math.h>

// Registradores do QMI8658 (mapa da folha: AX_L em 0x35 e o byte baixo).
static constexpr uint8_t REG_WHO = 0x00;
static constexpr uint8_t REG_REV = 0x01;
static constexpr uint8_t REG_CTRL1 = 0x02;
static constexpr uint8_t REG_CTRL2 = 0x03;
static constexpr uint8_t REG_CTRL5 = 0x06;
static constexpr uint8_t REG_CTRL7 = 0x08;
static constexpr uint8_t REG_AX = 0x35;
static constexpr uint8_t WHO_OK = 0x05;

// CTRL1: ADDR_AI para leitura em sequencia. O dado I2C continua little-endian
// (AX_L = bits baixos), igual ao demo da Waveshare desta placa.
static constexpr uint8_t CTRL1_AI = 0x40;
// CTRL2: ±4 g (aFS=001) + 62,5 Hz (aODR=0111). 8192 LSB/g.
static constexpr uint8_t CTRL2_4G_62HZ = 0x17;
static constexpr uint8_t CTRL5_ACC_LPF = 0x01;
static constexpr uint8_t CTRL7_OFF = 0x00;
static constexpr uint8_t CTRL7_ACC = 0x01;
static constexpr float LSB_PER_G = 8192.f;
static constexpr uint32_t I2C_HZ = 400000;
static constexpr int I2C_PORT = 0;

// Gravidade na tela: +gx puxa para a direita, +gy para baixo (rotacao 0, USB embaixo).
// 0.8.0 usava gx = -ax e gy = ay. Com o relogio em pe as bolas iam para a
// DIREITA, nao para baixo: o eixo vertical do chip entrava no X da tela
// (vetor girado 90° no sentido anti-horario). A foto de lado confirma o
// mesmo quarto de volta. Correcao: girar o vetor 90° no sentido horario,
// (gx, gy) = (-gy_antigo, gx_antigo) = (-ay, -ax).
static constexpr float kGxFromAy = -1.f;
static constexpr float kGyFromAx = -1.f;

static constexpr float SHAKE_JERK_G = 1.15f;  // |da| entre leituras
static constexpr uint32_t SHAKE_GAP_MS = 450;
static constexpr float DEAD_G = 0.012f;  // ~0.7°, so zera ruido com a placa parada

static uint8_t sAddr = 0;
static bool sOk = false;
static bool sRun = false;
static bool sFilt = false;
static bool sHavePrev = false;
static bool sLogged = false;
static float sPx = 0, sPy = 0, sPz = 0;
static float sAx = 0, sAy = 0, sAz = 0;
static bool sHaveRaw = false;
static float sGx = 0, sGy = 0;
static uint32_t sReadyAt = 0;
static uint32_t sLastShake = 0;
static uint8_t sFails = 0;

static bool writeReg(uint8_t reg, uint8_t val) {
  uint8_t buf[2] = {reg, val};
  return lgfx::i2c::transactionWrite(I2C_PORT, sAddr, buf, 2, I2C_HZ).has_value();
}

static bool readRegs(uint8_t reg, uint8_t* buf, uint8_t len) {
  return lgfx::i2c::transactionWriteRead(I2C_PORT, sAddr, &reg, 1, buf, len, I2C_HZ).has_value();
}

static int16_t le16(const uint8_t* p) { return (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8)); }

bool Imu::begin() {
  sOk = false;
  sRun = false;
  const uint8_t cand[2] = {0x6A, 0x6B};  // mesma ordem do demo da Waveshare
  for (uint8_t a : cand) {
    sAddr = a;
    for (int n = 0; n < 4; n++) {
      uint8_t id = 0;
      if (readRegs(REG_WHO, &id, 1) && id == WHO_OK) {
        sOk = true;
        break;
      }
      delay(4);
    }
    if (sOk) break;
  }
  if (!sOk) {
    Serial.println("[imu] QMI8658 ausente");
    return false;
  }
  uint8_t rev = 0;
  readRegs(REG_REV, &rev, 1);
  // Sensores off antes de mudar fundo de escala (folha de dados).
  writeReg(REG_CTRL7, CTRL7_OFF);
  delay(2);
  writeReg(REG_CTRL1, CTRL1_AI);
  writeReg(REG_CTRL2, CTRL2_4G_62HZ);
  writeReg(REG_CTRL5, CTRL5_ACC_LPF);
  writeReg(REG_CTRL7, CTRL7_OFF);
  Serial.printf("[imu] QMI8658 @ 0x%02X rev 0x%02X (acel ±4g, 62 Hz, gyro off)\n", sAddr, rev);
  return true;
}

bool Imu::ok() { return sOk; }

bool Imu::running() { return sOk && sRun; }

enum class AccelRead : uint8_t { NotReady, Fail, Ok };

// Uma leitura do acelerometro. NotReady = desligado ou ainda no tempo de
// ligar (sem tocar no I2C). Fail = erro de barramento, com o mesmo limite
// de 8 falhas de antes. No oitavo erro o sensor e pausado e o retorno e
// NotReady, para nao devolver amostra cacheada de um chip dado como morto.
static AccelRead readSample(float& ax, float& ay, float& az) {
  if (!sOk || !sRun) return AccelRead::NotReady;
  uint32_t now = millis();
  if ((int32_t)(sReadyAt - now) > 0) return AccelRead::NotReady;

  uint8_t buf[6];
  if (!readRegs(REG_AX, buf, 6)) {
    if (++sFails >= 8) {
      Serial.println("[imu] leitura falhou, pausando");
      sOk = false;
      sRun = false;
      return AccelRead::NotReady;
    }
    return AccelRead::Fail;
  }
  sFails = 0;
  ax = le16(buf + 0) / LSB_PER_G;
  ay = le16(buf + 2) / LSB_PER_G;
  az = le16(buf + 4) / LSB_PER_G;
  sAx = ax;
  sAy = ay;
  sAz = az;
  sHaveRaw = true;
  if (!sLogged && fabsf(az) > 0.45f) {
    sLogged = true;
    Serial.printf("[imu] amostra ax=%.2f ay=%.2f az=%.2f g\n", ax, ay, az);
  }
  return AccelRead::Ok;
}

void Imu::setRun(bool on) {
  if (!sOk || on == sRun) return;
  sRun = on;
  sFilt = false;
  sHavePrev = false;
  sHaveRaw = false;
  writeReg(REG_CTRL7, on ? CTRL7_ACC : CTRL7_OFF);
  // Tempo de ligar do acelerometro: ~3 ms + 3/ODR.
  sReadyAt = on ? millis() + 50 : 0;
  if (!on) sFails = 0;
}

bool Imu::accel(float& ax, float& ay, float& az) {
  if (readSample(ax, ay, az) != AccelRead::Ok) return false;
  sPx = ax;
  sPy = ay;
  sPz = az;
  sHavePrev = true;
  return true;
}

bool Imu::lastAccel(float& ax, float& ay, float& az) {
  if (!sOk || !sRun || !sHaveRaw) return false;
  ax = sAx;
  ay = sAy;
  az = sAz;
  return true;
}

bool Imu::gravity(float& gx, float& gy, bool& shaken) {
  shaken = false;
  float ax, ay, az;
  AccelRead st = readSample(ax, ay, az);
  if (st == AccelRead::NotReady) return false;
  if (st == AccelRead::Fail) {
    if (!sFilt) return false;
    gx = sGx;
    gy = sGy;
    return true;
  }
  uint32_t now = millis();

  float jx = ax - sPx, jy = ay - sPy, jz = az - sPz;
  if (sHavePrev) {
    float jerk = sqrtf(jx * jx + jy * jy + jz * jz);
    if (jerk >= SHAKE_JERK_G && now - sLastShake >= SHAKE_GAP_MS) {
      sLastShake = now;
      shaken = true;
    }
  }
  sPx = ax;
  sPy = ay;
  sPz = az;
  sHavePrev = true;

  gx = kGxFromAy * ay;
  gy = kGyFromAx * ax;
  if (fabsf(gx) < DEAD_G) gx = 0;
  if (fabsf(gy) < DEAD_G) gy = 0;
  sGx = gx;
  sGy = gy;
  sFilt = true;
  return true;
}
