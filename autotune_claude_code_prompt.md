# Add relay-feedback PID autotune mode

## Context

The humidistat is a split-range humidity controller. Currently the actuator
is an on/off three-way solenoid valve (`SolenoidActuator`, implementing the
`Actuator` interface) driven via time-proportioning PWM from a signed PID
output (`PIDController`). Communication with the browser control panel
(`humidistat.html`) goes over `SerialProtocol`'s line-based JSON protocol.

Goal: add a **relay feedback autotune mode** (Åström–Hägglund method) that
uses the actuator's existing on/off behavior directly — no new actuator
capability needed — to automatically compute Kp/Ki/Kd instead of manual
tuning.

## How relay feedback autotuning works (for reference while implementing)

1. Suspend normal PID control. Instead, drive the actuator with a simple
   hysteresis relay: if `measurement < setpoint - hysteresis`, output full
   "wet"; if `measurement > setpoint + hysteresis`, output full "dry".
   `hysteresis` should be a small band (e.g. 1-2 %RH) to avoid chattering
   from sensor noise.
2. This produces a sustained, repeating oscillation (limit cycle) in the
   process variable around the setpoint.
3. Detect peaks and troughs of the measured RH over several full cycles.
   Discard the first cycle (transient, not yet at steady oscillation).
   Average amplitude `a` (half the peak-to-trough swing) and period `Pu`
   over the remaining cycles (recommend averaging 3-5 stable cycles).
4. Compute ultimate gain: `Ku = 4*d / (pi * a)`, where `d` is the relay's
   output half-amplitude (i.e. half the difference between full-wet and
   full-dry output magnitude, in the same units the PID output uses).
5. Compute gains using the **Tyreus-Luyben** rule (preferred over classic
   Ziegler-Nichols for this lagging, physical process — less aggressive,
   more robust against overshoot):
   - `Kp = Ku / 3.2`
   - `Ti = 2.2 * Pu`  (integral time)
   - `Td = Pu / 6.3`  (derivative time)
   - `Ki = Kp / Ti`
   - `Kd = Kp * Td`
6. Report `Ku`, `Pu`, and the computed `Kp/Ki/Kd` back to the browser.
   **Do not auto-apply these gains** — the operator should review and
   explicitly apply them, the same way manual gain changes work today.

## Firmware changes

### New file: `Autotune.h` / `Autotune.cpp`

A self-contained state machine, analogous in spirit to `PIDController` —
owns no knowledge of serial or the specific actuator beyond calling
`Actuator::setOutput()` directly with full-wet/full-dry values.

Suggested interface:

```cpp
class Autotune {
public:
  // hysteresis in %RH, relayOutput is the output magnitude sent as
  // full-wet (+relayOutput) / full-dry (-relayOutput), matching the sign
  // convention PIDController already uses. maxCycles bounds runtime.
  void begin(float setpoint, float hysteresis, float relayOutput,
             uint8_t cyclesToAverage, uint8_t maxCycles);

  // Call every control-loop tick. Returns the relay output to send to the
  // actuator via setOutput(). Internally tracks min/max and zero-crossing
  // timestamps to detect peaks, troughs, and period.
  float step(float measurement, unsigned long nowMs);

  // True once cyclesToAverage stable cycles have been captured, or
  // maxCycles has been exceeded (failure — see below).
  bool isComplete() const;
  bool didSucceed() const;  // false if it hit maxCycles without converging

  // Valid only after isComplete() && didSucceed().
  void getResult(float &ku, float &pu, float &kp, float &ki, float &kd) const;

  void abort();  // operator-triggered or safety-triggered cancel
};
```

Peak/trough detection: track running min/max of `measurement` since the
last zero-crossing of `(measurement - setpoint)`; each crossing closes out
one half-cycle. A full cycle = two crossings. Record amplitude as
`(lastMax - lastMin) / 2` and period as time between two consecutive
crossings in the same direction.

### Safety behavior (must implement)

- Respect the existing minimum on/off time floor from `Config.h` even
  during autotune — the relay must not switch faster than the solenoid's
  duty-cycle rating allows. If the computed relay period would require
  faster switching, that's fine (the relay's own oscillation period should
  naturally be well above the floor for this process), but never bypass
  the floor.
- If RH goes outside a physically plausible range during autotune (reuse
  the existing fault-detection bounds from `HumiditySensor`), abort
  autotune immediately, fail actuator to the safe dry/closed state, and
  report a fault — same pattern as normal-mode sensor faults.
- Bound total autotune duration by `maxCycles`; if oscillation hasn't
  stabilized (amplitude across consecutive cycles not converging within
  some tolerance, e.g. ±15%) within that bound, report failure rather than
  returning bad gains.
- Serial comm timeout behavior (existing browser-driven-setpoint watchdog)
  should also abort an in-progress autotune and fail safe.
- On completion (success or failure), restore normal PID control using
  whatever gains were active before autotune started — never leave the
  system in relay mode.

### `humidistat.ino` changes

Add an `AUTOTUNE` mode alongside normal operation. When active, call
`autotune.step()` instead of `pid.compute()` each loop iteration, still
call `actuator->update()` as normal. On completion, transition back to
normal mode and send the result via `SerialProtocol`.

### `SerialProtocol.h/.cpp` changes

New commands (browser -> device), following the existing `CommandType` /
`Command` struct pattern:

- `CMD_START_AUTOTUNE` — fields: `value` reused for setpoint, plus new
  `hysteresis` and `relayOutput` fields on `Command` (add these).
- `CMD_ABORT_AUTOTUNE`

New device -> browser messages, following the existing JSON-lines style:

- Periodic during autotune (can piggyback on existing telemetry cadence):
  `{"t":<ms>,"mode":"autotune","cycle":<n>,"rh":<float>,"setpoint":<float>}`
- On success:
  `{"cmd":"autotuneResult","success":true,"ku":<float>,"pu":<float>,"kp":<float>,"ki":<float>,"kd":<float>}`
- On failure:
  `{"cmd":"autotuneResult","success":false,"reason":"<short string>"}`

### `Config.h` changes

Add named constants for default autotune hysteresis, default relay output
magnitude, `cyclesToAverage`, and `maxCycles`, matching the existing style
of named constants for PWM window / min on-off time / etc.

## Webapp changes (`humidistat.html`)

In the Tuning panel:

- Add an "Autotune" subsection with: setpoint input (defaults to current
  setpoint), a "Start Autotune" button, and a "Stop" button (sends
  `CMD_ABORT_AUTOTUNE`) that's only enabled while autotune is running.
- While running, show a status line (cycle count, current phase) driven by
  the periodic autotune telemetry messages, and keep plotting RH on the
  existing live graph so the operator can visually watch the oscillation
  develop — reuse the existing chart, don't build a second one.
- On `autotuneResult` with `success:true`, display the computed Kp/Ki/Kd
  (and Ku/Pu for the curious) in a results card with an explicit "Apply
  These Gains" button that populates the existing Kp/Ki/Kd inputs and
  triggers the existing `setGains` flow (`btnApplyGains`) — do not sends
  gains automatically.
- On `success:false`, show the failure reason and let the operator retry
  with adjusted hysteresis/relay output.
- Disable the manual Kp/Ki/Kd inputs and setpoint controls while autotune
  is in progress, to avoid sending conflicting commands mid-run.

## Deliverables

- `Autotune.h` / `Autotune.cpp`
- Updated `humidistat.ino`, `SerialProtocol.h/.cpp`, `Config.h`
- Updated `humidistat.html` with the autotune UI described above
- Update `README.md`'s serial protocol section to document the new
  messages, following its existing format
