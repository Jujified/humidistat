// Aht20.h
//
// Minimal non-blocking driver for the ASAIR AHT20 humidity/temperature
// sensor on I2C. A measurement takes ~80 ms, so instead of waiting for it
// the caller triggers one, goes on with its loop, and collects the result
// on the next control tick (1.5 s later). Owns no fault policy - it just
// reports whether each step worked; HumiditySensor decides what a run of
// failures means.

#ifndef AHT20_H
#define AHT20_H

#include <Arduino.h>

class Aht20 {
public:
  explicit Aht20(uint8_t address) : _addr(address) {}

  // Checks the sensor answers, loads its calibration if needed, and
  // triggers the first measurement. Returns false if nothing answered.
  bool begin();

  // Starts a measurement. Returns false on a bus error.
  bool trigger();

  enum ReadResult { READ_OK, READ_BUSY, READ_ERROR };

  // Collects the measurement started by trigger(). READ_BUSY means it is
  // still converting (try again later); READ_ERROR covers bus errors and a
  // CRC mismatch. On READ_OK, rh (0-100 %) and tempC are filled in.
  ReadResult read(float &rh, float &tempC);

  uint8_t address() const { return _addr; }

private:
  uint8_t _addr;

  bool readStatus(uint8_t &status);
  static uint8_t crc8(const uint8_t *data, uint8_t len);
};

#endif // AHT20_H
