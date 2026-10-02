# Humidistat Firmware + Web Control Panel — Build Spec

Use the **`/arduino-development`** skill for all Arduino sketch work.

## Project summary

Build a closed-loop humidity control system. A single humidity sensor reads RH inside a mixing chamber. A single 3-port 2-position solenoid valve selects which of two air sources (100% RH "wet" line or 0% RH "dry" line) feeds the chamber. A PID controller decides, each control cycle, what fraction of time the valve should sit in the "wet" position vs the "dry" position (time-proportioning control), because the valve itself is on/off only — it cannot modulate flow continuously.

The Arduino talks to a browser-based control panel over **USB Serial** using the **Web Serial API** (no WiFi hardware).

## Hardware reference (compressed from datasheets — do not re-derive, use as-is)

**Humidity sensor: Honeywell HIH-4021-003**
- Analog voltage output, ratiometric to supply voltage, covered + filtered, condensation-resistant.
- Supply: 4–5.8 VDC (design for 5 V). Typical current draw ~200 µA.
- Generic/typical conversion (fallback only): `RH_sensor(%) = (Vout/Vsupply - 0.16) / 0.0062`
- **This specific unit ships with an individual calibration slip** (zero-offset voltage + slope in mV/%RH) that differs from the generic curve above. These two values MUST be user-configurable constants (compile-time `#define`s or better, stored in EEPROM and editable from the webapp settings panel) — do not hardcode the datasheet's example numbers.
- Optional temperature compensation (only if a temp sensor is added later): `True_RH = RH_sensor / (1.0546 - 0.00216 * T_celsius)`. Design the sensor-reading module so a temperature input can be plugged in later without restructuring, but do not require a temp sensor now.
- Response time ~5 s (1/e settling) — do not sample/control faster than this can physically respond; a control loop period of 1–2 s with a longer PWM window (see below) is appropriate.
- Datasheet's reference circuit uses an 80 kΩ load resistor on the output before the ADC input; include this in the wiring notes/comments even though it's a hardware, not firmware, concern.
- Sensor is light-sensitive — note this in comments as an install consideration, not a firmware concern.

