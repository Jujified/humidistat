// Config.h
//
// Central place for pin assignments, EEPROM layout, timing constants, and
// default tuning/calibration values. Nothing in here should contain logic —
// just named constants that the other modules read.
//
// -----------------------------------------------------------------------
// WIRING NOTES (hardware, not firmware, but recorded here for reference)
// -----------------------------------------------------------------------
// Humidity sensor (Honeywell HIH-4021-003):
//   - Vsupply (pin) -> 5V, GND (pin) -> GND, decouple with ~0.1uF at the
//     sensor supply pins.
//   - Vout -> through an 80 kOhm load resistor (per datasheet reference
//     circuit) -> HUMIDITY_SENSOR_PIN (A0). The load resistor forms part of
//     the sensor's recommended output buffering; it is not optional.
//   - The sensor is light-sensitive. Install it shielded from ambient/direct
//     light (e.g. inside an opaque duct or chamber wall fitting). This is an
//     installation concern, not something firmware can compensate for.
//
// Solenoid valve (SMC VK332Y-6G-M5, 12VDC coil, 2W "Y" low-wattage variant):
//   - This is an inductive load and MUST be driven through a MOSFET (or an
//     opto-isolated relay) — never straight off a digital pin.
//   - Suggested driver: logic-level N-channel MOSFET. Gate <- SOLENOID_PIN
//     through a series gate resistor (~220 ohm), gate pulled to GND through
//     a pulldown resistor (~10k) so the valve is OFF (de-energized) if the
//     Arduino pin is floating during boot/reset.
//   - Coil: one terminal -> +12V, other terminal -> MOSFET drain. MOSFET
//     source -> 12V supply GND, common with Arduino GND.
//   - Flyback diode (e.g. 1N4004/1N4148) REQUIRED across the coil terminals
//     (cathode to +12V side, anode to drain side) to clamp inductive
//     kickback when the coil switches off.
//   - De-energized (pin LOW) is treated as the fail-safe "dry" position:
//     losing MCU power or a firmware crash leaves the coil unpowered, which
//     matches the fault-safe direction firmware also drives toward.
// -----------------------------------------------------------------------

#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

