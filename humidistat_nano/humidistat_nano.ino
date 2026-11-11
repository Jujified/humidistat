// humidistat_nano.ino
//
// Humidistat firmware for the Nano build (ATmega328P): AHT20+BMP280 sensor,
// SSD1306 OLED with rotary encoder + Back button, valve through a MOSFET
// module. See Config.h for pins and wiring notes, README.md for the
// protocol. (The original Mega + HIH-4021 build lives in humidistat_mega/.)
//
// The device itself holds a constant target %RH with a PID loop. Anything
// that changes the target over time - schedules, h(t) functions, autotune -
// runs in the web app, which streams setpoints or valve commands; if they
// stop arriving the device fails toward dry.
//
// This file is orchestration only: control-loop cadence, dispatch of
// serial commands and front-panel actions, and EEPROM persistence.

#include <EEPROM.h>
#include <Wire.h>
#include "Config.h"
#include "PIDController.h"
#include "SolenoidActuator.h"
#include "HumiditySensor.h"
#include "SerialProtocol.h"
#include "FrontPanel.h"

enum DeviceMode : uint8_t {
  MODE_HOLD,    // PID holds `setpoint` (set on the device or by the web app)
  MODE_STREAM,  // PID follows setpoints streamed by the web app
  MODE_MANUAL   // the web app drives the valve directly (autotune)
};

PIDController pid(Config::DEFAULT_KP, Config::DEFAULT_KI, Config::DEFAULT_KD,
                  Config::PID_OUTPUT_MIN, Config::PID_OUTPUT_MAX);
SolenoidActuator valve(Config::SOLENOID_PIN, Config::PWM_WINDOW_MS,
                       Config::VALVE_MIN_ON_MS, Config::VALVE_MIN_OFF_MS);
HumiditySensor sensor;
SerialProtocol proto;
FrontPanel panel;
PanelStatus panelStatus;

DeviceMode mode = MODE_HOLD;
float setpoint = Config::DEFAULT_SETPOINT;
float manualDuty = 0.0f;
float lastRh = 0.0f;
bool sensorFault = false;  // until the first reading (valve starts dry anyway)
bool commFault = false;
unsigned long lastControlMillis = 0;

// What the web app said it is running, for the screen.
StreamSource streamSrc = SRC_FUNCTION;
uint8_t streamSeg = 0, streamCount = 0, tuneCycle = 0;
uint32_t streamRemS = 0;

// Set when the device's own controls take over from a web-app run. Stream
// and valve commands still in flight are then ignored until the web app
// starts a new run (its first message carries "start":true) or sets a
// target, so they can't silently undo the knob.
bool remoteLatched = false;

float savedSetpoint;
float savedKp, savedKi, savedKd;
float savedRhOffset;
uint8_t savedScreenTimeout;

void handleCommand(const Command &cmd);
void handlePanelAction(const PanelAction &action);
void holdSetpoint(float value);
void sendConfigEcho();
void refreshPanelStatus();
void loadSettings();
void saveSettings();

void setup() {
  proto.begin(Config::SERIAL_BAUD);
  valve.begin();

  Wire.begin();
  Wire.setClock(Config::I2C_CLOCK_HZ);
  Wire.setWireTimeout(Config::I2C_TIMEOUT_US, true);

  loadSettings();
  sensor.begin();

  if (panel.begin(savedScreenTimeout)) {
    if (sensor.ahtResponding()) {
      panel.showToast(F("AHT20 found"), sensor.bmpPresent() ? F("+ BMP280") : nullptr);
    } else {
      panel.showToast(F("AHT20 not found"), F("check wiring"));
    }
  }
  // u8x8.begin() restarts Wire; the timeout setting survives that, but set
  // it again so nothing depends on library internals.
  Wire.setWireTimeout(Config::I2C_TIMEOUT_US, true);
  lastControlMillis = millis();
}

