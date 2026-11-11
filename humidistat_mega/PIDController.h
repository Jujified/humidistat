// PIDController.h
//
// Pure PID math. No knowledge of valves, sensors, or serial — this class
// just turns (setpoint, measurement, dt) into a bounded control signal.
// Standard form (not velocity form), with integral anti-windup clamping and
// a configurable output range.

#ifndef PID_CONTROLLER_H
#define PID_CONTROLLER_H

class PIDController {
public:
  PIDController(float kp, float ki, float kd, float outMin, float outMax);

  // Runs one PID step. dt is the elapsed time in seconds since the previous
  // call. Returns the control output, clamped to [outMin, outMax].
  float compute(float setpoint, float measurement, float dt);

  // Live gain access (e.g. runtime tuning from the webapp).
  void setGains(float kp, float ki, float kd);
  void getGains(float &kp, float &ki, float &kd) const;

  void setOutputLimits(float outMin, float outMax);

  // Clears accumulated integral and derivative history. Call this when the
  // setpoint jumps discontinuously (e.g. switching control modes) to avoid
  // an output spike from stale state.
  void reset();

private:
  float _kp;
  float _ki;
  float _kd;
  float _outMin;
  float _outMax;

  float _integral;
  float _prevError;
  bool _hasPrevError;

  // Keeps the integral term itself bounded so it can never alone push the
  // output past the configured range (anti-windup).
  void clampIntegral();
};

#endif // PID_CONTROLLER_H
