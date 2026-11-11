#include "Bmp280.h"
#include <Wire.h>

namespace {
constexpr uint8_t REG_CALIB = 0x88;     // 24 bytes of trim values
constexpr uint8_t REG_CHIP_ID = 0xD0;
constexpr uint8_t REG_CTRL_HUM = 0xF2;  // BME280 only
constexpr uint8_t REG_CTRL_MEAS = 0xF4;
constexpr uint8_t REG_CONFIG = 0xF5;
constexpr uint8_t REG_DATA = 0xF7;      // press[3], temp[3]
constexpr uint8_t CHIP_ID_BMP280 = 0x58;
constexpr uint8_t CHIP_ID_BME280 = 0x60;
// Standby 1000 ms, IIR filter x4.
constexpr uint8_t CONFIG_VALUE = (0x05 << 5) | (0x02 << 2);
// Temperature x2 oversampling, pressure x16, normal mode.
constexpr uint8_t CTRL_MEAS_VALUE = (0x02 << 5) | (0x05 << 2) | 0x03;
// Value the data registers hold before the first conversion.
constexpr int32_t ADC_SKIPPED = 0x80000;

uint16_t u16le(const uint8_t *b) { return (uint16_t)(b[0] | (b[1] << 8)); }
int16_t s16le(const uint8_t *b) { return (int16_t)u16le(b); }
} // namespace

bool Bmp280::begin(uint8_t addrA, uint8_t addrB) {
  _present = probe(addrA) || probe(addrB);
  return _present;
}

bool Bmp280::probe(uint8_t addr) {
  _addr = addr;
  uint8_t id;
  if (!readRegs(REG_CHIP_ID, &id, 1)) {
    return false;
  }
  if (id != CHIP_ID_BMP280 && id != CHIP_ID_BME280) {
    return false;
  }

  uint8_t c[24];
  if (!readRegs(REG_CALIB, c, sizeof(c))) {
    return false;
  }
  _T1 = u16le(c + 0);
  _T2 = s16le(c + 2);
  _T3 = s16le(c + 4);
  _P1 = u16le(c + 6);
  _P2 = s16le(c + 8);
  _P3 = s16le(c + 10);
  _P4 = s16le(c + 12);
  _P5 = s16le(c + 14);
  _P6 = s16le(c + 16);
  _P7 = s16le(c + 18);
  _P8 = s16le(c + 20);
  _P9 = s16le(c + 22);

  if (id == CHIP_ID_BME280) {
    // Humidity oversampling must be written before ctrl_meas to take
    // effect; x1 keeps the chip's measurement cycle short.
    writeReg(REG_CTRL_HUM, 0x01);
  }
  return writeReg(REG_CONFIG, CONFIG_VALUE) && writeReg(REG_CTRL_MEAS, CTRL_MEAS_VALUE);
}

bool Bmp280::read(float &tempC, float &pressureHpa) {
  if (!_present) {
    return false;
  }
  uint8_t d[6];
  if (!readRegs(REG_DATA, d, sizeof(d))) {
    return false;
  }
  int32_t adcP = ((int32_t)d[0] << 12) | ((int32_t)d[1] << 4) | (d[2] >> 4);
  int32_t adcT = ((int32_t)d[3] << 12) | ((int32_t)d[4] << 4) | (d[5] >> 4);
  if (adcT == ADC_SKIPPED || adcP == ADC_SKIPPED) {
    return false;
  }

  // Floating-point compensation formulas, datasheet section 8.1.
  float v1 = (adcT / 16384.0f - _T1 / 1024.0f) * _T2;
  float dT = adcT / 131072.0f - _T1 / 8192.0f;
  float v2 = dT * dT * _T3;
  float tFine = v1 + v2;
  tempC = tFine / 5120.0f;

  v1 = tFine / 2.0f - 64000.0f;
  v2 = v1 * v1 * _P6 / 32768.0f;
  v2 = v2 + v1 * _P5 * 2.0f;
  v2 = v2 / 4.0f + _P4 * 65536.0f;
  v1 = (_P3 * v1 * v1 / 524288.0f + _P2 * v1) / 524288.0f;
  v1 = (1.0f + v1 / 32768.0f) * _P1;
  if (v1 == 0.0f) {
    return false; // avoid division by zero
  }
  float p = 1048576.0f - adcP;
  p = (p - v2 / 4096.0f) * 6250.0f / v1;
  v1 = _P9 * p * p / 2147483648.0f;
  v2 = p * _P8 / 32768.0f;
  p = p + (v1 + v2 + _P7) / 16.0f;
  pressureHpa = p / 100.0f;
  return true;
}

bool Bmp280::readRegs(uint8_t reg, uint8_t *buf, uint8_t len) {
  Wire.beginTransmission(_addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }
  if (Wire.requestFrom(_addr, len) != len) {
    return false;
  }
  for (uint8_t i = 0; i < len; i++) {
    buf[i] = Wire.read();
  }
  return true;
}

bool Bmp280::writeReg(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(_addr);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}