namespace Config {

// ---- Pin assignments ----
constexpr uint8_t HUMIDITY_SENSOR_PIN = A0;
constexpr uint8_t SOLENOID_PIN = 7;

// Digital level that energizes the solenoid coil (drives valve to the "wet"
// position). LOW = de-energized = "dry" = fail-safe state.
constexpr uint8_t VALVE_WET_LEVEL = HIGH;
constexpr uint8_t VALVE_DRY_LEVEL = LOW;

// ---- ADC / sensor supply ----
constexpr float ADC_MAX_COUNT = 1023.0f;   // 10-bit ADC
constexpr float SENSOR_VSUPPLY = 5.0f;     // volts, ratiometric reference
// ADC raw-count rail thresholds used to detect a pinned/disconnected sensor.
constexpr int ADC_RAIL_LOW_COUNT = 2;
constexpr int ADC_RAIL_HIGH_COUNT = 1021;
// Plausibility window for computed %RH before it's treated as a sensor fault.
constexpr float RH_PLAUSIBLE_MIN = -5.0f;
constexpr float RH_PLAUSIBLE_MAX = 105.0f;

// ---- Generic (fallback) calibration curve, HIH-4021 datasheet typical ----
// RH_sensor(%) = (Vout/Vsupply - 0.16) / 0.0062
// This is ONLY used until the unit's individual calibration slip values are
// programmed in (see setCalibration / EEPROM below). Do not treat these as
// the real calibration for a specific sensor.
constexpr float GENERIC_CURVE_OFFSET_RATIO = 0.16f;
constexpr float GENERIC_CURVE_SLOPE_RATIO = 0.0062f;

// Default per-unit calibration (offset in mV, slope in mV/%RH). These are
// sentinel/placeholder values — 0 slope signals "not yet calibrated," which
// makes HumiditySensor fall back to the generic curve above. Replace via the
// webapp settings panel (setCalibration command) using the values printed on
// the sensor's individual calibration slip; the value is then persisted to
// EEPROM and survives power cycles.
constexpr float DEFAULT_CAL_OFFSET_MV = 0.0f;
constexpr float DEFAULT_CAL_SLOPE_MV_PER_RH = 0.0f;

// ---- Time-proportioning valve control ----
// PWM-style window over which the valve spends some fraction of time "wet"
// and the rest "dry". Longer than the valve's own response time (~15ms) and
// on the order of the sensor's thermal/humidity time constant (~5s).
constexpr unsigned long PWM_WINDOW_MS = 6000UL;
// Minimum contiguous on-time / off-time floor to protect the "Y" (low
// wattage, non-continuous-duty) coil from excessive switching frequency.
constexpr unsigned long VALVE_MIN_ON_MS = 300UL;
constexpr unsigned long VALVE_MIN_OFF_MS = 300UL;

// ---- Control loop timing ----
// Sensor's 1/e settling time is ~5s; don't sample/control faster than that.
constexpr unsigned long CONTROL_LOOP_INTERVAL_MS = 1500UL;

// ---- PID defaults & output range ----
// PID output is a 0-100 "percent wet" duty value fed directly to the
// time-proportioning actuator (0 = fully dry, 100 = fully wet).
constexpr float PID_OUTPUT_MIN = 0.0f;
constexpr float PID_OUTPUT_MAX = 100.0f;
constexpr float DEFAULT_KP = 4.0f;
constexpr float DEFAULT_KI = 0.15f;
constexpr float DEFAULT_KD = 0.0f;

// ---- Serial protocol ----
constexpr unsigned long SERIAL_BAUD = 115200UL;
// If no message at all is received for this long while in browser-driven
// (setpoint-stream) mode, treat it as a comm fault and fail toward dry.
constexpr unsigned long SERIAL_TIMEOUT_MS = 10000UL;
constexpr size_t SERIAL_LINE_BUF_LEN = 160;

// ---- EEPROM layout ----
// A magic byte guards against reading garbage on a fresh/blank EEPROM.
constexpr int EEPROM_ADDR_MAGIC = 0;
constexpr uint8_t EEPROM_MAGIC_VALUE = 0xA5;
constexpr int EEPROM_ADDR_KP = 1;                          // float, 4 bytes
constexpr int EEPROM_ADDR_KI = EEPROM_ADDR_KP + 4;          // float, 4 bytes
constexpr int EEPROM_ADDR_KD = EEPROM_ADDR_KI + 4;          // float, 4 bytes
constexpr int EEPROM_ADDR_CAL_OFFSET = EEPROM_ADDR_KD + 4;  // float, 4 bytes
constexpr int EEPROM_ADDR_CAL_SLOPE = EEPROM_ADDR_CAL_OFFSET + 4; // float, 4B
constexpr int EEPROM_ADDR_SETPOINT = EEPROM_ADDR_CAL_SLOPE + 4;   // float,4B

// ---- Relay-feedback autotune (Astrom-Hagglund) ----
// Relay output is expressed on the same 0-100 duty scale as the PID output,
// swinging symmetrically around the 50 midpoint: "wet" = 50+relayOutput,
// "dry" = 50-relayOutput. relayOutput is therefore the relay's half-
// amplitude "d" in the Ku = 4*d/(pi*a) formula. A half-amplitude of 50
// (the default) swings the valve fully between 0 and 100 - the physically
// natural choice for a valve that is on/off only anyway.
constexpr float AUTOTUNE_DEFAULT_HYSTERESIS = 1.5f;     // %RH
constexpr float AUTOTUNE_DEFAULT_RELAY_OUTPUT = 50.0f;  // half-amplitude, duty units
constexpr float AUTOTUNE_MIN_RELAY_OUTPUT = 5.0f;
constexpr float AUTOTUNE_MAX_RELAY_OUTPUT = 50.0f;
constexpr uint8_t AUTOTUNE_DEFAULT_CYCLES_TO_AVERAGE = 4;
constexpr uint8_t AUTOTUNE_DEFAULT_MAX_CYCLES = 12;
// Hard compile-time cap on stored per-cycle samples (bounds Autotune's
// static arrays); AUTOTUNE_DEFAULT_MAX_CYCLES must not exceed this.
constexpr uint8_t AUTOTUNE_MAX_CYCLES = 16;
// Consecutive-cycle amplitude spread, as a fraction of mean amplitude,
// under which oscillation is considered stable enough to conclude.
constexpr float AUTOTUNE_CONVERGENCE_TOLERANCE = 0.15f;

// ---- Setpoint schedule ----
// Hard compile-time cap on stored intervals (bounds Schedule's static
// array - 9 bytes of RAM each). Reported to the panel in the config echo.
constexpr uint8_t SCHEDULE_MAX_SEGMENTS = 64;
// Longest single interval, in seconds (1000 hours). Keeps the total across
// SCHEDULE_MAX_SEGMENTS intervals well inside a uint32_t.
constexpr uint32_t SCHEDULE_MAX_SEGMENT_S = 3600000UL;

} // namespace Config

#endif // CONFIG_H
