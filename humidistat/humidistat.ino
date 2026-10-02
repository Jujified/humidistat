// humidistat.ino
//
// Thin orchestration layer: wires together the sensor, PID, actuator, and
// serial protocol modules. No control logic lives here beyond the
// scheduling glue (control-loop cadence, EEPROM persist-on-change, and
// dispatching parsed serial commands to the right module). See Config.h
// for all tunable constants and wiring notes.

#include <EEPROM.h>
#include "Config.h"
#include "PIDController.h"
#include "Actuator.h"
#include "SolenoidActuator.h"
#include "HumiditySensor.h"
#include "SerialProtocol.h"
#include "Autotune.h"
#include "Schedule.h"

enum SetpointMode {
  MODE_CONSTANT,
  MODE_STREAM,
  MODE_SCHEDULE
};

enum OperatingMode {
  OP_NORMAL,
  OP_AUTOTUNE
};

PIDController pid(Config::DEFAULT_KP, Config::DEFAULT_KI, Config::DEFAULT_KD,
                   Config::PID_OUTPUT_MIN, Config::PID_OUTPUT_MAX);
SolenoidActuator valve(Config::SOLENOID_PIN, Config::PWM_WINDOW_MS,
                        Config::VALVE_MIN_ON_MS, Config::VALVE_MIN_OFF_MS);
HumiditySensor sensor(Config::HUMIDITY_SENSOR_PIN, Config::SENSOR_VSUPPLY);
SerialProtocol proto;
Autotune autotune;
Schedule schedule;

SetpointMode setpointMode = MODE_CONSTANT;
OperatingMode opMode = OP_NORMAL;
float currentSetpoint = 50.0f;
bool commFault = false;
bool sensorFault = false;
unsigned long lastControlMillis = 0;

// EEPROM shadow values, used to avoid writing on every loop iteration —
// only written when the incoming value actually differs.
float lastSavedKp, lastSavedKi, lastSavedKd;
float lastSavedCalOffset, lastSavedCalSlope;
float lastSavedSetpoint;

void loadConfigFromEEPROM();
void saveGainsIfChanged(float kp, float ki, float kd);
void saveCalibrationIfChanged(float offset, float slope);
void saveSetpointIfChanged(float setpoint);
void sendConfigEcho();
void handleCommand(const Command &cmd);
void finishAutotune();
void runScheduleTick(unsigned long now);
void stopSchedule();
void sendScheduleStatus();

void setup() {
  proto.begin(Config::SERIAL_BAUD);
  valve.begin();
  sensor.begin();
  loadConfigFromEEPROM();
  lastControlMillis = millis();
}

void loop() {
  Command cmd;
  if (proto.poll(cmd)) {
    handleCommand(cmd);
  }

  // Safety: a stale browser-driven setpoint stream, or a stale connection
  // during an autotune run, fails toward dry rather than holding/continuing
  // indefinitely. Constant-setpoint and schedule modes have no such
  // timeout — they're meant to keep running standalone. Re-evaluated every
  // loop iteration (not gated by the control-loop cadence below) so the
  // fault engages promptly.
  commFault = ((setpointMode == MODE_STREAM) || (opMode == OP_AUTOTUNE)) &&
              ((millis() - proto.lastMessageMillis()) > Config::SERIAL_TIMEOUT_MS);
  if (commFault) {
    valve.forceSafeState();
    if (opMode == OP_AUTOTUNE && !autotune.isComplete()) {
      autotune.abort("comm timeout");
      finishAutotune();
    }
  }

  unsigned long now = millis();
  if (now - lastControlMillis >= Config::CONTROL_LOOP_INTERVAL_MS) {
    float dt = (now - lastControlMillis) / 1000.0f;
    lastControlMillis = now;

    float rh = sensor.readRH();
    sensorFault = sensor.isFaulted();

    if (opMode == OP_AUTOTUNE) {
      // Note: a comm fault this same iteration would already have called
      // finishAutotune() above (flipping opMode back to OP_NORMAL) before
      // reaching here, so only the sensor-fault path needs handling here.
      if (sensorFault) {
        valve.forceSafeState();
        autotune.abort("sensor fault");
        finishAutotune();
      } else {
        float relayOutput = autotune.step(rh, now);
        valve.setOutput(relayOutput);

        if (autotune.isComplete()) {
          finishAutotune();
        } else {
          proto.sendAutotuneStatus(now, autotune.currentCycle(), rh, currentSetpoint);
        }
      }
    } else {
      if (setpointMode == MODE_SCHEDULE) {
        // The schedule clock keeps running through a sensor fault; only the
        // valve is held safe below.
        runScheduleTick(now);
      }

      bool faulted = sensorFault || commFault;
      if (faulted) {
        valve.forceSafeState();
        if (sensorFault) {
          // Don't let the integral term wind up against a reading that's
          // out of the physically plausible range.
          pid.reset();
        }
      } else {
        float output = pid.compute(currentSetpoint, rh, dt);
        valve.setOutput(output);
      }

      proto.sendTelemetry(now, rh, currentSetpoint, valve.getCurrentDuty(), faulted);
    }
  }

  valve.update();
}

