// Config.h
//
// Pin assignments, EEPROM layout, timing constants and defaults for the
// Nano build of the humidistat. Nothing in here contains logic.
//
// Target: Arduino Nano / Elegoo Nano V3 (ATmega328P, 16 MHz, 5 V).
// In the Arduino IDE pick Board "Arduino Nano", Processor "ATmega328P"
// (or "ATmega328P (Old Bootloader)" if uploads fail to sync).
//
// -----------------------------------------------------------------------
// WIRING (full diagram: wiring.html next to humidistat.html)
// -----------------------------------------------------------------------
// Power - one 12 V supply runs everything:
//   12 V+ -> Nano VIN and MOSFET module VIN+;  12 V- -> Nano GND and VIN-.
//   The Nano's own regulator makes 5 V for the logic; this build draws
//   only ~50 mA from it, so it stays cool. USB can stay plugged in too.
//
// I2C (Nano: SDA = A4, SCL = A5), boards powered from the Nano's 5V pin
// only if they have their own 3.3 V regulator, otherwise from 3V3:
//   - AHT20+BMP280 combo board: AHT20 at 0x38, BMP280 at 0x77 (or 0x76).
//   - 0.96" SSD1306 128x64 OLED at 0x3C (or 0x3D).
//
// KY-040 rotary encoder: CLK -> D2, DT -> D3, SW -> D4, + -> 5V, GND.
// Back push button: D5 -> button -> GND (internal pull-up, no resistor).
//
// Valve (SMC VK332Y-6G-M5, 12 V coil) through a D4184 MOSFET trigger module:
//   - TRIG/PWM -> SOLENOID_PIN (D7), module signal GND -> Nano GND.
//   - VIN+/VIN- <- 12 V supply; OUT+/OUT- -> valve coil.
//   - Flyback diode (1N4007) across the coil, stripe (cathode) to OUT+,
//     unless the module already has one. REQUIRED for an inductive load.
//   - 10 kOhm from TRIG to GND if the module has no pull-down of its own,
//     so the valve stays dry while the Nano boots or is unplugged.
//   - Signal HIGH = MOSFET on = valve energized = "wet". LOW = dry = the
//     fail-safe state firmware drives toward on any fault.
// -----------------------------------------------------------------------

#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

#define FIRMWARE_NAME "nano"   // reported in the config echo as "fw"

