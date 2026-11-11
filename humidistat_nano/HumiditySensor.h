// HumiditySensor.h
//
// The control loop's source of %RH: an AHT20 on I2C (usually on an
// "AHT20+BMP280" combo board), plus the BMP280's temperature and air
// pressure when present (reported only, never used for control).
//
// The AHT20 is factory calibrated; an optional %RH offset from the panel
// is added on top. Each control tick collects the measurement started on
// the previous tick and starts the next, so nothing ever waits for the
// sensor's ~80 ms conversion.

#ifndef HUMIDITY_SENSOR_H
#define HUMIDITY_SENSOR_H

#include <Arduino.h>
#include "Aht20.h"
#include "Bmp280.h"

class HumiditySensor {
public:
  HumiditySensor();

  // Probes both sensors. Wire must already be started.
  void begin();

  // Call once per control tick. Returns %RH clamped to [0,100] and updates
  // the fault flag and the temperature/pressure readings.
  float readRH();
  bool isFaulted() const { return _fault; }

  // True while the AHT20 is answering.
  bool ahtResponding() const { return _ahtReady; }

  void setRhOffset(float offset);  // clamped to +/-Config::RH_OFFSET_LIMIT
  float rhOffset() const { return _rhOffset; }

  bool hasTemperature() const { return _hasTemp; }
  float temperatureC() const { return _tempC; }

  bool bmpPresent() const { return _bmp.isPresent(); }
  bool hasPressure() const { return _hasPressure; }
  float bmpTemperatureC() const { return _bmpTempC; }
  float pressureHpa() const { return _pressureHpa; }

private:
  Aht20 _aht;
  Bmp280 _bmp;
  bool _ahtReady = false;
  uint8_t _misses = 0;
  bool _haveRh = false;
  float _lastRh = 0.0f;
  float _rhOffset = 0.0f;
  bool _fault = true;
  bool _hasTemp = false;
  float _tempC = 0.0f;
  bool _hasPressure = false;
  float _bmpTempC = 0.0f;
  float _pressureHpa = 0.0f;
};

#endif // HUMIDITY_SENSOR_H