void loop() {
  Command cmd;
  if (proto.poll(cmd)) {
    handleCommand(cmd);
  }

  // While the web app drives the device, silence means it was closed,
  // the laptop slept or the cable came out: fail toward dry. Checked every
  // pass so it engages promptly.
  commFault = (mode != MODE_HOLD) &&
              (millis() - proto.lastMessageMillis()) > Config::SERIAL_TIMEOUT_MS;
  if (commFault) {
    valve.forceSafeState();
  }

  unsigned long now = millis();
  if (now - lastControlMillis >= Config::CONTROL_LOOP_INTERVAL_MS) {
    float dt = (now - lastControlMillis) / 1000.0f;
    lastControlMillis = now;

    lastRh = sensor.readRH();
    sensorFault = sensor.isFaulted();
    bool faulted = sensorFault || commFault;

    if (faulted) {
      valve.forceSafeState();
      pid.reset();  // no integral wind-up against a bad or stale reading
    } else if (mode == MODE_MANUAL) {
      valve.setOutput(manualDuty);
    } else {
      valve.setOutput(pid.compute(setpoint, lastRh, dt));
    }

    Telemetry tm;
    tm.t = now;
    tm.rh = lastRh;
    tm.setpoint = setpoint;
    tm.output = valve.getCurrentDuty();
    tm.fault = faulted;
    tm.mode = mode == MODE_STREAM ? F("stream") : mode == MODE_MANUAL ? F("manual") : F("hold");
    tm.hasTemp = sensor.hasTemperature();
    tm.tempC = sensor.temperatureC();
    tm.hasPressure = sensor.hasPressure();
    tm.bmpTempC = sensor.bmpTemperatureC();
    tm.pressureHpa = sensor.pressureHpa();
    proto.sendTelemetry(tm);
  }

  valve.update();

  if (panel.isPresent()) {
    refreshPanelStatus();
    panel.update(panelStatus, millis());
    PanelAction action;
    if (panel.takeAction(action)) {
      handlePanelAction(action);
    }
  }
}

// Leaves manual valve control (if active) and starts the PID fresh.
void leaveMode(DeviceMode next) {
  if (mode == MODE_MANUAL && next != MODE_MANUAL) {
    valve.setRelayMode(false);
  }
  if (mode != next) {
    pid.reset();
  }
  mode = next;
}

void handleCommand(const Command &cmd) {
  switch (cmd.type) {
    case CMD_SET_GAINS:
      pid.setGains(cmd.kp, cmd.ki, cmd.kd);
      saveSettings();
      sendConfigEcho();
      break;

    case CMD_SET_SETPOINT:
      remoteLatched = false;
      panel.cancelEdit();
      leaveMode(MODE_HOLD);
      setpoint = constrain(cmd.value, 0.0f, 100.0f);
      saveSettings();
      break;

    case CMD_SET_SETPOINT_STREAM:
      if (cmd.start) {
        remoteLatched = false;
        panel.cancelEdit();  // a new run, not just its next value
      }
      if (remoteLatched) break;  // the device's controls took over
      leaveMode(MODE_STREAM);
      setpoint = constrain(cmd.value, 0.0f, 100.0f);
      streamSrc = cmd.src;
      streamSeg = cmd.seg;
      streamCount = cmd.count;
      streamRemS = cmd.remS;
      break;

    case CMD_SET_OUTPUT:
      if (cmd.start) {
        remoteLatched = false;
        panel.cancelEdit();
      }
      if (remoteLatched) break;
      leaveMode(MODE_MANUAL);
      valve.setRelayMode(cmd.relay);
      manualDuty = constrain(cmd.value, 0.0f, 100.0f);
      streamSrc = SRC_AUTOTUNE;
      tuneCycle = cmd.cycle;
      if (!sensorFault) {
        valve.setOutput(manualDuty);  // act now, not at the next tick
      }
      break;

    case CMD_SET_RH_OFFSET:
      sensor.setRhOffset(cmd.value);
      saveSettings();
      sendConfigEcho();
      break;

    case CMD_GET_CONFIG:
      sendConfigEcho();
      break;

    default:
      break;
  }
}

// Holds `value` after the knob/menu took over from whatever the web app was
// running, and tells the web app why its run ended.
void holdFromDevice(const __FlashStringHelper *what, float value) {
  const __FlashStringHelper *stopped = mode == MODE_STREAM   ? F("stream")
                                       : mode == MODE_MANUAL ? F("manual")
                                                             : F("");
  if (mode != MODE_HOLD) {
    remoteLatched = true;
  }
  leaveMode(MODE_HOLD);
  setpoint = constrain(value, 0.0f, 100.0f);
  saveSettings();
  proto.sendLocalEvent(what, setpoint, stopped);
  panel.showToast(F("Holding"), nullptr, setpoint);
}

void handlePanelAction(const PanelAction &action) {
  switch (action.type) {
    case PANEL_ACTION_SET_SETPOINT:
      holdFromDevice(F("setpoint"), action.value);
      break;
    case PANEL_ACTION_STOP_PANEL_RUN:
      if (mode != MODE_HOLD) {
        holdFromDevice(F("stop"), setpoint);
      }
      break;
    case PANEL_ACTION_SET_SCREEN_TIMEOUT:
      savedScreenTimeout = (uint8_t)action.value;
      EEPROM.update(Config::EEPROM_ADDR_SCREEN_TIMEOUT, savedScreenTimeout);
      break;
    default:
      break;
  }
}

