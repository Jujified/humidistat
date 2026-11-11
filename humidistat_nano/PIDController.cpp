#include "PIDController.h"

PIDController::PIDController(float kp, float ki, float kd, float outMin, float outMax)
  : _kp(kp), _ki(ki), _kd(kd), _outMin(outMin), _outMax(outMax),
    _integral(0.0f), _prevError(0.0f), _hasPrevError(false) {}

float PIDController::compute(float setpoint, float measurement, float dt) {
  if (dt <= 0.0f) {
    dt = 0.0f;
  }

  float error = setpoint - measurement;

  _integral += error * dt;
  clampIntegral();

  float derivative = 0.0f;
  if (_hasPrevError && dt > 0.0f) {
    derivative = (error - _prevError) / dt;
  }
  _prevError = error;
  _hasPrevError = true;

  float output = (_kp * error) + (_ki * _integral) + (_kd * derivative);

  if (output > _outMax) {
    output = _outMax;
  } else if (output < _outMin) {
    output = _outMin;
  }

  return output;
}

void PIDController::setGains(float kp, float ki, float kd) {
  _kp = kp;
  _ki = ki;
  _kd = kd;
  clampIntegral();
}

void PIDController::getGains(float &kp, float &ki, float &kd) const {
  kp = _kp;
  ki = _ki;
  kd = _kd;
}

void PIDController::setOutputLimits(float outMin, float outMax) {
  _outMin = outMin;
  _outMax = outMax;
  clampIntegral();
}

void PIDController::reset() {
  _integral = 0.0f;
  _prevError = 0.0f;
  _hasPrevError = false;
}

void PIDController::clampIntegral() {
  if (_ki == 0.0f) {
    _integral = 0.0f;
    return;
  }
  // Bound the integral so that ki*integral alone can never exceed the
  // output range — this is the anti-windup clamp.
  float maxIntegral = _outMax / _ki;
  float minIntegral = _outMin / _ki;
  if (maxIntegral < minIntegral) {
    float tmp = maxIntegral;
    maxIntegral = minIntegral;
    minIntegral = tmp;
  }
  if (_integral > maxIntegral) {
    _integral = maxIntegral;
  } else if (_integral < minIntegral) {
    _integral = minIntegral;
  }
}
