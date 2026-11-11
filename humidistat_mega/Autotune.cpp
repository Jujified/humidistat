#include "Autotune.h"
#include <string.h>

Autotune::Autotune()
  : _phase(AUTOTUNE_IDLE), _succeeded(false),
    _setpoint(0.0f), _hysteresis(0.0f), _relayOutput(0.0f),
    _cyclesToAverage(0), _maxCycles(0),
    _phaseInitialized(false), _relayWet(false),
    _cycleMin(0.0f), _cycleMax(0.0f),
    _haveLastBoundary(false), _lastBoundaryMs(0),
    _completedCycleCount(0), _storedCycleCount(0),
    _resultKu(0.0f), _resultPu(0.0f), _resultKp(0.0f), _resultKi(0.0f), _resultKd(0.0f) {
  _failureReason[0] = '\0';
}

void Autotune::begin(float setpoint, float hysteresis, float relayOutput,
                      uint8_t cyclesToAverage, uint8_t maxCycles) {
  _setpoint = setpoint;

  _hysteresis = (hysteresis > 0.0f) ? hysteresis : Config::AUTOTUNE_DEFAULT_HYSTERESIS;

  if (relayOutput < Config::AUTOTUNE_MIN_RELAY_OUTPUT) {
    relayOutput = Config::AUTOTUNE_MIN_RELAY_OUTPUT;
  } else if (relayOutput > Config::AUTOTUNE_MAX_RELAY_OUTPUT) {
    relayOutput = Config::AUTOTUNE_MAX_RELAY_OUTPUT;
  }
  _relayOutput = relayOutput;

  uint8_t cap = Config::AUTOTUNE_MAX_CYCLES;
  _maxCycles = (maxCycles == 0 || maxCycles > cap) ? cap : maxCycles;
  _cyclesToAverage = (cyclesToAverage == 0) ? 1 : cyclesToAverage;
  if (_cyclesToAverage >= _maxCycles) {
    // Leave room for the discarded transient cycle plus at least one
    // extra cycle of budget beyond the averaging window.
    _cyclesToAverage = (_maxCycles > 2) ? (_maxCycles - 2) : 1;
  }

  _phase = AUTOTUNE_RUNNING;
  _succeeded = false;
  _failureReason[0] = '\0';

  _phaseInitialized = false;
  _cycleMin = 0.0f;
  _cycleMax = 0.0f;
  _haveLastBoundary = false;
  _lastBoundaryMs = 0;
  _completedCycleCount = 0;
  _storedCycleCount = 0;
}

float Autotune::step(float measurement, unsigned long nowMs) {
  if (_phase != AUTOTUNE_RUNNING) {
    return 50.0f;
  }

  if (!_phaseInitialized) {
    // Drive toward the setpoint first, rather than leaving the initial
    // relay phase undefined.
    _relayWet = (measurement < _setpoint);
    _phaseInitialized = true;
    _cycleMin = measurement;
    _cycleMax = measurement;
    return _relayWet ? (50.0f + _relayOutput) : (50.0f - _relayOutput);
  }

  if (measurement < _cycleMin) {
    _cycleMin = measurement;
  }
  if (measurement > _cycleMax) {
    _cycleMax = measurement;
  }

  bool previousWet = _relayWet;
  if (measurement < _setpoint - _hysteresis) {
    _relayWet = true;
  } else if (measurement > _setpoint + _hysteresis) {
    _relayWet = false;
  }
  // else: inside the hysteresis band, hold the previous phase.

  if (!previousWet && _relayWet) {
    // dry -> wet crossing: this closes one full cycle (see header comment
    // for why this window captures both the trough and the peak).
    if (_haveLastBoundary) {
      unsigned long periodMs = nowMs - _lastBoundaryMs;
      float amplitude = (_cycleMax - _cycleMin) / 2.0f;
      recordCompletedCycle(periodMs, amplitude);
    }
    _lastBoundaryMs = nowMs;
    _haveLastBoundary = true;
    _cycleMin = measurement;
    _cycleMax = measurement;
  }

  return _relayWet ? (50.0f + _relayOutput) : (50.0f - _relayOutput);
}

void Autotune::recordCompletedCycle(unsigned long periodMs, float amplitude) {
  _completedCycleCount++;

  if (_completedCycleCount > 1) {
    // The first completed cycle is a transient (the relay just started
    // forcing the process); only the ones after it are usable data.
    if (_storedCycleCount < Config::AUTOTUNE_MAX_CYCLES) {
      _periodsMs[_storedCycleCount] = (float)periodMs;
      _amplitudes[_storedCycleCount] = amplitude;
      _storedCycleCount++;
    }

    if (_storedCycleCount >= _cyclesToAverage) {
      checkConvergenceAndFinish();
      if (_phase != AUTOTUNE_RUNNING) {
        return;
      }
    }
  }

  if (_completedCycleCount >= _maxCycles && _phase == AUTOTUNE_RUNNING) {
    abort("max cycles exceeded without stable oscillation");
  }
}

void Autotune::checkConvergenceAndFinish() {
  uint8_t start = _storedCycleCount - _cyclesToAverage;

  float minAmp = _amplitudes[start];
  float maxAmp = _amplitudes[start];
  float sumAmp = 0.0f;
  float sumPeriodMs = 0.0f;

  for (uint8_t i = start; i < _storedCycleCount; i++) {
    if (_amplitudes[i] < minAmp) minAmp = _amplitudes[i];
    if (_amplitudes[i] > maxAmp) maxAmp = _amplitudes[i];
    sumAmp += _amplitudes[i];
    sumPeriodMs += _periodsMs[i];
  }

  float meanAmp = sumAmp / (float)_cyclesToAverage;
  if (meanAmp <= 0.0f) {
    return; // degenerate reading; keep collecting rather than divide by zero
  }

  float spread = (maxAmp - minAmp) / meanAmp;
  if (spread > Config::AUTOTUNE_CONVERGENCE_TOLERANCE) {
    return; // not yet stable; keep collecting more cycles
  }

  float puSeconds = (sumPeriodMs / (float)_cyclesToAverage) / 1000.0f;

  _resultKu = (4.0f * _relayOutput) / (PI * meanAmp);
  _resultPu = puSeconds;
  _resultKp = _resultKu / 3.2f;
  float ti = 2.2f * puSeconds;
  float td = puSeconds / 6.3f;
  _resultKi = (ti > 0.0f) ? (_resultKp / ti) : 0.0f;
  _resultKd = _resultKp * td;

  _phase = AUTOTUNE_DONE;
  _succeeded = true;
}

void Autotune::getResult(float &ku, float &pu, float &kp, float &ki, float &kd) const {
  ku = _resultKu;
  pu = _resultPu;
  kp = _resultKp;
  ki = _resultKi;
  kd = _resultKd;
}

void Autotune::abort() {
  abort("aborted");
}

void Autotune::abort(const char *reason) {
  _phase = AUTOTUNE_DONE;
  _succeeded = false;
  strncpy(_failureReason, reason, sizeof(_failureReason) - 1);
  _failureReason[sizeof(_failureReason) - 1] = '\0';
}