void handleCommand(const Command &cmd) {
  switch (cmd.type) {
    case CMD_SET_GAINS:
      pid.setGains(cmd.kp, cmd.ki, cmd.kd);
      saveGainsIfChanged(cmd.kp, cmd.ki, cmd.kd);
      sendConfigEcho();
      break;

    case CMD_SET_SETPOINT:
      stopSchedule(); // an explicit setpoint overrides a running schedule
      if (setpointMode != MODE_CONSTANT) {
        pid.reset();
      }
      setpointMode = MODE_CONSTANT;
      currentSetpoint = cmd.value;
      saveSetpointIfChanged(cmd.value);
      break;

    case CMD_SET_SETPOINT_STREAM:
      stopSchedule();
      if (setpointMode != MODE_STREAM) {
        pid.reset();
      }
      setpointMode = MODE_STREAM;
      currentSetpoint = cmd.value;
      break;

    case CMD_GET_CONFIG:
      sendConfigEcho();
      break;

    case CMD_SET_CALIBRATION:
      sensor.setCalibration(cmd.calOffset, cmd.calSlope);
      saveCalibrationIfChanged(cmd.calOffset, cmd.calSlope);
      sendConfigEcho();
      break;

    case CMD_START_AUTOTUNE:
      if (opMode != OP_AUTOTUNE) {
        stopSchedule(); // autotune takes over the valve
        autotune.begin(cmd.value, cmd.hysteresis, cmd.relayOutput,
                        Config::AUTOTUNE_DEFAULT_CYCLES_TO_AVERAGE,
                        Config::AUTOTUNE_DEFAULT_MAX_CYCLES);
        valve.setRelayMode(true);
        pid.reset();
        opMode = OP_AUTOTUNE;
      }
      break;

    case CMD_ABORT_AUTOTUNE:
      if (opMode == OP_AUTOTUNE && !autotune.isComplete()) {
        autotune.abort("aborted by operator");
        finishAutotune();
      }
      break;

    case CMD_SCHED_CLEAR:
      stopSchedule();
      schedule.clear();
      proto.sendScheduleAck("clear", true, 0, schedule.count(), "");
      break;

    case CMD_SCHED_ADD: {
      bool ok = schedule.setSegment(cmd.index, cmd.durationS, cmd.value, cmd.ramp);
      proto.sendScheduleAck("add", ok, cmd.index, schedule.count(),
                             schedule.isRunning() ? "schedule is running"
                                                  : "bad interval");
      break;
    }

    case CMD_SCHED_START:
      if (opMode == OP_AUTOTUNE) {
        proto.sendScheduleAck("start", false, 0, schedule.count(), "autotune is running");
      } else if (cmd.count == 0 || cmd.count != schedule.count()) {
        // The panel says how many intervals it uploaded; refuse to run a
        // list that doesn't match rather than a truncated one.
        proto.sendScheduleAck("start", false, 0, schedule.count(), "interval count mismatch");
      } else {
        // No pid.reset() here: the first interval is just a setpoint change,
        // and keeping the integral avoids a bump when starting from steady
        // state.
        unsigned long now = millis();
        schedule.start(cmd.passes, cmd.hasFromRh ? cmd.fromRh : currentSetpoint,
                        cmd.hasEndRh, cmd.endRh, cmd.offsetS, now);
        setpointMode = MODE_SCHEDULE;
        proto.sendScheduleAck("start", true, 0, schedule.count(), "");
        runScheduleTick(now);
      }
      break;

    case CMD_SCHED_STOP:
      stopSchedule();
      proto.sendScheduleAck("stop", true, 0, schedule.count(), "");
      break;

    case CMD_SCHED_GET:
      sendScheduleStatus();
      break;

    case CMD_PING:
    case CMD_NONE:
    default:
      break;
  }
}

// Reports the autotune outcome (success or failure) and restores normal
// PID operation using whatever gains were active before autotune started
// — autotune never applies its own result automatically. Safe to call for
// any completion path (natural convergence, maxCycles exhaustion, operator
// abort, or a fault-triggered abort) since it only reads autotune's final
// state, which abort() and successful convergence both leave consistent.
void finishAutotune() {
  if (autotune.didSucceed()) {
    float ku, pu, kp, ki, kd;
    autotune.getResult(ku, pu, kp, ki, kd);
    proto.sendAutotuneResult(true, ku, pu, kp, ki, kd, "");
  } else {
    proto.sendAutotuneResult(false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                              autotune.getFailureReason());
  }

  opMode = OP_NORMAL;
  valve.setRelayMode(false);
  // The relay excursion invalidates any stale prevError/integral state;
  // resume normal control cleanly rather than risking a derivative kick.
  pid.reset();
}

