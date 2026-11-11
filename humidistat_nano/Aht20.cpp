#include "Aht20.h"
#include <Wire.h>

// Command bytes and status bits from the AHT20 datasheet.
namespace {
constexpr uint8_t CMD_INIT[] = {0xBE, 0x08, 0x00};
constexpr uint8_t CMD_MEASURE[] = {0xAC, 0x33, 0x00};
constexpr uint8_t STATUS_BUSY = 0x80;
constexpr uint8_t STATUS_CALIBRATED = 0x08;

bool writeBytes(uint8_t addr, const uint8_t *data, uint8_t len) {
  Wire.beginTransmission(addr);
  Wire.write(data, len);
  return Wire.endTransmission() == 0;
}
} // namespace

bool Aht20::begin() {
  Wire.beginTransmission(_addr);
  if (Wire.endTransmission() != 0) {
    return false;
  }
  delay(40); // power-on settling time per datasheet

  uint8_t status;
  if (!readStatus(status)) {
    return false;
  }
  if (!(status & STATUS_CALIBRATED)) {
    if (!writeBytes(_addr, CMD_INIT, sizeof(CMD_INIT))) {
      return false;
    }
    delay(10);
  }
  return trigger();
}

bool Aht20::trigger() {
  return writeBytes(_addr, CMD_MEASURE, sizeof(CMD_MEASURE));
}

bool Aht20::readStatus(uint8_t &status) {
  if (Wire.requestFrom(_addr, (uint8_t)1) != 1) {
    return false;
  }
  status = Wire.read();
  return true;
}

Aht20::ReadResult Aht20::read(float &rh, float &tempC) {
  uint8_t buf[7];
  if (Wire.requestFrom(_addr, (uint8_t)7) != 7) {
    return READ_ERROR;
  }
  for (uint8_t i = 0; i < 7; i++) {
    buf[i] = Wire.read();
  }
  if (buf[0] & STATUS_BUSY) {
    return READ_BUSY;
  }
  if (crc8(buf, 6) != buf[6]) {
    return READ_ERROR;
  }

  uint32_t rawH = ((uint32_t)buf[1] << 12) | ((uint32_t)buf[2] << 4) | (buf[3] >> 4);
  uint32_t rawT = ((uint32_t)(buf[3] & 0x0F) << 16) | ((uint32_t)buf[4] << 8) | buf[5];
  rh = rawH * (100.0f / 1048576.0f);
  tempC = rawT * (200.0f / 1048576.0f) - 50.0f;
  return READ_OK;
}

// CRC-8, polynomial 0x31, initial value 0xFF (datasheet section 5.4).
uint8_t Aht20::crc8(const uint8_t *data, uint8_t len) {
  uint8_t crc = 0xFF;
  for (uint8_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t b = 0; b < 8; b++) {
      crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
    }
  }
  return crc;
}
