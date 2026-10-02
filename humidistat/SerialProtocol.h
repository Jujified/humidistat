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
  CMD_ABORT_AUTOTUNE,
  CMD_SCHED_CLEAR,
  CMD_SCHED_ADD,
  CMD_SCHED_START,
  CMD_SCHED_STOP,
  CMD_SCHED_GET
};

struct Command {
  CommandType type = CMD_NONE;
  float kp = 0.0f;
  float ki = 0.0f;
  float kd = 0.0f;
  float value = 0.0f;       // setSetpoint / setSetpointStream / startAutotune setpoint / schedAdd %RH
  float calOffset = 0.0f;   // setCalibration offset (mV)
  float calSlope = 0.0f;    // setCalibration slope (mV/%RH)
  float hysteresis = 0.0f;  // startAutotune hysteresis (%RH)
  float relayOutput = 0.0f; // startAutotune relay half-amplitude (duty units)
  uint8_t index = 0;        // schedAdd interval index
  uint32_t durationS = 0;   // schedAdd interval duration (s)
  bool ramp = false;        // schedAdd: ramp from the previous interval instead of stepping
  uint8_t count = 0;        // schedStart: how many intervals the panel uploaded
  uint16_t passes = 1;      // schedStart: total passes through the list, 0 = forever
  bool hasEndRh = false;    // schedStart: go to endRh when the run ends (else hold last)
  float endRh = 0.0f;
  uint32_t offsetS = 0;     // schedStart: begin this many seconds into the run
  bool hasFromRh = false;   // schedStart: %RH a ramping first interval starts from
  float fromRh = 0.0f;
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
  // caller to detect a comm timeout while in browser-driven setpoint mode
  // (a schedule runs on the device and has no such timeout).
  unsigned long lastMessageMillis() const { return _lastMessageMillis; }

  void sendTelemetry(unsigned long t, float rh, float setpoint, float output, bool fault);

  void sendConfig(float kp, float ki, float kd, float calOffset, float calSlope,
                   unsigned long minOnMs, unsigned long minOffMs, unsigned long windowMs,
                   uint8_t scheduleMaxSegments);

  // Periodic progress update while autotune is running.
  void sendAutotuneStatus(unsigned long t, uint8_t cycle, float rh, float setpoint);

  // Final outcome. On failure, ku/pu/kp/ki/kd are ignored by the receiver
  // (only "reason" is meaningful) but are still passed for a uniform
  // signature; pass zeros.
  void sendAutotuneResult(bool success, float ku, float pu, float kp, float ki,
                           float kd, const char *reason);

  // Reply to every sched* upload/control command, so the panel can pace an
  // upload one line at a time and retry a line that got lost. cmd is the
  // short command name ("clear", "add", "start", "stop"), index echoes the
  // interval a schedAdd was for (0 otherwise), count is the number of
  // intervals now stored, and reason is only meaningful when !ok.
  void sendScheduleAck(const char *cmd, bool ok, uint8_t index, uint8_t count,
                        const char *reason);

  // Schedule progress: sent every control tick while a run is in progress,
  // once when it ends, and in reply to schedGet. state is "idle", "run" or
  // "done"; segment and pass are 0-based.
  void sendScheduleStatus(const char *state, uint8_t segment, uint8_t count,
                           unsigned long remainingS, unsigned long pass,
                           unsigned int passes, unsigned long elapsedS);

private:
  char _buf[Config::SERIAL_LINE_BUF_LEN];
  size_t _len = 0;
  unsigned long _lastMessageMillis = 0;

  bool parseLine(const char *line, Command &outCmd);
};

#endif // SERIAL_PROTOCOL_H
