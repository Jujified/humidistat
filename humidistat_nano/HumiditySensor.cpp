#include "HumiditySensor.h"
#include "Config.h"

HumiditySensor::HumiditySensor() : _aht(Config::AHT20_ADDR) {}

void HumiditySensor::begin() {
  _bmp.begin(Config::BMP280_ADDR_PRIMARY, Config::BMP280_ADDR_SECONDARY);
  _ahtReady = _aht.begin();
}

void HumiditySensor::setRhOffset(float offset) {
  if (offset != offset) {  // NaN, e.g. from blank EEPROM
    offset = 0.0f;
  }
  _rhOffset = constrain(offset, -Config::RH_OFFSET_LIMIT, Config::RH_OFFSET_LIMIT);
}

// A few misses in a row are tolerated (the last good value is used); past
// Config::AHT20_MAX_MISSED_READS it is a fault and the sensor is
// re-initialised on each following tick until it answers again.
float HumiditySensor::readRH() {
  if (!_ahtReady) {
    _ahtReady = _aht.begin();
    _misses = 0;
    _haveRh = false;  // first result arrives next tick
  } else {
    float raw, t;
    Aht20::ReadResult r = _aht.read(raw, t);
    if (r == Aht20::READ_OK) {
      _misses = 0;
      _lastRh = raw + _rhOffset;
      _haveRh = true;
      _tempC = t;
    } else {
      _misses++;
    }
    if (r != Aht20::READ_BUSY && !_aht.trigger()) {
      _misses++;
    }
    if (_misses >= Config::AHT20_MAX_MISSED_READS) {
      _ahtReady = false;
      _haveRh = false;
    }
  }
  _hasTemp = _haveRh;

  float t, p;
  _hasPressure = _bmp.read(t, p);
  if (_hasPressure) {
    _bmpTempC = t;
    _pressureHpa = p;
  }

  _fault = !_haveRh || _lastRh < Config::RH_PLAUSIBLE_MIN || _lastRh > Config::RH_PLAUSIBLE_MAX;
  return constrain(_lastRh, 0.0f, 100.0f);
}
