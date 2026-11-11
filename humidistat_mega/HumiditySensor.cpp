#include "HumiditySensor.h"
#include "Config.h"

HumiditySensor::HumiditySensor(uint8_t analogPin, float vSupply)
  : _pin(analogPin), _vSupply(vSupply),
    _calOffsetMv(Config::DEFAULT_CAL_OFFSET_MV),
    _calSlopeMvPerRH(Config::DEFAULT_CAL_SLOPE_MV_PER_RH),
    _hasTemperature(false), _temperatureC(NO_TEMPERATURE_SENTINEL),
    _fault(false) {}

void HumiditySensor::begin() {
  // Analog pins on the Mega need no pinMode() call before analogRead().
}

void HumiditySensor::setCalibration(float offsetMv, float slopeMvPerRH) {
  _calOffsetMv = offsetMv;
  _calSlopeMvPerRH = slopeMvPerRH;
}

void HumiditySensor::getCalibration(float &offsetMv, float &slopeMvPerRH) const {
  offsetMv = _calOffsetMv;
  slopeMvPerRH = _calSlopeMvPerRH;
}

void HumiditySensor::setTemperatureC(float celsius) {
  _temperatureC = celsius;
  _hasTemperature = true;
}

void HumiditySensor::clearTemperature() {
  _hasTemperature = false;
  _temperatureC = NO_TEMPERATURE_SENTINEL;
}

float HumiditySensor::readRH() {
  int raw = analogRead(_pin);
  _fault = (raw <= Config::ADC_RAIL_LOW_COUNT || raw >= Config::ADC_RAIL_HIGH_COUNT);

  float vout = (raw / Config::ADC_MAX_COUNT) * _vSupply;

  float rh;
  if (_calSlopeMvPerRH != 0.0f) {
    // Per-unit calibration slip: offset/slope given directly in mV.
    rh = ((vout * 1000.0f) - _calOffsetMv) / _calSlopeMvPerRH;
  } else {
    // Generic datasheet fallback curve (only used until real calibration
    // constants are programmed in).
    rh = ((vout / _vSupply) - Config::GENERIC_CURVE_OFFSET_RATIO) /
         Config::GENERIC_CURVE_SLOPE_RATIO;
  }

  if (_hasTemperature) {
    // True_RH = RH_sensor / (1.0546 - 0.00216 * T_celsius)
    rh = rh / (1.0546f - 0.00216f * _temperatureC);
  }

  if (rh < Config::RH_PLAUSIBLE_MIN || rh > Config::RH_PLAUSIBLE_MAX) {
    _fault = true;
  }

  if (rh < 0.0f) {
    rh = 0.0f;
  } else if (rh > 100.0f) {
    rh = 100.0f;
  }

  return rh;
}