void sendConfigEcho() {
  float kp, ki, kd;
  pid.getGains(kp, ki, kd);
  proto.sendConfig(kp, ki, kd, sensor.rhOffset(), sensor.ahtResponding(),
                   sensor.bmpPresent(), panel.isPresent());
}

void refreshPanelStatus() {
  PanelStatus &s = panelStatus;
  s.rh = lastRh;
  s.setpoint = setpoint;
  s.duty = valve.getCurrentDuty();
  s.sensorFault = sensorFault;
  s.commFault = commFault;
  s.mode = mode == MODE_STREAM   ? PANEL_MODE_STREAM
           : mode == MODE_MANUAL ? PANEL_MODE_MANUAL
                                 : PANEL_MODE_HOLD;
  s.src = streamSrc;
  s.seg = streamSeg;
  s.count = streamCount;
  s.remS = streamRemS;
  s.cycle = tuneCycle;
  s.usbActive = proto.hasReceived() &&
                (millis() - proto.lastMessageMillis()) < Config::USB_ACTIVE_MS;
  s.hasTemp = sensor.hasTemperature();
  s.tempC = sensor.temperatureC();
  s.bmpPresent = sensor.bmpPresent();
  s.hasPressure = sensor.hasPressure();
  s.bmpTempC = sensor.bmpTemperatureC();
  s.pressureHpa = sensor.pressureHpa();
  s.rhOffset = sensor.rhOffset();
  pid.getGains(s.kp, s.ki, s.kd);
}

// ---- EEPROM ----
// Written only when a value actually changed (EEPROM cells wear out).

template <typename T>
void putIfChanged(int addr, const T &value, T &shadow) {
  if (value != shadow) {
    EEPROM.put(addr, value);
    shadow = value;
  }
}

void loadSettings() {
  if (EEPROM.read(Config::EEPROM_ADDR_MAGIC) != Config::EEPROM_MAGIC_VALUE) {
    // Blank EEPROM, or one left by other firmware: start from defaults.
    EEPROM.put(Config::EEPROM_ADDR_KP, Config::DEFAULT_KP);
    EEPROM.put(Config::EEPROM_ADDR_KI, Config::DEFAULT_KI);
    EEPROM.put(Config::EEPROM_ADDR_KD, Config::DEFAULT_KD);
    EEPROM.put(Config::EEPROM_ADDR_SETPOINT, Config::DEFAULT_SETPOINT);
    EEPROM.put(Config::EEPROM_ADDR_RH_OFFSET, 0.0f);
    EEPROM.update(Config::EEPROM_ADDR_SCREEN_TIMEOUT, Config::DEFAULT_SCREEN_TIMEOUT_INDEX);
    EEPROM.update(Config::EEPROM_ADDR_MAGIC, Config::EEPROM_MAGIC_VALUE);
  }
  EEPROM.get(Config::EEPROM_ADDR_KP, savedKp);
  EEPROM.get(Config::EEPROM_ADDR_KI, savedKi);
  EEPROM.get(Config::EEPROM_ADDR_KD, savedKd);
  EEPROM.get(Config::EEPROM_ADDR_SETPOINT, savedSetpoint);
  EEPROM.get(Config::EEPROM_ADDR_RH_OFFSET, savedRhOffset);
  savedScreenTimeout = EEPROM.read(Config::EEPROM_ADDR_SCREEN_TIMEOUT);

  pid.setGains(savedKp, savedKi, savedKd);
  sensor.setRhOffset(savedRhOffset);
  savedRhOffset = sensor.rhOffset();
  setpoint = constrain(savedSetpoint, 0.0f, 100.0f);
  if (setpoint != setpoint) {  // NaN
    setpoint = Config::DEFAULT_SETPOINT;
  }
}

// Persists whatever changed. Streamed setpoints are deliberately not saved:
// after a power cut the device goes back to the last held target.
void saveSettings() {
  float kp, ki, kd;
  pid.getGains(kp, ki, kd);
  putIfChanged(Config::EEPROM_ADDR_KP, kp, savedKp);
  putIfChanged(Config::EEPROM_ADDR_KI, ki, savedKi);
  putIfChanged(Config::EEPROM_ADDR_KD, kd, savedKd);
  if (mode == MODE_HOLD) {
    putIfChanged(Config::EEPROM_ADDR_SETPOINT, setpoint, savedSetpoint);
  }
  float off = sensor.rhOffset();
  putIfChanged(Config::EEPROM_ADDR_RH_OFFSET, off, savedRhOffset);
}
