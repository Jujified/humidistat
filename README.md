# Humidistat

Closed-loop humidity controller. An AHT20 humidity sensor feeds a PID loop
that switches an SMC VK332 solenoid valve between a "wet" (100 % RH) and a
"dry" (0 % RH) air source. The device has its own screen and knob, and a
browser panel (`humidistat.html`) controls it over USB.

There are two builds in this repository:

| Build | Board | Sensor | Folder | Panel |
|---|---|---|---|---|
| **Nano (current)** | Arduino Nano | AHT20 + BMP280, OLED screen, knob | `humidistat_nano/` | `humidistat.html` |
| Mega (original) | Arduino Mega 2560 | HIH-4021 (analog), no screen | `humidistat_mega/` | `humidistat_mega.html` |

This file covers the Nano build. The Mega build is described in
[`humidistat_mega/README.md`](humidistat_mega/README.md).

## Quick start

### 1. Wire it

Open **`wiring.html`** (double-click it). It has the diagram, a checklist of
every connection, and what the screen should show at first power-up.
Everything runs from one 12 V supply: 12 V goes to the Nano's **VIN** pin,
never its 5V pin.

### 2. Flash the Nano

You only need to do this once, and again whenever the firmware in
`humidistat_nano/` changes.

**With the Arduino IDE (easiest):**

