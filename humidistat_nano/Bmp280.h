// Bmp280.h
//
// Minimal driver for the Bosch BMP280 pressure/temperature sensor on I2C
// (also accepts a BME280, ignoring its humidity channel). The chip is put
// in "normal" mode, where it measures on its own about once a second, so
// a read never has to wait. Readings are informational only (shown on the
// OLED and logged by the panel); nothing in the control loop depends on
// them.

#ifndef BMP280_H
#define BMP280_H

#include <Arduino.h>

class Bmp280 {
public:
  // Tries each address in turn, checks the chip ID, loads the factory
  // trim values and starts continuous measurement. Returns false if no
  // BMP280/BME280 answered.
  bool begin(uint8_t addrA, uint8_t addrB);

  // Reads the latest measurement. Returns false on a bus error or if the
  // chip has not produced a first measurement yet.
  bool read(float &tempC, float &pressureHpa);

  bool isPresent() const { return _present; }

private:
  bool _present = false;
  uint8_t _addr = 0;

  // Factory trim values (datasheet table 17).
  uint16_t _T1;
  int16_t _T2, _T3;
  uint16_t _P1;
  int16_t _P2, _P3, _P4, _P5, _P6, _P7, _P8, _P9;

  bool probe(uint8_t addr);
  bool readRegs(uint8_t reg, uint8_t *buf, uint8_t len);
  bool writeReg(uint8_t reg, uint8_t value);
};

#endif // BMP280_H