// Advances a running schedule and adopts its setpoint. When the run ends
// the device simply carries on holding the end value as an ordinary
// constant setpoint (persisted, so it also survives a reset).
void runScheduleTick(unsigned long now) {
  currentSetpoint = schedule.update(now);
  if (!schedule.isRunning()) {
    setpointMode = MODE_CONSTANT;
    saveSetpointIfChanged(currentSetpoint);
  }
  sendScheduleStatus();
}

// Ends a running schedule early and falls back to holding the current
// setpoint in constant mode. No-op when no schedule is running.
void stopSchedule() {
  if (setpointMode != MODE_SCHEDULE) {
    return;
  }
  schedule.stop();
  setpointMode = MODE_CONSTANT;
  saveSetpointIfChanged(currentSetpoint);
  sendScheduleStatus();
}

void sendScheduleStatus() {
  const char *state = schedule.isRunning() ? "run"
                      : (schedule.isDone() ? "done" : "idle");
  proto.sendScheduleStatus(state, schedule.currentSegment(), schedule.count(),
                            schedule.remainingInSegmentS(), schedule.currentPass(),
                            schedule.passes(), schedule.elapsedS());
}

void sendConfigEcho() {
  float kp, ki, kd;
  pid.getGains(kp, ki, kd);
  float calOffset, calSlope;
  sensor.getCalibration(calOffset, calSlope);
  proto.sendConfig(kp, ki, kd, calOffset, calSlope,
                    Config::VALVE_MIN_ON_MS, Config::VALVE_MIN_OFF_MS,
                    Config::PWM_WINDOW_MS, Config::SCHEDULE_MAX_SEGMENTS);
}

void loadConfigFromEEPROM() {
  uint8_t magic = EEPROM.read(Config::EEPROM_ADDR_MAGIC);
  if (magic != Config::EEPROM_MAGIC_VALUE) {
    // First boot / blank EEPROM: seed with defaults and mark valid.
    EEPROM.put(Config::EEPROM_ADDR_KP, Config::DEFAULT_KP);
    EEPROM.put(Config::EEPROM_ADDR_KI, Config::DEFAULT_KI);
    EEPROM.put(Config::EEPROM_ADDR_KD, Config::DEFAULT_KD);
    EEPROM.put(Config::EEPROM_ADDR_CAL_OFFSET, Config::DEFAULT_CAL_OFFSET_MV);
    EEPROM.put(Config::EEPROM_ADDR_CAL_SLOPE, Config::DEFAULT_CAL_SLOPE_MV_PER_RH);
    EEPROM.put(Config::EEPROM_ADDR_SETPOINT, currentSetpoint);
    EEPROM.write(Config::EEPROM_ADDR_MAGIC, Config::EEPROM_MAGIC_VALUE);
  }

  float kp, ki, kd, calOffset, calSlope, setpoint;
  EEPROM.get(Config::EEPROM_ADDR_KP, kp);
  EEPROM.get(Config::EEPROM_ADDR_KI, ki);
  EEPROM.get(Config::EEPROM_ADDR_KD, kd);
  EEPROM.get(Config::EEPROM_ADDR_CAL_OFFSET, calOffset);
  EEPROM.get(Config::EEPROM_ADDR_CAL_SLOPE, calSlope);
  EEPROM.get(Config::EEPROM_ADDR_SETPOINT, setpoint);

  pid.setGains(kp, ki, kd);
  sensor.setCalibration(calOffset, calSlope);
  currentSetpoint = setpoint;

  lastSavedKp = kp;
  lastSavedKi = ki;
  lastSavedKd = kd;
  lastSavedCalOffset = calOffset;
  lastSavedCalSlope = calSlope;
  lastSavedSetpoint = setpoint;
}

void saveGainsIfChanged(float kp, float ki, float kd) {
  if (kp != lastSavedKp || ki != lastSavedKi || kd != lastSavedKd) {
    EEPROM.put(Config::EEPROM_ADDR_KP, kp);
    EEPROM.put(Config::EEPROM_ADDR_KI, ki);
    EEPROM.put(Config::EEPROM_ADDR_KD, kd);
    lastSavedKp = kp;
    lastSavedKi = ki;
    lastSavedKd = kd;
  }
}

void saveCalibrationIfChanged(float offset, float slope) {
  if (offset != lastSavedCalOffset || slope != lastSavedCalSlope) {
    EEPROM.put(Config::EEPROM_ADDR_CAL_OFFSET, offset);
    EEPROM.put(Config::EEPROM_ADDR_CAL_SLOPE, slope);
    lastSavedCalOffset = offset;
    lastSavedCalSlope = slope;
  }
}

void saveSetpointIfChanged(float setpoint) {
  if (setpoint != lastSavedSetpoint) {
    EEPROM.put(Config::EEPROM_ADDR_SETPOINT, setpoint);
    lastSavedSetpoint = setpoint;
  }
}
