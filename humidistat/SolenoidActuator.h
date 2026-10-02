// SolenoidActuator.h
//
// Actuator implementation for the SMC VK332Y-6G-M5 3-port/2-position
// solenoid valve. The valve is on/off only, so a continuous PID output is
// realized as time-proportioning control: within a fixed window, the valve
// sits "wet" for a fraction of the window and "dry" for the rest.
//
// This is the module to replace (with a new Actuator implementation) when
// swapping in a future stepper-driven proportional valve — PIDController
// and humidistat.ino don't need to change.

#ifndef SOLENOID_ACTUATOR_H
#define SOLENOID_ACTUATOR_H

#include <Arduino.h>
#include "Actuator.h"

class SolenoidActuator : public Actuator {
public:
  SolenoidActuator(uint8_t pin, unsigned long windowMs,
                    unsigned long minOnMs, unsigned long minOffMs);

  // Configures the pin as OUTPUT and drives it to the dry/de-energized
  // level. Call once from setup().
  void begin();

  // Stores the target "percent wet" duty (0-100, clamped) for the *next*
  // window boundary. Does not touch the pin directly.
  void setOutput(float dutyPercentWet) override;

  // Millis()-driven window state machine. Must be called every loop()
  // iteration (cheap; just compares elapsed time) so wet/dry transitions
  // happen promptly.
  void update() override;

  // Immediately forces the valve to the dry/safe position and holds it
  // there (used for sensor/comm fault handling). Cleared by the next
  // setOutput() + window rollover.
  void forceSafeState();

  // Relay mode: used by autotune. When enabled, setOutput() treats values
  // >=50 as a "drive wet now" command and <50 as "drive dry now" command,
  // applying the pin change immediately (subject to the min-on/min-off
  // floor) instead of waiting for the next PWM window boundary. Ordinary
  // time-proportioning (fractional duty via the windowed state machine) is
  // unaffected when relay mode is off, which is the default.
  //
  // The windowed path only recomputes its wet/dry split at window
  // boundaries (every windowMs), which is correct for smoothing a slowly-
  // varying PID duty but would inject up to windowMs of random dead time
  // into a relay's on/off transitions - fatal to autotune's limit-cycle
  // period/amplitude measurement. Relay mode bypasses the window entirely.
  void setRelayMode(bool enabled);
  bool isRelayMode() const { return _relayMode; }

  // What the state machine is actually doing right now, for telemetry.
  float getCurrentDuty() const { return _targetDuty; }
  bool isWet() const { return _valveWet; }

private:
  uint8_t _pin;
  unsigned long _windowMs;
  unsigned long _minOnMs;
  unsigned long _minOffMs;

  float _targetDuty;             // last commanded duty, 0-100
  unsigned long _windowStart;    // millis() at the start of the current window
  unsigned long _wetTimeThisWindow; // computed wet-time for the current window
  bool _valveWet;                 // current physical pin state (logical)
  bool _forcedSafe;

  bool _relayMode;
  unsigned long _lastTransitionMillis; // for the relay-mode min-on/off floor

  void startNewWindow(unsigned long now);
  void applyPinState(bool wet);
  // Applies desiredWet immediately if the min-on/min-off floor since the
  // last transition has elapsed; otherwise leaves the pin as-is and relies
  // on a later update()/setOutput() call to retry once the floor clears.
  void tryApplyRelayState(bool desiredWet);
};

#endif // SOLENOID_ACTUATOR_H
