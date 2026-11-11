// FrontPanel.h
//
// On-device user interface: a 0.96" SSD1306 OLED, a KY-040 rotary encoder
// (turn = change value, press = OK) and a Back button. If no OLED answers
// at boot the module stays idle and the device runs headless.
//
// The display runs in U8x8 text mode (16 x 8 character cells, no frame
// buffer - the Nano has only 2 KB of RAM), with large 2x4-cell digits for
// %RH and a few custom 8x8 icons. Each loop() sends at most one row (or one
// large digit), a few ms of I2C, so serial input is never starved.
//
// The panel owns no control logic: the sketch hands it a PanelStatus each
// loop(); confirmed actions are queued as a PanelAction for the sketch to
// carry out, which then reports back with showToast().
//
// Screens and controls:
//   MAIN     %RH (large), target, valve-duty bar, temperature, pressure,
//            and what is driving the setpoint.
//            Turn -> EDIT. Press -> MENU. Hold Back 1 s -> MENU.
//            Back -> SENSORS page.
//   EDIT     new target, 0.5 %RH per click (2 %RH spun fast).
//            Press = apply, Back = cancel. If the web panel is running a
//            schedule / h(t) / autotune, applying asks first.
//   CONFIRM  Press = yes, Back = no.
//   MENU     set target, stop panel run, sensors, PID gains, screen
//            timeout, lock controls, exit.
//   SENSORS / PID  read-only pages; turn flips between them.
// Locked: input only shows a reminder; hold Back 3 s to unlock.
// After the screen timeout the display sleeps; the next input only wakes
// it. A new fault always wakes it.

#ifndef FRONT_PANEL_H
#define FRONT_PANEL_H

#include <Arduino.h>
#include "Config.h"
#include "SerialProtocol.h"

enum PanelMode : uint8_t {
  PANEL_MODE_HOLD,     // device holds its own target
  PANEL_MODE_STREAM,   // web panel streams the target (schedule / h(t))
  PANEL_MODE_MANUAL    // web panel drives the valve (autotune)
};

struct PanelStatus {
  float rh = 0.0f;
  float setpoint = 0.0f;
  float duty = 0.0f;
  bool sensorFault = false;
  bool commFault = false;
  PanelMode mode = PANEL_MODE_HOLD;
  StreamSource src = SRC_FUNCTION;
  uint8_t seg = 0, count = 0;
  uint32_t remS = 0;
  uint8_t cycle = 0;
  bool usbActive = false;
  bool hasTemp = false;
  float tempC = 0.0f;
  bool bmpPresent = false;
  bool hasPressure = false;
  float bmpTempC = 0.0f;
  float pressureHpa = 0.0f;
  float rhOffset = 0.0f;
  float kp = 0.0f, ki = 0.0f, kd = 0.0f;
};

enum PanelActionType : uint8_t {
  PANEL_ACTION_NONE,
  PANEL_ACTION_SET_SETPOINT,      // value = %RH; ends any panel run
  PANEL_ACTION_STOP_PANEL_RUN,    // hold the current target instead
  PANEL_ACTION_SET_SCREEN_TIMEOUT // value = choice index
};

struct PanelAction {
  PanelActionType type = PANEL_ACTION_NONE;
  float value = 0.0f;
};

class FrontPanel {
public:
  bool begin(uint8_t screenTimeoutIndex);
  bool isPresent() const { return _present; }
  void update(const PanelStatus &st, unsigned long now);
  bool takeAction(PanelAction &out);

  // Two-line message over the main area. line2 may be null; if value is
  // not NaN it is shown as "<value> %RH" on the second line instead.
  void showToast(const __FlashStringHelper *line1,
                 const __FlashStringHelper *line2 = nullptr, float value = NAN);

  // A target just came from the web panel: drop an unconfirmed knob edit.
  void cancelEdit();

  struct Line;  // one 16-cell text row being built (FrontPanel.cpp)

private:
  enum Screen : uint8_t { SCREEN_MAIN, SCREEN_EDIT, SCREEN_CONFIRM, SCREEN_MENU,
                          SCREEN_SENSOR, SCREEN_PID };
  enum MenuItem : uint8_t { MI_SET, MI_STOP_RUN, MI_SENSOR, MI_PID, MI_SCREEN,
                            MI_LOCK, MI_EXIT };

  struct Button {
    uint8_t pin;
    bool pressed;
    bool rawLast;
    bool longFired;
    bool unlockFired;
    unsigned long rawChangedAt;
    unsigned long pressedAt;
  };
  static constexpr uint8_t EV_SHORT = 0x01;
  static constexpr uint8_t EV_LONG = 0x02;
  static constexpr uint8_t EV_UNLOCK = 0x04;

  bool _present = false;
  Screen _screen = SCREEN_MAIN;
  bool _locked = false;
  bool _asleep = false;
  bool _wasFaulted = false;
  uint8_t _screenTimeoutIndex = Config::DEFAULT_SCREEN_TIMEOUT_INDEX;
  unsigned long _lastInputMs = 0;

  Button _ok;
  Button _back;
  int16_t _encConsumed = 0;
  unsigned long _lastDetentMs = 0;

  float _pending = 0.0f;
  float _editFrom = 0.0f;

  PanelAction _confirmAction;
  const __FlashStringHelper *_confirmTitle = nullptr;
  const __FlashStringHelper *_confirmLine = nullptr;

  MenuItem _menuItems[7];
  uint8_t _menuCount = 0;
  uint8_t _menuIndex = 0;

  PanelAction _action;
  bool _hasAction = false;

  const __FlashStringHelper *_toast1 = nullptr;
  const __FlashStringHelper *_toast2 = nullptr;
  float _toastValue = NAN;
  unsigned long _toastUntil = 0;

  // Frame pump: a frame is a fixed list of steps (rows / large digits),
  // one sent per update().
  uint8_t _step = 255;     // 255 = idle, frame complete
  bool _frameBig = false;  // this frame uses the large-digit layout
  float _frameBigValue = 0.0f;
  unsigned long _lastFrameMs = 0;
  bool _dirty = true;

  void initButton(Button &b, uint8_t pin);
  uint8_t pollButton(Button &b, unsigned long now);
  int16_t takeDetents();

  void handleInput(const PanelStatus &st, unsigned long now, int16_t detents,
                   uint8_t okEv, uint8_t backEv);
  void startEdit(const PanelStatus &st);
  void turnEdit(int16_t detents, unsigned long now);
  void applyEdit(const PanelStatus &st);
  void openMenu(const PanelStatus &st);
  void selectMenuItem(const PanelStatus &st);
  void askConfirm(const __FlashStringHelper *title, const __FlashStringHelper *line,
                  PanelActionType type, float value);
  void queueAction(PanelActionType type, float value);
  void goTo(Screen s);

  void startFrame(const PanelStatus &st);
  void renderStep(const PanelStatus &st);
  void drawBigDigit(uint8_t index);
  void buildRow(const PanelStatus &st, uint8_t row, Line &l);
  void buildRightPanel(const PanelStatus &st, uint8_t row, Line &l);
  void buildStatusBar(const PanelStatus &st, Line &l);
  void buildMenuRow(uint8_t row, Line &l);
  void sendLine(uint8_t col, uint8_t row, Line &l, uint8_t width);
};

#endif // FRONT_PANEL_H
