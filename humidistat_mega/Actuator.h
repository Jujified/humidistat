// Actuator.h
//
// Abstract actuator interface. This is the seam between the PID/control
// logic and whatever physically drives humidity toward the setpoint.
//
// Today the only implementation is SolenoidActuator (on/off time-
// proportioning valve control). The interface is deliberately generic so a
// future stepper-motor-driven proportional valve can be dropped in as a new
// class implementing this same interface, without touching PIDController or
// humidistat.ino.
//
// A plain abstract base class (rather than struct-of-function-pointers) is
// used here because Arduino's toolchain is standard C++ with virtual
// dispatch support, and a base class gives cleaner call sites
// (actuator->update()) than carrying function pointers + a context void*.

#ifndef ACTUATOR_H
#define ACTUATOR_H

class Actuator {
public:
  virtual ~Actuator() {}

  // Sets the desired control signal. For an on/off time-proportioning valve
  // this is a 0-100 "percent wet" duty value; a future proportional
  // actuator could interpret the same range as a direct position command.
  virtual void setOutput(float value) = 0;

  // Called every loop iteration so time-based devices can advance their
  // internal state machine (e.g. deciding whether the valve should be wet
  // or dry right now within the current PWM window). No-op for actuators
  // that don't need per-iteration updates.
  virtual void update() = 0;
};

#endif // ACTUATOR_H
