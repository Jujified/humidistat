// SerialProtocol.h
//
// Communication with the web control panel: one flat JSON object per line,
// newline-terminated, in both directions. See README.md for the message
// list. A general JSON library doesn't fit on the Nano, so the .cpp has a
// small tokenizer/printer for exactly this message shape.
//
// The Nano holds a constant setpoint on its own. Schedules, h(t) functions
// and autotune run in the panel, which streams setpoints (or, for
// autotune, valve commands) once a second; if those stop for
// Config::SERIAL_TIMEOUT_MS the device fails toward dry.

#ifndef SERIAL_PROTOCOL_H
#define SERIAL_PROTOCOL_H

#include <Arduino.h>
#include "Config.h"

enum CommandType : uint8_t {
  CMD_NONE,
  CMD_PING,
  CMD_GET_CONFIG,
  CMD_SET_GAINS,
  CMD_SET_SETPOINT,         // hold this %RH on the device
  CMD_SET_SETPOINT_STREAM,  // panel-driven setpoint (schedule / h(t))
  CMD_SET_OUTPUT,           // panel drives the valve directly (autotune)
  CMD_SET_RH_OFFSET
};

// Which panel feature is streaming, so the screen can say so.
enum StreamSource : uint8_t {
  SRC_FUNCTION = 0,  // h(t) formula
  SRC_SCHEDULE = 1,
  SRC_AUTOTUNE = 2
};

struct Command {
  CommandType type = CMD_NONE;
  float kp = 0.0f, ki = 0.0f, kd = 0.0f;
  float value = 0.0f;        // %RH, valve duty (0-100) or offset
  bool start = false;        // stream/output: first message of a new run
  bool relay = false;        // setOutput: switch the valve immediately
  StreamSource src = SRC_FUNCTION;
  uint8_t seg = 0, count = 0;  // schedule: current interval (0-based) of count
  uint32_t remS = 0;           // schedule: seconds left in this interval
  uint8_t cycle = 0;           // autotune: oscillation cycle
};

struct Telemetry {
  unsigned long t;
  float rh, setpoint, output;
  bool fault;
  const __FlashStringHelper *mode;  // "hold", "stream" or "manual"
  bool hasTemp;
  float tempC;
  bool hasPressure;
  float bmpTempC, pressureHpa;
};

class SerialProtocol {
public:
  void begin(unsigned long baud);

  // Call every loop(). Returns true and fills outCmd when a complete line
  // parsed as a known command. Any complete line counts as liveness.
  bool poll(Command &outCmd);

  unsigned long lastMessageMillis() const { return _lastMessageMillis; }
  bool hasReceived() const { return _hasReceived; }

  void sendTelemetry(const Telemetry &tm);
  void sendConfig(float kp, float ki, float kd, float rhOffset, bool aht,
                  bool bmp, bool oled);
  // Something was changed with the device's own knob/buttons. what is
  // "setpoint" or "stop"; value is the %RH now held; stopped names what
  // it ended: "stream", "manual" or "".
  void sendLocalEvent(const __FlashStringHelper *what, float value,
                      const __FlashStringHelper *stopped);

private:
  char _buf[Config::SERIAL_LINE_BUF_LEN];
  uint8_t _len = 0;
  unsigned long _lastMessageMillis = 0;
  bool _hasReceived = false;

  bool parseLine(const char *line, Command &outCmd);
};

#endif // SERIAL_PROTOCOL_H
