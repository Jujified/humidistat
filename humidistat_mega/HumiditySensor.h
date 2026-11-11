// HumiditySensor.h
//
// Reads the Honeywell HIH-4021-003 analog output and converts it to %RH
// using per-unit calibration constants (loaded from EEPROM by the caller,
// set here via setCalibration). Falls back to the generic datasheet curve
// only when no per-unit calibration has been programmed in yet.
//
// See Config.h for the required 80kOhm output load resistor wiring note
// and the light-sensitivity installation note — both hardware concerns,
// not handled here.

#ifndef HUMIDITY_SENSOR_H
#define HUMIDITY_SENSOR_H

#include <Arduino.h>

class HumiditySensor {
public:
  HumiditySensor(uint8_t analogPin, float vSupply);

  void begin();

  // Per-unit calibration from the sensor's individual calibration slip:
  // offsetMv = output voltage (mV) at 0% RH, slopeMvPerRH = slope in
  // mV per %RH. A slope of exactly 0 is the "uncalibrated" sentinel and
  // causes readRH() to use the generic fallback curve instead.
  void setCalibration(float offsetMv, float slopeMvPerRH);
  void getCalibration(float &offsetMv, float &slopeMvPerRH) const;

  // Extension point for future temperature compensation. Not required now
  // (no temp sensor in this build) — if never called, readRH() skips
  // compensation entirely. Left in place so a temp sensor can be plugged
  // in later without restructuring this class.
  void setTemperatureC(float celsius);
  void clearTemperature();

  // Reads the ADC, converts to %RH (clamped to [0,100] for downstream
  // consumers), and updates the fault flag as a side effect.
  float readRH();

  bool isFaulted() const { return _fault; }

private:
  uint8_t _pin;
  float _vSupply;

  float _calOffsetMv;
  float _calSlopeMvPerRH;

  bool _hasTemperature;
  float _temperatureC;

  bool _fault;

  static constexpr float NO_TEMPERATURE_SENTINEL = -1000.0f;
};

#endif // HUMIDITY_SENSOR_H
