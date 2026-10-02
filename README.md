# Humidistat

Closed-loop humidity controller: a Honeywell HIH-4021-003 RH sensor feeds a
PID loop that time-proportions an SMC VK332Y-6G-M5 on/off solenoid valve
between a "wet" (100% RH) and "dry" (0% RH) air source. Controlled from a
browser-based panel (`humidistat.html`) over USB Serial via the Web Serial
API. Target board: **ATmega2560 (Arduino Mega 2560)**.

## Firmware layout

```
humidistat/
├── humidistat.ino       # setup()/loop() orchestration only
├── Config.h              # pins, EEPROM addresses, timing, defaults
├── PIDController.h/.cpp   # pure PID math
├── Actuator.h             # abstract actuator interface
├── SolenoidActuator.h/.cpp # time-proportioning valve control
├── HumiditySensor.h/.cpp   # ADC read + calibration + fault detection
├── SerialProtocol.h/.cpp   # JSON-lines protocol over Serial
└── Autotune.h/.cpp         # relay-feedback PID autotune state machine
```

Dependency: [ArduinoJson](https://arduinojson.org/) (v7). Install with
`arduino-cli lib install "ArduinoJson"`.

Build (no upload — verify only):

```
arduino-cli compile --fqbn arduino:avr:mega humidistat
```

Upload once a board is connected:

```
arduino-cli upload -p <port> --fqbn arduino:avr:mega humidistat
```

## Wiring notes

**Humidity sensor (HIH-4021-003):**
- Supply pins → 5V / GND, with a ~0.1 µF decoupling capacitor at the sensor.
- `Vout` → through an **80 kΩ load resistor** (per the datasheet's reference
  circuit) → analog pin **A0**. This resistor is part of the sensor's
  recommended output buffering — it is required, not optional.
- The sensor is **light-sensitive**. Mount it shielded from ambient/direct
  light (e.g. inside an opaque duct fitting). This is an installation
  concern; firmware cannot compensate for it.

**Solenoid valve (VK332Y-6G-M5, 12 VDC coil, inductive load):**
- Drive it through a logic-level N-channel **MOSFET** (or an opto-isolated
  relay) — never directly off a digital pin.
- MCU digital pin **7** → gate resistor (~220 Ω) → MOSFET gate; gate also
  pulled to GND through ~10 kΩ so the valve stays de-energized if the pin
  floats during boot/reset.
- Coil: one terminal → +12 V, other terminal → MOSFET drain. MOSFET
  source → 12 V supply GND, common with Arduino GND.
- **Flyback diode required** across the coil terminals (e.g. 1N4004,
  cathode to the +12 V side, anode to the drain side) to clamp inductive
  kickback when the coil switches off.
- Pin **LOW** = de-energized = the valve's **"dry"** position. This is the
  fail-safe direction: losing MCU power, or firmware detecting a fault,
  both leave/drive the coil unpowered.

## Entering the sensor's per-unit calibration

Each HIH-4021-003 ships with an individual calibration slip giving a
zero-offset voltage and a slope, both specific to that unit (the generic
datasheet curve is only a fallback). To program them in:

1. Connect via the web panel (see below).
2. Open the **Sensor Calibration** panel.
3. Enter the slip's offset (in mV) and slope (in mV per %RH).
4. Click **Apply**. The device echoes back its confirmed values, and they
   are persisted to EEPROM — no need to re-enter after a power cycle.

Until calibrated (slope = 0), the firmware falls back to the generic
datasheet curve: `RH(%) = (Vout/Vsupply - 0.16) / 0.0062`.

## Serial protocol

Line-based JSON: one JSON object per line, newline-terminated, both
directions. Baud rate: **115200**.

### Device → browser

**Telemetry** (sent every control-loop tick, ~1.5 s):
```json
{"type":"telemetry","t":123456,"rh":47.3,"setpoint":50.0,"output":62,"fault":false}
```
- `t` — device `millis()` timestamp
- `rh` — current measured %RH
- `setpoint` — current active setpoint
- `output` — current valve duty, 0–100 (% of time spent "wet")
- `fault` — true if a sensor or comm-timeout fault is active (valve is
  forced to the dry/safe state whenever this is true)

**Config echo** (sent in reply to `getConfig`, and after any command that
changes gains/calibration, so the browser can confirm what was actually
applied rather than assuming the send succeeded):
```json
{"type":"config","kp":4.0,"ki":0.15,"kd":0.0,"calOffset":12.5,"calSlope":31.2,"minOnMs":300,"minOffMs":300,"windowMs":6000}
```

**Autotune status** (sent on the same cadence as telemetry, only while an
autotune run is in progress — normal `telemetry` messages pause during this
time):
```json
{"type":"autotune","t":123456,"mode":"autotune","cycle":2,"rh":47.3,"setpoint":50.0}
```
- `cycle` — count of full relay-oscillation cycles observed so far
  (includes the first, discarded-as-transient cycle)

**Autotune result** (sent once, when a run ends — success, failure, or
abort):
```json
{"type":"autotuneResult","cmd":"autotuneResult","success":true,"ku":1.42,"pu":38.5,"kp":0.44,"ki":0.025,"kd":2.64}
```
```json
{"type":"autotuneResult","cmd":"autotuneResult","success":false,"reason":"max cycles exceeded without stable oscillation"}
```
- `ku` — ultimate gain, `pu` — ultimate period **in seconds**
- `kp`/`ki`/`kd` — gains computed via the Tyreus-Luyben rule; the device
  does **not** apply these automatically. The operator reviews them and
  explicitly applies them via `setGains`, the same as any manual gain
  change.

### Browser → device

| Command | Fields | Effect |
|---|---|---|
| `{"cmd":"setGains","kp":,"ki":,"kd":}` | float gains | Applies PID gains live, persists to EEPROM if changed, replies with `config` |
| `{"cmd":"setSetpoint","value":}` | float | Switches to constant-setpoint mode, persists setpoint to EEPROM if changed |
| `{"cmd":"setSetpointStream","value":}` | float | Switches to browser-driven mode; must be sent continuously (e.g. every control tick) — not persisted |
| `{"cmd":"getConfig"}` | — | Requests a `config` reply |
| `{"cmd":"setCalibration","offset":,"slope":}` | float mV, float mV/%RH | Applies sensor calibration, persists to EEPROM if changed, replies with `config` |
| `{"cmd":"ping"}` | — | No-op; any received line (including this) counts as heartbeat/liveness |
| `{"cmd":"startAutotune","value":,"hysteresis":,"relayOutput":}` | float setpoint, float %RH, float duty half-amplitude | Starts a relay-feedback autotune run (see below) |
| `{"cmd":"abortAutotune"}` | — | Cancels an in-progress autotune run and restores normal PID control |

**Safety timeout:** while in browser-driven (`setSetpointStream`) mode, or
during an autotune run, if the device receives no message at all for
**10 seconds**, it treats this as a comm fault: it forces the valve to the
dry/safe position (and, if autotuning, aborts the run) rather than holding
a stale setpoint or continuing to oscillate indefinitely. Constant-setpoint
mode has no such timeout, since it's meant to keep holding a fixed target
standalone.

### Autotune (relay-feedback PID tuning)

Instead of tuning Kp/Ki/Kd by hand, the **Autotune** subsection of the
Tuning panel drives the valve as a simple hysteresis relay around a chosen
setpoint (full-wet / full-dry, i.e. a duty of 0 or 100 by default) and
measures the resulting oscillation to compute gains automatically —
Åström–Hägglund relay feedback with the Tyreus-Luyben tuning rule.

1. Set a **setpoint** (defaults to the current one), **hysteresis** (a
   small band in %RH — larger avoids sensor-noise chatter, smaller gives a
   cleaner oscillation), and **relay half-amplitude** (duty units around
   the 50 midpoint; the default of 50 swings the valve fully between 0 and
   100, which is the natural choice for a valve that's on/off only anyway).
2. Click **Start Autotune**. Manual gain and setpoint controls are disabled
   for the duration to avoid conflicting commands. The live graph keeps
   plotting RH so you can watch the oscillation develop; a status line
   shows the current cycle count.
3. The device discards the first oscillation cycle (transient) and waits
   for several consecutive cycles' amplitudes to stabilize (within ±15% of
   each other) before concluding — typically a handful of cycles, bounded
   by a maximum-cycles safety limit so a run that never stabilizes reports
   failure instead of hanging indefinitely.
4. On success, a results card shows `Ku`, `Pu` (the ultimate period, in
   seconds), and the computed `Kp`/`Ki`/`Kd`. Nothing is applied
   automatically — review the numbers and click **Apply These Gains**,
   which populates the Tuning panel and runs the normal `setGains` flow.
5. **Stop** aborts the run at any time and returns to normal PID control
   using whatever gains were active before the run started. The same
   applies automatically if the sensor reports an out-of-range reading or
   the serial connection times out mid-run — both fail the valve to the
   dry/safe position first.

The minimum on/off time floor is still respected during autotune (relay
transitions this process actually produces are far slower than the floor,
so it essentially never binds in practice, but firmware never bypasses it).

## Opening the web panel

`humidistat.html` is a single self-contained file (Chart.js + math.js
loaded from CDN for the graph and h(t) expression evaluation). Web Serial
is only supported in Chromium-based browsers (Chrome, Edge) — not Firefox
or Safari.

1. Open `humidistat.html` directly in Chrome or Edge (double-click, or
   `open humidistat.html` on macOS). A local `file://` URL works fine for
   Web Serial.
2. Click **Connect** and select the Arduino's serial port from the browser
   prompt (Web Serial requires this user gesture — it can't be automated).
3. Use the **Tuning** panel to adjust PID gains, **Setpoint** panel for a
   constant target or an `h(t)` expression in seconds (e.g.
   `50 + 20*sin(t/30)`; presets are provided for a ramp, sine, and
   step/floor function), and **Export CSV** on the graph panel to download
   the logged time-series.

## Out of scope for this build (architecture left open for later)

- Stepper-motor-driven proportional valve — swap in a new `Actuator`
  implementation alongside `SolenoidActuator`; `PIDController` and
  `humidistat.ino` don't need to change.
- I2C LCD + physical buttons for standalone setpoint control.
- WiFi/wireless communication (USB Serial only).
- Active temperature compensation — `HumiditySensor::setTemperatureC()` is
  the extension point; a temp sensor can be added without restructuring.
