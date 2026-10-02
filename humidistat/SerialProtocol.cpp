#include "SerialProtocol.h"
#include <ArduinoJson.h>
#include <string.h>

void SerialProtocol::begin(unsigned long baud) {
  Serial.begin(baud);
  _len = 0;
  _lastMessageMillis = millis();
}

bool SerialProtocol::poll(Command &outCmd) {
  outCmd = Command();

  while (Serial.available() > 0) {
    char c = (char)Serial.read();

    if (c == '\n') {
      _buf[_len] = '\0';
      _lastMessageMillis = millis();
      bool matched = parseLine(_buf, outCmd);
      _len = 0;
      return matched;
    } else if (c == '\r') {
      // tolerate CRLF line endings
      continue;
    } else if (_len < Config::SERIAL_LINE_BUF_LEN - 1) {
      _buf[_len++] = c;
    } else {
      // Line too long for the buffer; drop it rather than overflow.
      _len = 0;
    }
  }

  return false;
}

bool SerialProtocol::parseLine(const char *line, Command &outCmd) {
  if (line[0] == '\0') {
    return false;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, line);
  if (err) {
    return false;
  }

  const char *cmd = doc["cmd"] | "";

  if (strcmp(cmd, "setGains") == 0) {
    outCmd.type = CMD_SET_GAINS;
    outCmd.kp = doc["kp"] | 0.0f;
    outCmd.ki = doc["ki"] | 0.0f;
    outCmd.kd = doc["kd"] | 0.0f;
  } else if (strcmp(cmd, "setSetpoint") == 0) {
    outCmd.type = CMD_SET_SETPOINT;
    outCmd.value = doc["value"] | 0.0f;
  } else if (strcmp(cmd, "setSetpointStream") == 0) {
    outCmd.type = CMD_SET_SETPOINT_STREAM;
    outCmd.value = doc["value"] | 0.0f;
  } else if (strcmp(cmd, "getConfig") == 0) {
    outCmd.type = CMD_GET_CONFIG;
  } else if (strcmp(cmd, "setCalibration") == 0) {
    outCmd.type = CMD_SET_CALIBRATION;
    outCmd.calOffset = doc["offset"] | 0.0f;
    outCmd.calSlope = doc["slope"] | 0.0f;
  } else if (strcmp(cmd, "ping") == 0) {
    outCmd.type = CMD_PING;
  } else if (strcmp(cmd, "startAutotune") == 0) {
    outCmd.type = CMD_START_AUTOTUNE;
    outCmd.value = doc["value"] | 0.0f;
    outCmd.hysteresis = doc["hysteresis"] | 0.0f;
    outCmd.relayOutput = doc["relayOutput"] | 0.0f;
  } else if (strcmp(cmd, "abortAutotune") == 0) {
    outCmd.type = CMD_ABORT_AUTOTUNE;
  } else {
    outCmd.type = CMD_NONE;
    return false;
  }

  return true;
}

void SerialProtocol::sendTelemetry(unsigned long t, float rh, float setpoint,
                                    float output, bool fault) {
  JsonDocument doc;
  doc["type"] = "telemetry";
  doc["t"] = t;
  doc["rh"] = rh;
  doc["setpoint"] = setpoint;
  doc["output"] = output;
  doc["fault"] = fault;
  serializeJson(doc, Serial);
  Serial.println();
}

void SerialProtocol::sendConfig(float kp, float ki, float kd, float calOffset,
                                 float calSlope, unsigned long minOnMs,
                                 unsigned long minOffMs, unsigned long windowMs) {
  JsonDocument doc;
  doc["type"] = "config";
  doc["kp"] = kp;
  doc["ki"] = ki;
  doc["kd"] = kd;
  doc["calOffset"] = calOffset;
  doc["calSlope"] = calSlope;
  doc["minOnMs"] = minOnMs;
  doc["minOffMs"] = minOffMs;
  doc["windowMs"] = windowMs;
  serializeJson(doc, Serial);
  Serial.println();
}

void SerialProtocol::sendAutotuneStatus(unsigned long t, uint8_t cycle, float rh,
                                         float setpoint) {
  JsonDocument doc;
  doc["type"] = "autotune";
  doc["t"] = t;
  doc["mode"] = "autotune";
  doc["cycle"] = cycle;
  doc["rh"] = rh;
  doc["setpoint"] = setpoint;
  serializeJson(doc, Serial);
  Serial.println();
}

void SerialProtocol::sendAutotuneResult(bool success, float ku, float pu, float kp,
                                         float ki, float kd, const char *reason) {
  JsonDocument doc;
  doc["type"] = "autotuneResult";
  doc["cmd"] = "autotuneResult";
  doc["success"] = success;
  if (success) {
    doc["ku"] = ku;
    doc["pu"] = pu;
    doc["kp"] = kp;
    doc["ki"] = ki;
    doc["kd"] = kd;
  } else {
    doc["reason"] = reason;
  }
  serializeJson(doc, Serial);
  Serial.println();
}
