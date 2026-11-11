# Humidistat — Mega build (HIH-4021, no screen)

This is the original build. The Nano build with the AHT20 sensor, screen
and knob is described in the [top-level README](../README.md). Paths below
are relative to the repository root.

Closed-loop humidity controller: a Honeywell HIH-4021-003 RH sensor feeds a
PID loop that time-proportions an SMC VK332Y-6G-M5 on/off solenoid valve
between a "wet" (100% RH) and "dry" (0% RH) air source. Controlled from a
browser-based panel (`humidistat_mega.html`) over USB Serial via the Web Serial
API. Target board: **ATmega2560 (Arduino Mega 2560)**.

## Quick start

### 1. Flash the Arduino

You only need to do this once, and again whenever the firmware in the
`humidistat_mega/` folder changes (for example, after pulling an update).

**With the Arduino IDE (easiest):**

1. Install the [Arduino IDE](https://www.arduino.cc/en/software).
2. Open `humidistat_mega/humidistat_mega.ino` (File → Open).
3. Install the one library it needs: Tools → Manage Libraries…, search for
   **ArduinoJson**, click Install.
4. Plug the Mega in over USB.
5. Tools → Board → **Arduino Mega or Mega 2560**, then Tools → Port → the
   port that appeared when you plugged it in.
6. Click **Upload** (the → arrow). Wait for "Done uploading".

**Or from a terminal** (with [arduino-cli](https://arduino.github.io/arduino-cli/)
installed), run these from this folder:

```
arduino-cli core install arduino:avr
arduino-cli lib install "ArduinoJson"
arduino-cli board list
arduino-cli compile --upload -p <port from the list> --fqbn arduino:avr:mega humidistat_mega
```

The first two lines are one-time setup; `board list` shows which port the
Mega is on (something like `/dev/cu.usbmodem1101` on a Mac or `COM3` on
Windows).

If the upload fails because the port is busy, the control panel is still
connected — click **Disconnect** in the panel (or close its tab) and try
again. Re-flashing keeps your saved PID gains, sensor calibration and
setpoint.

### 2. Use the control panel

1. Open `humidistat_mega.html` in **Chrome or Edge** (double-click it). Firefox
   and Safari can't talk to USB serial devices.
2. Click **Connect** and pick the Arduino's port. The badge turns green and
   live readings appear within a few seconds.
3. First time only: enter the two numbers from the sensor's calibration slip
   under **Sensor Calibration** and click **Apply**.
4. Set the humidity one of three ways:
   - **Setpoint → Constant** — type a %RH and click **Set**.
   - **Schedule** — a list of timed intervals, e.g. 20 min at 50 %RH, then
     1 h 30 min at 25 %RH. Fill in a row per interval (hours / min / sec and
     %RH), click **+ Add interval** for more, then **Start schedule**. The
     graph beside the table shows the whole plan and where the run is now.
   - **Setpoint → Function h(t)** — a formula of time, for anything the
     schedule table can't express.
5. **Export CSV** under the live graph saves everything recorded so far.

That's all you need for day-to-day use. The rest of this file is reference.

## Firmware layout

```
humidistat_mega/
├── humidistat_mega.ino      # setup()/loop() orchestration only
├── Config.h              # pins, EEPROM addresses, timing, defaults
├── PIDController.h/.cpp   # pure PID math
├── Actuator.h             # abstract actuator interface
├── SolenoidActuator.h/.cpp # time-proportioning valve control
├── HumiditySensor.h/.cpp   # ADC read + calibration + fault detection
├── SerialProtocol.h/.cpp   # JSON-lines protocol over Serial
├── Autotune.h/.cpp         # relay-feedback PID autotune state machine
└── Schedule.h/.cpp         # timed setpoint schedule (runs on the device)
```

Dependency: [ArduinoJson](https://arduinojson.org/) (v7). Install with
`arduino-cli lib install "ArduinoJson"`.

Build (no upload — verify only):

```
arduino-cli compile --fqbn arduino:avr:mega humidistat_mega
```

Upload once a board is connected:

```
arduino-cli upload -p <port> --fqbn arduino:avr:mega humidistat_mega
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
{"type":"config","kp":4.0,"ki":0.15,"kd":0.0,"calOffset":12.5,"calSlope":31.2,"minOnMs":300,"minOffMs":300,"windowMs":6000,"schedMax":64}
```
- `schedMax` — how many schedule intervals the device can store. The panel
  also uses its presence to tell that the firmware supports schedules.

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

**Schedule status** (sent every control-loop tick while a schedule is
running, just before that tick's `telemetry`; once more when the run ends;
and in reply to `schedGet`):
```json
{"type":"sched","state":"run","seg":1,"n":4,"rem":845,"pass":0,"passes":3,"el":1555}
```
- `state` — `"run"`, `"done"` (the last run finished on its own) or
  `"idle"` (nothing running: never started, stopped, or the board restarted)
- `seg` / `n` — current interval (0-based) and how many are stored
- `rem` — seconds left in the current interval
- `pass` / `passes` — current pass (0-based) and total passes (0 = forever)
- `el` — seconds since the run started, across all passes

**Schedule acknowledgement** (reply to `schedClear`, `schedAdd`,
`schedStart` and `schedStop`):
```json
{"type":"schedAck","cmd":"add","ok":true,"i":2,"n":3}
```
```json
{"type":"schedAck","cmd":"start","ok":false,"i":0,"n":2,"reason":"interval count mismatch"}
```
- `cmd` — which command this answers: `clear`, `add`, `start` or `stop`
- `i` — the interval index a `schedAdd` was for (0 otherwise)
- `n` — how many intervals are now stored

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
| `{"cmd":"schedClear"}` | — | Stops any running schedule and removes all stored intervals; replies with `schedAck` |
| `{"cmd":"schedAdd","i":,"dur":,"rh":,"ramp":}` | int index, int seconds, float %RH, bool | Stores interval `i` (`i` = number stored so far appends; a lower `i` overwrites, so re-sending a line is harmless); refused while a schedule is running; replies with `schedAck` |
| `{"cmd":"schedStart","n":,"passes":,"endRh":,"at":,"from":}` | int count, int passes (0 = forever), optional floats/ints | Starts the stored schedule (see below); replies with `schedAck` |
| `{"cmd":"schedStop"}` | — | Stops a running schedule and holds the setpoint it had reached; replies with `schedAck` |
| `{"cmd":"schedGet"}` | — | Requests a `sched` status reply |

`schedStart` fields: `n` must equal the number of intervals stored, as a
check that the whole upload arrived. `passes` is how many times to run
through the list (default 1). `endRh`, if present, is the setpoint to go to
when the run ends; without it the last interval's %RH is held. `at` starts
the run that many seconds in (used to resume after a board restart). `from`
is the %RH a ramping *first* interval starts from (default: the current
setpoint).

`setSetpoint`, `setSetpointStream` and `startAutotune` all end a running
schedule — an explicit command wins.

**Safety timeout:** while in browser-driven (`setSetpointStream`) mode, or
during an autotune run, if the device receives no message at all for
**10 seconds**, it treats this as a comm fault: it forces the valve to the
dry/safe position (and, if autotuning, aborts the run) rather than holding
a stale setpoint or continuing to oscillate indefinitely. Constant-setpoint
mode and a running schedule have no such timeout, since they're meant to
keep going standalone.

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

## Schedules (timed humidity intervals)

The **Schedule** panel runs a list of intervals, each a duration and a
target %RH — "20 min at 50 %RH, then 1 h 30 min at 25 %RH" — without writing
an `h(t)` formula.

- **Rows.** One row per interval: hours, minutes, seconds, and %RH. Blank
  time boxes count as zero, and you can put the whole duration in one box
  (90 in the minutes box is the same as 1 h 30 min). **+ Add interval**
  appends a row; **×** removes one. An interval can be 1 s to 1000 h long,
  and the device holds up to 64 of them.
- **Ramp.** Unticked, the setpoint jumps straight to the row's %RH at the
  start of the interval. Ticked, it glides in a straight line from the
  previous row's %RH to this one's over the interval. (A ramp in the first
  row starts from whatever the setpoint was when you pressed Start.)
- **When the last interval ends.** Hold the last humidity; run the whole
  list a set number of times and then hold; repeat forever; or go to a
  setpoint of your choice.
- **Graph.** The plan for one pass is drawn as you type. During a run a
  dashed "now" line moves across it, the measured RH is drawn on top, and
  the status line shows the current interval and the time left.
- **Saved schedules.** Give the schedule a name and click **Save** to keep
  it in this browser; **Load** / **Delete** work on the one picked in the
  list. **Export to file** / **Import from file** move a schedule between
  computers as a small `.json` file.

While a schedule runs, the Constant, Function and Autotune controls are
disabled — click **Stop** first. Stop holds the setpoint the schedule had
reached.

**The schedule runs on the Arduino, not in the browser.** Start uploads the
intervals and the device steps through them on its own clock, so the run
carries on if the tab is closed, the computer sleeps, or the USB cable is
unplugged — **as long as the Arduino stays powered**. If the Mega gets its
power only from the computer's USB port, a sleeping or unplugged computer
can cut that power and end the run; for long runs, power the Mega from its
barrel jack (the valve's 12 V supply is within the Mega's 7–12 V
recommended input). Two more things to know:

- A schedule lives in the Arduino's memory only, so a **restart or power
  loss ends the run**; the device goes back to holding its last saved
  constant setpoint. An Arduino Mega normally restarts whenever a program
  opens its USB serial port — which includes clicking **Connect**.
- The panel covers for that. It remembers (in this browser) the schedule it
  started and when. If you connect and that schedule should still be
  running but isn't, it offers **Resume**, which re-uploads it and restarts
  it at the point it should have reached by now, so the timeline stays on
  the original clock. The few seconds of the restart are spent at the saved
  constant setpoint. From a different computer or browser, Resume isn't
  available; you'd start the schedule again from the top.

To leave a long run completely undisturbed, leave the tab connected, or
don't reconnect until it's due to finish. When a run finishes (or is
stopped) the setpoint it ends on is saved, so it survives a later restart.

## Opening the web panel

`humidistat_mega.html` is a single self-contained file (Chart.js + math.js
loaded from CDN for the graph and h(t) expression evaluation). Web Serial
is only supported in Chromium-based browsers (Chrome, Edge) — not Firefox
or Safari.

1. Open `humidistat_mega.html` directly in Chrome or Edge (double-click, or
   `open humidistat_mega.html` on macOS). A local `file://` URL works fine for
   Web Serial.
2. Click **Connect** and select the Arduino's serial port from the browser
   prompt (Web Serial requires this user gesture — it can't be automated).
3. Use the **Tuning** panel to adjust PID gains, **Setpoint** panel for a
   constant target or an `h(t)` expression in seconds (e.g.
   `50 + 20*sin(t/30)`; presets are provided for a ramp, sine, and
   step/floor function), the **Schedule** panel for timed intervals (see
   above), and **Export CSV** on the graph panel to download the logged
   time-series.

## Out of scope for this build (architecture left open for later)

- Stepper-motor-driven proportional valve — swap in a new `Actuator`
  implementation alongside `SolenoidActuator`; `PIDController` and
  `humidistat_mega.ino` don't need to change.
- I2C LCD + physical buttons for standalone setpoint control.
- WiFi/wireless communication (USB Serial only).
- Active temperature compensation — `HumiditySensor::setTemperatureC()` is
  the extension point; a temp sensor can be added without restructuring.
