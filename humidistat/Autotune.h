// Autotune.h
//
// Relay-feedback PID autotune (Astrom-Hagglund method). A self-contained
// state machine, analogous in spirit to PIDController: it owns no
// knowledge of serial or the specific actuator. The caller feeds it
// measurements each control tick and gets back a relay output value in the
// same 0-100 duty units SolenoidActuator::setOutput() expects, to pass
// straight through.
//
// Relay convention: since this firmware's PID/actuator output is an
// unsigned 0-100 "percent wet" duty (not the signed +/-100 convention a
// relay is sometimes described with), the relay swings symmetrically
// around the 50 midpoint: "wet" = 50+relayOutput, "dry" = 50-relayOutput.
// relayOutput is therefore the relay's half-amplitude "d" and the
// Ku = 4*d/(pi*a) formula applies unchanged.
//
// Peak/trough detection: a running min/max of the measurement is
// accumulated continuously and reset every time the relay switches from
// "dry" to "wet" (this is the "full cycle" boundary - period is measured
// between two consecutive same-direction crossings, and thanks to process
// lag both the cycle's trough (just after the dry->wet crossing) and its
// peak (just before the next one) fall inside that window). The first
// completed cycle is discarded as transient; oscillation is considered
// converged once `cyclesToAverage` consecutive cycles have amplitudes
// within Config::AUTOTUNE_CONVERGENCE_TOLERANCE of their mean.

#ifndef AUTOTUNE_H
#define AUTOTUNE_H

#include <Arduino.h>
#include "Config.h"

enum AutotunePhase {
  AUTOTUNE_IDLE,
  AUTOTUNE_RUNNING,
  AUTOTUNE_DONE
};

class Autotune {
public:
  Autotune();

  // hysteresis in %RH, relayOutput is the relay's half-amplitude on the
  // 0-100 duty scale (clamped to [Config::AUTOTUNE_MIN_RELAY_OUTPUT,
  // Config::AUTOTUNE_MAX_RELAY_OUTPUT]). cyclesToAverage/maxCycles bound
  // the run; maxCycles is clamped to Config::AUTOTUNE_MAX_CYCLES.
  void begin(float setpoint, float hysteresis, float relayOutput,
             uint8_t cyclesToAverage, uint8_t maxCycles);

  // Call every control-loop tick while running. Returns the relay output
  // to send to the actuator via setOutput(). The very first call after
  // begin() establishes the initial relay phase from the measurement and
  // does not count as a crossing.
  float step(float measurement, unsigned long nowMs);

  // True once cyclesToAverage stable cycles have been captured, or the
  // run was aborted (maxCycles exceeded, fault, or operator cancel).
  bool isComplete() const { return _phase == AUTOTUNE_DONE; }
  bool didSucceed() const { return _succeeded; }
  const char *getFailureReason() const { return _failureReason; }

  // Valid only after isComplete() && didSucceed(). pu is in seconds.
  void getResult(float &ku, float &pu, float &kp, float &ki, float &kd) const;

  // How many full cycles have been observed so far (including the
  // discarded transient one), for progress reporting.
  uint8_t currentCycle() const { return _completedCycleCount; }

  // Operator-triggered or safety-triggered cancel.
  void abort();
  void abort(const char *reason);

private:
  AutotunePhase _phase;
  bool _succeeded;
  char _failureReason[40];

  float _setpoint;
  float _hysteresis;
  float _relayOutput;
  uint8_t _cyclesToAverage;
  uint8_t _maxCycles;

  bool _phaseInitialized;
  bool _relayWet;

  float _cycleMin;
  float _cycleMax;

  bool _haveLastBoundary;
  unsigned long _lastBoundaryMs;

  uint8_t _completedCycleCount; // includes the discarded first cycle
  uint8_t _storedCycleCount;
  float _amplitudes[Config::AUTOTUNE_MAX_CYCLES];
  float _periodsMs[Config::AUTOTUNE_MAX_CYCLES];

  float _resultKu;
  float _resultPu;
  float _resultKp;
  float _resultKi;
  float _resultKd;

  void recordCompletedCycle(unsigned long periodMs, float amplitude);
  void checkConvergenceAndFinish();
};

#endif // AUTOTUNE_H