1. Install the [Arduino IDE](https://www.arduino.cc/en/software).
2. Open `humidistat_nano/humidistat_nano.ino` (File → Open).
3. Install the one library it needs: Tools → Manage Libraries…, search for
   **U8g2**, click Install.
4. Plug the Nano in over USB.
5. Tools → Board → **Arduino Nano**. Tools → Processor →
   **ATmega328P (Old Bootloader)**. Most Nano clones need "Old Bootloader";
   if the upload fails with a "not in sync" error, try plain **ATmega328P**.
6. Tools → Port → the port that appeared when you plugged it in.
7. Click **Upload** (the → arrow). Wait for "Done uploading".

**Or from a terminal** (with [arduino-cli](https://arduino.github.io/arduino-cli/)),
from this folder:

```
arduino-cli core install arduino:avr
arduino-cli lib install "U8g2"
arduino-cli board list
arduino-cli compile --upload -p <port from the list> --fqbn arduino:avr:nano:cpu=atmega328old humidistat_nano
```

The first two lines are one-time setup. `board list` shows which port the
Nano is on (something like `/dev/cu.usbserial-1410` on a Mac or `COM3` on
Windows).

After flashing, the screen shows the humidity with **HOLDING** at the top.
The device now holds its target on its own, with or without a computer.

### 3. Use it from the device

- **Turn the knob** to change the target humidity, then **press the knob**
  to apply it (Back cancels).
- **Press the knob** on the main screen for the menu: set target, stop a
  panel run, sensor readings, PID gains, screen timeout, lock controls.
- **Back** on the main screen shows the sensor page.
- If the controls are locked, **hold Back for 3 s** to unlock.

The target you set on the device is saved and survives a power cut.

### 4. Use the control panel

1. Open `humidistat.html` in **Chrome or Edge** (double-click it). Firefox
   and Safari can't talk to USB serial devices.
2. Click **Connect** and pick the Nano's port. The badge turns green and
   live readings appear within a few seconds. Connecting restarts the
   Nano; that's normal.
3. Set the humidity one of three ways:
   - **Setpoint → Constant**: type a %RH and click **Set**. The device keeps
     holding it after you close the panel.
   - **Schedule**: a list of timed intervals, e.g. 20 min at 50 %RH, then
     1 h 30 min at 25 %RH. Fill in a row per interval (hours / min / sec and
     %RH), click **+ Add interval** for more, then **Start schedule**.
   - **Setpoint → Function h(t)**: a formula of time, for anything the
     schedule table can't express.
4. **Export CSV** under the live graph saves everything recorded so far.

**Keep the panel open while a schedule, h(t) or autotune is running.**
The Nano is too small to run those itself, so the panel sends it a new
target every second. If the device hears nothing for 10 s (tab closed,
laptop asleep, cable out), it closes the valve (dry) and the screen shows
**WEB APP SILENT**. Reopen the panel, connect, and press **Resume** to
carry on with the schedule from where it should be by now. A constant
setpoint needs no panel at all.

Turning the knob while the panel is running something asks for
confirmation, then takes over: the panel notices and stops its run.

That's all you need for day-to-day use. The rest of this file is reference.

## What runs where

| | Nano | Panel (browser) |
|---|---|---|
| Hold a constant %RH (PID) | yes | |
| Screen, knob, buttons | yes | |
| Save target, gains, offset (EEPROM) | yes | |
| Schedules | | yes, streams one target per second |
| h(t) functions | | yes, streams one target per second |
| Autotune | switches the valve | runs the relay test, computes gains |

The Nano has 30 KB of program space and 2 KB of RAM, and the firmware uses
about 97 % of the program space. That's why schedules and autotune live in
the panel.

## Firmware layout

```
humidistat_nano/
├── humidistat_nano.ino    # setup()/loop(): modes, commands, EEPROM
├── Config.h               # pins, wiring notes, timing, defaults
├── HumiditySensor.h/.cpp  # AHT20 (+ BMP280) reading, offset, fault detection
├── Aht20.h/.cpp           # AHT20 driver
├── Bmp280.h/.cpp          # BMP280 driver (temperature, air pressure)
├── PIDController.h/.cpp   # PID math
├── SolenoidActuator.h/.cpp# time-proportioned valve (6 s window), relay mode
├── FrontPanel.h/.cpp      # OLED screens, knob, Back button
└── SerialProtocol.h/.cpp  # JSON-lines protocol (no JSON library)
```

The device has three modes:

- **hold**: PID holds the saved target. This is the mode at power-up.
- **stream**: PID follows targets streamed by the panel (schedule or h(t)).
- **manual**: the panel switches the valve directly (autotune).

In stream and manual mode, 10 s without any message from the panel forces
the valve dry. A sensor fault (AHT20 not answering) also forces it dry, in
any mode.

## Serial protocol

115200 baud, one flat JSON object per line, newline-terminated, both ways.
Lines to the device must be at most 111 characters.

### Device → panel

Telemetry, every 1.5 s:

```json
{"type":"telemetry","t":123456,"rh":45.3,"setpoint":50,"output":62.5,"fault":false,"mode":"hold","temp":23.4,"temp2":25.1,"pres":1006.5}
```

`t` is milliseconds since boot, `output` the valve duty (% of time wet),
`mode` one of `hold` / `stream` / `manual`. `temp` (AHT20) is present when the
AHT20 answers; `temp2` and `pres` (BMP280) when a BMP280 is fitted.

Config, in reply to `getConfig`, `setGains` and `setRhOffset`:

```json
{"type":"config","fw":"nano","kp":4,"ki":0.15,"kd":0,"minOnMs":300,"minOffMs":300,"windowMs":6000,"rhOffset":0,"aht":true,"bmp":true,"oled":true}
```

Something was changed with the device's own controls:

```json
{"type":"local","what":"setpoint","value":57,"stopped":"stream"}
```

`what` is `setpoint` (a new target from the knob or menu) or `stop` (the
menu's "stop panel run"). `stopped` names the panel run this ended
(`stream` or `manual`), or is empty. After that the device ignores the old
run's messages until a new run starts.

### Panel → device

| Command | Example | Effect |
|---|---|---|
| `getConfig` | `{"cmd":"getConfig"}` | Reply with config. |
| `setGains` | `{"cmd":"setGains","kp":4,"ki":0.15,"kd":0}` | Set and save PID gains. |
| `setRhOffset` | `{"cmd":"setRhOffset","value":-1.5}` | %RH added to the AHT20 reading (±20), saved. |
| `setSetpoint` | `{"cmd":"setSetpoint","value":50}` | Hold this %RH and save it. Ends any panel run. |
| `setSetpointStream` | `{"cmd":"setSetpointStream","value":42.5,"src":"sched","seg":0,"n":2,"rem":300}` | Follow this target (stream mode). Send every second. |
| `setOutput` | `{"cmd":"setOutput","value":100,"relay":true,"cyc":2}` | Drive the valve directly (manual mode). Send every second. |
| `ping` | `{"cmd":"ping"}` | Does nothing; counts as a message. |

For `setSetpointStream`, `src` says what is streaming (`sched`, `tune`,
anything else = h(t)); `seg`, `n` and `rem` (current interval, interval
count, seconds left in it) are shown on the screen for schedules. For
`setOutput`, `relay:true` switches the valve at once instead of at the next
6 s window, and `cyc` is the autotune cycle for the screen. On both, add
`"start":true` to begin a new run. The panel keeps sending it until the
telemetry shows the device following, so a run started right after the
knob took over still gets through.

## Autotune (relay-feedback PID tuning)

Same method as the Mega build (Åström–Hägglund relay test, Tyreus–Luyben
gains), now run by the panel:

1. Under **Tuning → Autotune**, set the target, the hysteresis (%RH) and the
   relay half-amplitude (50 = the valve fully wet or fully dry).
2. **Start Autotune.** The panel switches the valve wet below
   target − hysteresis and dry above target + hysteresis, and watches the
   humidity oscillate.
3. The first cycle is discarded. When 4 cycles in a row have amplitudes
   within 15 % of each other, it computes
   Ku = 4·d / (π·a), then Kp = Ku / 3.2, Ki = Kp / (2.2·Pu), Kd = Kp·Pu / 6.3.
   After 12 cycles without settling it gives up.
4. The device goes back to holding its previous target. Click
   **Apply These Gains** to send the result.

## Schedules (timed humidity intervals)

Each interval has a duration (up to 1000 h) and a %RH. Tick **Ramp** to
glide from the previous humidity instead of jumping. After the last
interval the schedule can hold the last humidity, repeat a number of times,
repeat forever, or go to a chosen setpoint. Schedules can be saved by name
(in this browser) or exported to and imported from a `.json` file.

The panel works out the target each second and streams it, so the device
screen shows "SCHEDULE" with the interval and time left. The run's start
time is kept in the browser. After an interruption the panel offers to
resume at the point the schedule should have reached. When a run finishes,
the device is told to hold the final humidity, and that is saved.

## Testing without hardware

The firmware can be compiled on a Mac against stub Arduino headers and
driven by the real panel through a mock Web Serial port. That's how this
build was checked before the hardware was wired up. It isn't part of the
repository; ask if you want it added.

## Out of scope for this build

- Stepper-motor-driven proportional valve (add an `Actuator`-style class
  beside `SolenoidActuator`).
- WiFi; USB serial only.