namespace Config {

// ---- Pins ----
constexpr uint8_t SOLENOID_PIN = 7;
constexpr uint8_t ENCODER_PIN_A = 2;    // KY-040 "CLK" (interrupt pin)
constexpr uint8_t ENCODER_PIN_B = 3;    // KY-040 "DT"  (interrupt pin)
constexpr uint8_t ENCODER_PIN_SW = 4;   // KY-040 "SW": knob press = OK
constexpr uint8_t BACK_BUTTON_PIN = 5;  // Back button to GND

constexpr uint8_t VALVE_WET_LEVEL = HIGH;
constexpr uint8_t VALVE_DRY_LEVEL = LOW;

// ---- I2C ----
constexpr uint8_t AHT20_ADDR = 0x38;
constexpr uint8_t BMP280_ADDR_PRIMARY = 0x77;   // most AHT20+BMP280 boards
constexpr uint8_t BMP280_ADDR_SECONDARY = 0x76;
constexpr uint8_t OLED_ADDR_PRIMARY = 0x3C;
constexpr uint8_t OLED_ADDR_SECONDARY = 0x3D;
constexpr uint32_t I2C_CLOCK_HZ = 400000UL;
// A stuck SDA/SCL line (e.g. a loose plug) would otherwise hang the Wire
// library forever, freezing the valve wherever it was. With this timeout
// the transfer fails, the bus is reset, and it reads as a sensor fault.
constexpr uint32_t I2C_TIMEOUT_US = 5000UL;

// ---- Sensor ----
// The AHT20 is triggered one control tick ahead and read on the next. This
// many failed reads in a row (no reply, bad CRC, still busy) make it a
// sensor fault; until then the last good reading is used.
constexpr uint8_t AHT20_MAX_MISSED_READS = 3;
constexpr float RH_OFFSET_LIMIT = 20.0f;  // panel-set correction, +/- %RH
constexpr float RH_PLAUSIBLE_MIN = -5.0f;
constexpr float RH_PLAUSIBLE_MAX = 105.0f;

// ---- Time-proportioning valve control ----
constexpr unsigned long PWM_WINDOW_MS = 6000UL;
constexpr unsigned long VALVE_MIN_ON_MS = 300UL;
constexpr unsigned long VALVE_MIN_OFF_MS = 300UL;

// ---- Control loop ----
constexpr unsigned long CONTROL_LOOP_INTERVAL_MS = 1500UL;
constexpr float PID_OUTPUT_MIN = 0.0f;
constexpr float PID_OUTPUT_MAX = 100.0f;
constexpr float DEFAULT_KP = 4.0f;
constexpr float DEFAULT_KI = 0.15f;
constexpr float DEFAULT_KD = 0.0f;
constexpr float DEFAULT_SETPOINT = 50.0f;

// ---- Serial ----
constexpr unsigned long SERIAL_BAUD = 115200UL;
// While the panel drives the device (schedule, h(t) function, autotune),
// this long without any message from it is a comm fault: valve to dry.
constexpr unsigned long SERIAL_TIMEOUT_MS = 10000UL;
// Longest panel line is a schedule tick of ~90 characters.
constexpr uint8_t SERIAL_LINE_BUF_LEN = 112;
// The panel counts as connected (USB icon) while it has sent anything
// within this long.
constexpr unsigned long USB_ACTIVE_MS = 10000UL;

// ---- EEPROM layout (Nano build; independent of the Mega firmware) ----
constexpr int EEPROM_ADDR_MAGIC = 0;
constexpr uint8_t EEPROM_MAGIC_VALUE = 0xC7;
constexpr int EEPROM_ADDR_KP = 1;            // float
constexpr int EEPROM_ADDR_KI = 5;            // float
constexpr int EEPROM_ADDR_KD = 9;            // float
constexpr int EEPROM_ADDR_SETPOINT = 13;     // float
constexpr int EEPROM_ADDR_RH_OFFSET = 17;    // float
constexpr int EEPROM_ADDR_SCREEN_TIMEOUT = 21; // uint8, index into choices

// ---- Front panel ----
// Encoder state changes per click: 4 for most KY-040s, 2 for some. If one
// click moves the value two steps, set 4; if two clicks move it one, set 2.
constexpr uint8_t ENCODER_STEPS_PER_DETENT = 4;
// Set true if turning clockwise lowers the value.
constexpr bool ENCODER_REVERSE = false;
constexpr float KNOB_STEP_RH = 0.5f;       // per click
constexpr float KNOB_FAST_STEP_RH = 2.0f;  // per click when spun quickly
constexpr unsigned long ENCODER_FAST_MS = 50UL;
constexpr unsigned long BUTTON_DEBOUNCE_MS = 25UL;
constexpr unsigned long BUTTON_LONG_MS = 1000UL;   // hold Back: menu
constexpr unsigned long BUTTON_UNLOCK_MS = 3000UL; // hold Back: unlock
constexpr unsigned long UI_IDLE_RETURN_MS = 20000UL;
constexpr unsigned long UI_TOAST_MS = 1800UL;
constexpr unsigned long UI_REFRESH_MS = 500UL;
// Screen-saver choices in minutes (0 = never); default 5 min.
constexpr uint8_t SCREEN_TIMEOUT_CHOICE_COUNT = 5;
constexpr uint8_t DEFAULT_SCREEN_TIMEOUT_INDEX = 2;
inline uint8_t screenTimeoutMinutes(uint8_t index) {
  static const uint8_t choices[SCREEN_TIMEOUT_CHOICE_COUNT] PROGMEM = {0, 1, 5, 15, 60};
  return pgm_read_byte(&choices[index < SCREEN_TIMEOUT_CHOICE_COUNT ? index : 0]);
}

} // namespace Config

#endif // CONFIG_H
