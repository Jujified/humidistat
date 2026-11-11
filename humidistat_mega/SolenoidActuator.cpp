#include "SolenoidActuator.h"
#include "Config.h"

SolenoidActuator::SolenoidActuator(uint8_t pin, unsigned long windowMs,
                                    unsigned long minOnMs, unsigned long minOffMs)
  : _pin(pin), _windowMs(windowMs), _minOnMs(minOnMs), _minOffMs(minOffMs),
    _targetDuty(0.0f), _windowStart(0), _wetTimeThisWindow(0),
    _valveWet(false), _forcedSafe(false), _relayMode(false),
    _lastTransitionMillis(0) {}

void SolenoidActuator::begin() {
  pinMode(_pin, OUTPUT);
  applyPinState(false);
  _windowStart = millis();
  _wetTimeThisWindow = 0;
  _targetDuty = 0.0f;
  _forcedSafe = false;
  _relayMode = false;
}

void SolenoidActuator::setOutput(float dutyPercentWet) {
  if (dutyPercentWet < 0.0f) {
    dutyPercentWet = 0.0f;
  } else if (dutyPercentWet > 100.0f) {
    dutyPercentWet = 100.0f;
  }
  _targetDuty = dutyPercentWet;
  // A fresh command is a signal that whatever caused a forced-safe state
  // has cleared upstream (main sketch only calls setOutput() again once the
  // fault condition is gone); resume normal operation.
  _forcedSafe = false;

  if (_relayMode) {
    tryApplyRelayState(dutyPercentWet >= 50.0f);
  }
}

void SolenoidActuator::update() {
  if (_forcedSafe) {
    applyPinState(false);
    return;
  }

  if (_relayMode) {
    // Retry a transition that was deferred by the min-on/min-off floor;
    // no-op if we're already in the desired state.
    tryApplyRelayState(_targetDuty >= 50.0f);
    return;
  }

  unsigned long now = millis();
  if (now - _windowStart >= _windowMs) {
    startNewWindow(now);
  }

  unsigned long elapsed = now - _windowStart;
  bool shouldBeWet = elapsed < _wetTimeThisWindow;
  if (shouldBeWet != _valveWet) {
    applyPinState(shouldBeWet);
  }
}

void SolenoidActuator::forceSafeState() {
  _forcedSafe = true;
  _targetDuty = 0.0f;
  _wetTimeThisWindow = 0;
  applyPinState(false);
}

void SolenoidActuator::setRelayMode(bool enabled) {
  _relayMode = enabled;
  if (!enabled) {
    // Start a clean time-proportioning window when resuming normal
    // operation rather than resuming mid-way through a stale one.
    _windowStart = millis();
  }
}

void SolenoidActuator::tryApplyRelayState(bool desiredWet) {
  if (desiredWet == _valveWet) {
    return;
  }
  unsigned long floor = _valveWet ? _minOnMs : _minOffMs;
  if (millis() - _lastTransitionMillis >= floor) {
    applyPinState(desiredWet);
  }
  // else: deferred. update() will retry on a later tick once the floor
  // since the last transition has elapsed.
}

void SolenoidActuator::startNewWindow(unsigned long now) {
  _windowStart = now;

  unsigned long wetTime = (unsigned long)((_targetDuty / 100.0f) * (float)_windowMs);

  if (_targetDuty <= 0.0f) {
    wetTime = 0;
  } else if (_targetDuty >= 100.0f) {
    wetTime = _windowMs;
  } else {
    // Enforce the min-on/min-off floor by rounding to the nearest extreme
    // when the raw duty math would otherwise produce a too-short segment.
    // Wet and dry segments are contiguous within the window (wet first,
    // then dry), so this caps the valve to at most 2 transitions/window
    // regardless of what the PID output does between windows.
    if (wetTime < _minOnMs) {
      wetTime = 0;
    } else if ((_windowMs - wetTime) < _minOffMs) {
      wetTime = _windowMs;
    }
  }

  _wetTimeThisWindow = wetTime;
}

void SolenoidActuator::applyPinState(bool wet) {
  digitalWrite(_pin, wet ? Config::VALVE_WET_LEVEL : Config::VALVE_DRY_LEVEL);
  _valveWet = wet;
  _lastTransitionMillis = millis();
}