**Valve: SMC VK332Y-6G-M5**
- 3-port, 2-position, single solenoid, direct-operated poppet, rubber seal. **On/off only — no proportional/analog positioning.**
- 12 VDC coil ("Y" = low-wattage variant, 2 W). Response time ~15 ms (fast; the chamber's thermal/humidity time constant will dominate, not valve speed).
- Used here as a selector: common port (A) feeds the chamber; the valve's two states connect the chamber alternately to the wet air source and the dry air source. There is only ever one valve/one coil to drive — no separate wet and dry valves.
- Needs a MOSFET (or opto-isolated relay) driver + flyback diode across the coil — inductive load. Note this in wiring comments.
- **Duty-cycle caution:** this is the "Y" (low-wattage) variant, not the "E" (continuous-duty) variant. Time-proportioning control will cycle this valve frequently. Enforce a minimum on-time and minimum off-time (e.g. 250–500 ms floor) in firmware regardless of what the raw duty-cycle math produces, to protect the coil/mechanism from excessive switching frequency. Make this floor a configurable constant.

## Control architecture (must be modular — this is a hard requirement)

Split into clearly separate files/modules. The person building this plans to swap the on/off solenoid for a stepper-motor-actuated proportional valve later, and to eventually add an I2C LCD + physical buttons for standalone (no-webapp) setpoint control. The code must be structured so those are additive changes, not rewrites.

1. **`PIDController.h/.cpp`** — Pure PID math. No knowledge of valves, sensors, or serial. Standard form with configurable Kp/Ki/Kd, integral anti-windup clamping, configurable output range, and a `compute(setpoint, measurement, dt)` style interface. Getters/setters for gains so they can be changed live at runtime.

2. **`Actuator.h`** — An abstract actuator interface (e.g. a base class or a small struct-of-function-pointers, whichever fits Arduino C++ better) exposing something like:
   - `setOutput(float signedOrDutyValue)` — takes the control signal and drives the physical device
   - `update()` — called every loop iteration for time-based devices (e.g. to manage the PWM window state machine)
   - This is the seam where a future stepper-driven proportional valve gets swapped in without touching the PID or main sketch logic.

3. **`SolenoidActuator.h/.cpp`** — Implements `Actuator` for the VK332Y. Takes the PID output (mapped to a wet/dry duty cycle, e.g. -100 to +100 or 0–100%) and implements **time-proportioning control**: within a fixed window (e.g. 4–10 s, make it a constant), computes how long the valve should sit in the "wet" position vs "dry" position and drives the output pin accordingly, respecting the minimum on/off time floor described above.

4. **`HumiditySensor.h/.cpp`** — Reads the ADC, applies the per-unit calibration (offset + slope, loaded from EEPROM/config), returns %RH. Leaves a clear extension point for temperature compensation later.

5. **`SerialProtocol.h/.cpp`** — Owns all communication with the webapp. Define a simple line-based JSON protocol (one JSON object per line, newline-terminated) rather than inventing a binary format — it's easy to debug and matches what Web Serial + JS can parse trivially. Suggested message types (finalize naming during implementation, but keep it JSON-lines):
   - Device → browser, periodic: `{"t": <millis>, "rh": <float>, "setpoint": <float>, "output": <float>}`
   - Browser → device: `{"cmd": "setGains", "kp":, "ki":, "kd":}`
   - Browser → device: `{"cmd": "setSetpoint", "value": <float>}` (constant setpoint mode)
   - Browser → device: `{"cmd": "setSetpointStream", "value": <float>}` (used continuously when the browser is driving a function h(t) — see webapp section; device just treats it as a moving setpoint)
   - Browser → device: `{"cmd": "getConfig"}` / device reply with current gains, calibration constants, min on/off time, PWM window size
   - Browser → device: `{"cmd": "setCalibration", "offset":, "slope":}`
   - Include a `{"cmd": "ping"}` / heartbeat concept: if the device stops receiving any message for a defined timeout (e.g. 10 s) while in "browser-driven setpoint" mode, it should treat this as a safety fault and fail toward the dry/closed position rather than holding a stale target indefinitely.

6. **`Config.h`** — All pin assignments, EEPROM addresses, PWM window duration, min on/off time, default PID gains, default calibration constants, control loop interval, serial baud rate, as named constants at the top.

7. **`humidistat.ino`** — Thin `setup()`/`loop()` that wires the above modules together: read sensor → PID.compute() → actuator.setOutput() → actuator.update() → serial telemetry out / commands in. Keep this file small; it should read like an orchestration layer, not contain logic.

**EEPROM persistence:** PID gains, sensor calibration (offset/slope), and the last-used constant setpoint should survive power cycles. Load on boot, save on change (don't hammer EEPROM every loop — only write when a value actually changes).

**Safety behavior to implement:**
- Sensor read out of physically plausible range (e.g. <0% or >100%, or ADC pinned at rail) → flag a fault, hold valve in a defined safe state (dry/closed), report fault status in telemetry.
- Serial command timeout while in browser-driven mode → fail safe as described above.
- Enforce min on/off time on the valve regardless of PID output.

## Web control panel (single HTML file, vanilla JS + a small charting lib is fine, e.g. Chart.js via CDN)

Connects via the **Web Serial API** (`navigator.serial`) — include a clear "Connect" button flow since Web Serial requires a user gesture to request the port; handle disconnect/reconnect gracefully.

Required features, all in a clean, modern, single-page GUI:
1. **Connect/disconnect** to the serial port, with connection status indicator.
2. **PID gain controls** — numeric inputs or sliders for Kp, Ki, Kd, with an "Apply" action that sends `setGains` and reflects the device's confirmed values back (don't just assume the send succeeded).
3. **Current status readout** — live current RH, current setpoint, current valve duty/output, fault status.
4. **Constant setpoint mode** — a simple numeric input + "Set" button for holding a fixed target RH.
5. **Function-driven setpoint mode ("h(t)")** — a text input where the user types a Desmos-style expression in terms of `t` (seconds since function start), e.g. `20 + 0.5*t`, `50 + 20*sin(t/30)`, `floor(t/60)*10 % 100`. Parse and evaluate this **in the browser** using a small math expression library (e.g. math.js via CDN) — do not attempt to parse arbitrary math expressions on the Arduino. Evaluate it continuously (e.g. every control-loop tick) and stream the resulting value to the device via `setSetpointStream`. Provide a few one-click presets (linear ramp, sine wave, step/floor function) that just populate the expression field with a working example.
6. **Live graph** — real-time plot of setpoint vs actual RH over time on the same axes, auto-scrolling/rolling window, using the periodic telemetry messages. 
7. **Export** — button to export the logged time-series (timestamp, setpoint, actual RH, output) as a downloadable CSV.
8. Keep layout/styling clean and legible (this doesn't need to be fancy, but should look like a real instrument panel, not a bare form) — group controls into clear panels (Connection / Tuning / Setpoint / Graph).

## Deliverables

- Arduino sketch + all module files listed above, built using the `/arduino-development` skill.
- One `humidistat.html` control panel implementing everything above.
- A short `README.md` covering: pin wiring notes (including the sensor's 80 kΩ load resistor and the valve driver's flyback diode requirement), how to enter the sensor's per-unit calibration values, the serial protocol spec, and how to open the web panel and connect.

## Explicitly out of scope for this build (do not implement, but keep the modularity described above so these are easy to add later)

- Stepper-motor-driven proportional valve support (the `Actuator` interface should make this a drop-in later, but don't build it now).
- I2C LCD + physical button standalone control (leave the architecture open for it, but don't build it now).
- WiFi/wireless communication (USB Serial only for this build).
- Temperature sensor / active temperature compensation (leave the extension point, don't build it now).
