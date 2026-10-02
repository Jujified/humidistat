// SerialProtocol.h
//
// Owns all communication with the web control panel. Protocol is
// line-based JSON: one JSON object per line, newline-terminated, in both
// directions. See README.md for the full message spec as actually
// implemented here.

#ifndef SERIAL_PROTOCOL_H
#define SERIAL_PROTOCOL_H

#include <Arduino.h>
#include "Config.h"

enum CommandType {
  CMD_NONE,
  CMD_SET_GAINS,
  CMD_SET_SETPOINT,
  CMD_SET_SETPOINT_STREAM,
  CMD_GET_CONFIG,
  CMD_SET_CALIBRATION,
  CMD_PING,
  CMD_START_AUTOTUNE,
  CMD_ABORT_AUTOTUNE
};

struct Command {
  CommandType type = CMD_NONE;
  float kp = 0.0f;
  float ki = 0.0f;
  float kd = 0.0f;
  float value = 0.0f;       // setSetpoint / setSetpointStream / startAutotune setpoint
  float calOffset = 0.0f;   // setCalibration offset (mV)
  float calSlope = 0.0f;    // setCalibration slope (mV/%RH)
  float hysteresis = 0.0f;  // startAutotune hysteresis (%RH)
  float relayOutput = 0.0f; // startAutotune relay half-amplitude (duty units)
};

class SerialProtocol {
public:
  void begin(unsigned long baud);

  // Call every loop() iteration. Consumes any buffered serial bytes; if a
  // complete line was received and parsed into a known command, fills
  // outCmd and returns true. Returns false otherwise (nothing received,
  // line still incomplete, or the line didn't parse as a known command).
  // Receiving ANY complete line (even an unrecognized one) still counts as
  // liveness and updates lastMessageMillis().
  bool poll(Command &outCmd);

  // millis() timestamp of the last complete line received. Used by the
  // caller to detect a comm timeout while in browser-driven setpoint mode.
  unsigned long lastMessageMillis() const { return _lastMessageMillis; }

  void sendTelemetry(unsigned long t, float rh, float setpoint, float output, bool fault);

  void sendConfig(float kp, float ki, float kd, float calOffset, float calSlope,
                   unsigned long minOnMs, unsigned long minOffMs, unsigned long windowMs);

  // Periodic progress update while autotune is running.
  void sendAutotuneStatus(unsigned long t, uint8_t cycle, float rh, float setpoint);

  // Final outcome. On failure, ku/pu/kp/ki/kd are ignored by the receiver
  // (only "reason" is meaningful) but are still passed for a uniform
  // signature; pass zeros.
  void sendAutotuneResult(bool success, float ku, float pu, float kp, float ki,
                           float kd, const char *reason);

private:
  char _buf[Config::SERIAL_LINE_BUF_LEN];
  size_t _len = 0;
  unsigned long _lastMessageMillis = 0;

  bool parseLine(const char *line, Command &outCmd);
};

#endif // SERIAL_PROTOCOL_H
