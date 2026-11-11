#include "FrontPanel.h"
#include <Wire.h>
#include <U8x8lib.h>

static U8X8_SSD1306_128X64_NONAME_HW_I2C u8x8(U8X8_PIN_NONE);

#define FONT_TEXT u8x8_font_chroma48medium8_r
#define FONT_BIG u8x8_font_inb21_2x4_n

// ---- Encoder: quadrature decoding in a pin-change interrupt ----
// Valid transitions of the (A,B) pair add +1/-1; contact bounce and
// impossible jumps add 0, so no debounce capacitors are needed.
static volatile int16_t s_encCount = 0;
static volatile uint8_t s_encState = 0;
static const int8_t ENC_TABLE[16] PROGMEM = {0, -1, 1, 0, 1, 0, 0, -1,
                                             -1, 0, 0, 1, 0, 1, -1, 0};

static void encoderIsr() {
  uint8_t ab = (digitalRead(Config::ENCODER_PIN_A) << 1) | digitalRead(Config::ENCODER_PIN_B);
  s_encState = ((s_encState << 2) | ab) & 0x0F;
  s_encCount += (int8_t)pgm_read_byte(&ENC_TABLE[s_encState]);
}

// ---- Custom 8x8 icons, one byte per pixel column, bit 0 = top ----
// Placed in text by control characters 1..5 (see sendLine()).
enum : char { ICON_DEGREE = 1, ICON_USB = 2, ICON_LOCK = 3, ICON_ARROW = 4, ICON_BAR = 5 };
static const uint8_t ICONS[4][8] PROGMEM = {
  {0x00, 0x06, 0x09, 0x09, 0x06, 0x00, 0x00, 0x00},  // degree sign
  {0x0C, 0x1F, 0xFC, 0xFC, 0x1F, 0x0C, 0x00, 0x00},  // USB plug
  {0x78, 0x7E, 0x79, 0x49, 0x79, 0x7E, 0x78, 0x00},  // padlock
  {0x00, 0x7F, 0x3E, 0x1C, 0x08, 0x00, 0x00, 0x00},  // arrow
};

// ---- One 16-cell row of text being built ----
struct FrontPanel::Line {
  char s[17];
  uint8_t n;
  bool inv;
  uint8_t barFill;  // ICON_BAR cells: pixels filled, counted from the first cell

  void clear() { n = 0; s[0] = '\0'; inv = false; barFill = 0; }
  void add(char c) {
    if (n < 16) { s[n++] = c; s[n] = '\0'; }
  }
  void add(const __FlashStringHelper *f) {
    PGM_P p = reinterpret_cast<PGM_P>(f);
    char c;
    while ((c = pgm_read_byte(p++)) != '\0') add(c);
  }
  void addUint(unsigned long v, uint8_t minDigits = 1) {
    char d[10];
    uint8_t k = 0;
    do { d[k++] = (char)('0' + v % 10); v /= 10; } while (v > 0 && k < 10);
    while (k < minDigits) d[k++] = '0';
    while (k > 0) add(d[--k]);
  }
  void addFixed(float v, uint8_t decimals, bool plus = false) {
    long scale = 1;
    for (uint8_t i = 0; i < decimals; i++) scale *= 10;
    long x = lround(v * scale);
    if (x < 0) { add('-'); x = -x; }
    else if (plus) add('+');
    addUint(x / scale);
    if (decimals > 0) { add('.'); addUint(x % scale, decimals); }
  }
  void addDuration(uint32_t s) {  // m:ss, or h:mm:ss from one hour
    if (s >= 3600UL) { addUint(s / 3600UL); add(':'); addUint((s / 60UL) % 60UL, 2); }
    else addUint(s / 60UL);
    add(':');
    addUint(s % 60UL, 2);
  }
  void padTo(uint8_t col) { while (n < col) add(' '); }
  // Moves everything from index `from` to the right edge.
  void alignRight(uint8_t from) {
    uint8_t len = n - from;
    memmove(s + 16 - len, s + from, len);
    memset(s + from, ' ', 16 - len - from);
    n = 16;
    s[16] = '\0';
  }
  void center() {
    uint8_t shift = (16 - n) / 2;
    memmove(s + shift, s, n);
    memset(s, ' ', shift);
    n += shift;
    s[n] = '\0';
  }
};

// ---- Setup ----

bool FrontPanel::begin(uint8_t screenTimeoutIndex) {
  uint8_t addr = 0;
  for (uint8_t a = Config::OLED_ADDR_PRIMARY; a <= Config::OLED_ADDR_SECONDARY; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      addr = a;
      break;
    }
  }
  if (addr == 0) {
    return false;
  }

  u8x8.setI2CAddress(addr << 1);
  u8x8.setBusClock(Config::I2C_CLOCK_HZ);
  u8x8.begin();
  u8x8.clearDisplay();

  pinMode(Config::ENCODER_PIN_A, INPUT_PULLUP);
  pinMode(Config::ENCODER_PIN_B, INPUT_PULLUP);
  s_encState = (digitalRead(Config::ENCODER_PIN_A) << 1) | digitalRead(Config::ENCODER_PIN_B);
  attachInterrupt(digitalPinToInterrupt(Config::ENCODER_PIN_A), encoderIsr, CHANGE);
  attachInterrupt(digitalPinToInterrupt(Config::ENCODER_PIN_B), encoderIsr, CHANGE);
  initButton(_ok, Config::ENCODER_PIN_SW);
  initButton(_back, Config::BACK_BUTTON_PIN);

  _screenTimeoutIndex = screenTimeoutIndex < Config::SCREEN_TIMEOUT_CHOICE_COUNT
                            ? screenTimeoutIndex
                            : Config::DEFAULT_SCREEN_TIMEOUT_INDEX;
  _lastInputMs = millis();
  _present = true;
  return true;
}

void FrontPanel::initButton(Button &b, uint8_t pin) {
  pinMode(pin, INPUT_PULLUP);  // many KY-040s have no pull-up on SW
  b.pin = pin;
  b.pressed = (digitalRead(pin) == LOW);
  b.rawLast = b.pressed;
  b.rawChangedAt = b.pressedAt = millis();
  b.longFired = b.unlockFired = b.pressed;  // held at boot: fire nothing
}

// ---- Input ----

uint8_t FrontPanel::pollButton(Button &b, unsigned long now) {
  bool raw = (digitalRead(b.pin) == LOW);
  if (raw != b.rawLast) {
    b.rawLast = raw;
    b.rawChangedAt = now;
  }
  uint8_t ev = 0;
  if (raw != b.pressed && (now - b.rawChangedAt) >= Config::BUTTON_DEBOUNCE_MS) {
    b.pressed = raw;
    if (raw) {
      b.pressedAt = now;
      b.longFired = b.unlockFired = false;
    } else if (!b.longFired) {
      ev |= EV_SHORT;
    }
  }
  if (b.pressed) {
    unsigned long held = now - b.pressedAt;
    if (!b.longFired && held >= Config::BUTTON_LONG_MS) {
      b.longFired = true;
      ev |= EV_LONG;
    }
    if (!b.unlockFired && held >= Config::BUTTON_UNLOCK_MS) {
      b.unlockFired = true;
      ev |= EV_UNLOCK;
    }
  }
  return ev;
}

int16_t FrontPanel::takeDetents() {
  noInterrupts();  // a 16-bit read isn't atomic on AVR
  int16_t raw = s_encCount;
  interrupts();
  int16_t detents = (int16_t)(raw - _encConsumed) / (int16_t)Config::ENCODER_STEPS_PER_DETENT;
  _encConsumed += detents * (int16_t)Config::ENCODER_STEPS_PER_DETENT;
  return Config::ENCODER_REVERSE ? -detents : detents;
}

void FrontPanel::update(const PanelStatus &st, unsigned long now) {
  if (!_present) {
    return;
  }

  int16_t detents = takeDetents();
  uint8_t okEv = pollButton(_ok, now);
  uint8_t backEv = pollButton(_back, now);
  bool activity = detents != 0 || okEv || backEv || _ok.pressed || _back.pressed;

  bool faulted = st.sensorFault || st.commFault;
  if (faulted != _wasFaulted) {
    _dirty = true;
    if (faulted && _asleep) {
      _asleep = false;
      u8x8.setPowerSave(0);
    }
  }
  _wasFaulted = faulted;

  if (activity) {
    _lastInputMs = now;
    if (_asleep) {
      // The input that wakes the screen does nothing else.
      _asleep = false;
      u8x8.setPowerSave(0);
      _ok.longFired = _ok.unlockFired = _ok.pressed;
      _back.longFired = _back.unlockFired = _back.pressed;
      _dirty = true;
    } else if (detents != 0 || okEv || backEv) {
      _toastUntil = 0;  // input moves on; any toast it causes is set afresh
      handleInput(st, now, detents, okEv, backEv);
      _dirty = true;
    }
  }

  if (_screen != SCREEN_MAIN && (now - _lastInputMs) > Config::UI_IDLE_RETURN_MS) {
    goTo(SCREEN_MAIN);
  }

  unsigned long timeoutMs = Config::screenTimeoutMinutes(_screenTimeoutIndex) * 60000UL;
  if (!_asleep && timeoutMs > 0 && !faulted && (now - _lastInputMs) > timeoutMs) {
    _asleep = true;
    _step = 255;
    u8x8.setPowerSave(1);
  }
  if (_asleep) {
    return;
  }

  if (_toastUntil != 0 && (long)(now - _toastUntil) >= 0) {
    _toastUntil = 0;
    _dirty = true;
  }

  if (_step == 255 && (_dirty || (now - _lastFrameMs) >= Config::UI_REFRESH_MS)) {
    startFrame(st);
    _dirty = false;
    _lastFrameMs = now;
  }
  if (_step != 255) {
    renderStep(st);
  }
}

void FrontPanel::handleInput(const PanelStatus &st, unsigned long now, int16_t detents,
                             uint8_t okEv, uint8_t backEv) {
  if (_locked) {
    if (backEv & EV_UNLOCK) {
      _locked = false;
      showToast(F("Unlocked"));
    } else if (detents != 0 || (okEv & EV_SHORT) || (backEv & (EV_SHORT | EV_LONG))) {
      showToast(F("Locked"), F("Hold Back 3 s"));
    }
    return;
  }

  bool ok = okEv & EV_SHORT;
  bool back = backEv & EV_SHORT;
  switch (_screen) {
    case SCREEN_MAIN:
      if (detents != 0) {
        startEdit(st);
        turnEdit(detents, now);
      } else if (ok || (backEv & EV_LONG)) {
        openMenu(st);
      } else if (back) {
        goTo(SCREEN_SENSOR);
      }
      break;

    case SCREEN_EDIT:
      if (detents != 0) turnEdit(detents, now);
      else if (ok) applyEdit(st);
      else if (back) goTo(SCREEN_MAIN);
      break;

    case SCREEN_CONFIRM:
      if (ok) {
        queueAction(_confirmAction.type, _confirmAction.value);
        goTo(SCREEN_MAIN);
      } else if (back) {
        goTo(SCREEN_MAIN);
      }
      break;

    case SCREEN_MENU:
      if (detents != 0) {
        _menuIndex = (uint8_t)constrain((int16_t)_menuIndex + detents, 0, (int16_t)_menuCount - 1);
      } else if (ok) {
        selectMenuItem(st);
      } else if (back) {
        goTo(SCREEN_MAIN);
      }
      break;

    case SCREEN_SENSOR:
    case SCREEN_PID:
      if (detents != 0) goTo(_screen == SCREEN_SENSOR ? SCREEN_PID : SCREEN_SENSOR);
      else if (ok || back) goTo(SCREEN_MAIN);
      break;
  }
}

void FrontPanel::startEdit(const PanelStatus &st) {
  _editFrom = st.setpoint;
  _pending = lround(st.setpoint * 2.0f) / 2.0f;  // start on a 0.5 step
  _lastDetentMs = 0;  // first click always uses the fine step
  goTo(SCREEN_EDIT);
}

void FrontPanel::turnEdit(int16_t detents, unsigned long now) {
  bool fast = detents > 1 || detents < -1 ||
              (_lastDetentMs != 0 && (now - _lastDetentMs) < Config::ENCODER_FAST_MS);
  _lastDetentMs = now;
  float step = fast ? Config::KNOB_FAST_STEP_RH : Config::KNOB_STEP_RH;
  _pending = constrain(_pending + detents * step, 0.0f, 100.0f);
}

static const __FlashStringHelper *stopTitle(const PanelStatus &st) {
  if (st.mode == PANEL_MODE_MANUAL || st.src == SRC_AUTOTUNE) return F("STOP AUTOTUNE?");
  if (st.src == SRC_SCHEDULE) return F("STOP SCHEDULE?");
  return F("STOP h(t)?");
}

void FrontPanel::applyEdit(const PanelStatus &st) {
  if (st.mode == PANEL_MODE_HOLD) {
    queueAction(PANEL_ACTION_SET_SETPOINT, _pending);
    goTo(SCREEN_MAIN);
  } else {
    askConfirm(stopTitle(st), F("and hold"), PANEL_ACTION_SET_SETPOINT, _pending);
  }
}

void FrontPanel::openMenu(const PanelStatus &st) {
  _menuCount = 0;
  _menuItems[_menuCount++] = MI_SET;
  if (st.mode != PANEL_MODE_HOLD) _menuItems[_menuCount++] = MI_STOP_RUN;
  _menuItems[_menuCount++] = MI_SENSOR;
  _menuItems[_menuCount++] = MI_PID;
  _menuItems[_menuCount++] = MI_SCREEN;
  _menuItems[_menuCount++] = MI_LOCK;
  _menuItems[_menuCount++] = MI_EXIT;
  _menuIndex = 0;
  goTo(SCREEN_MENU);
}

void FrontPanel::selectMenuItem(const PanelStatus &st) {
  switch (_menuItems[_menuIndex]) {
    case MI_SET:
      startEdit(st);
      break;
    case MI_STOP_RUN:
      askConfirm(stopTitle(st), F("and hold"), PANEL_ACTION_STOP_PANEL_RUN, st.setpoint);
      break;
    case MI_SENSOR:
      goTo(SCREEN_SENSOR);
      break;
    case MI_PID:
      goTo(SCREEN_PID);
      break;
    case MI_SCREEN:
      _screenTimeoutIndex = (_screenTimeoutIndex + 1) % Config::SCREEN_TIMEOUT_CHOICE_COUNT;
      queueAction(PANEL_ACTION_SET_SCREEN_TIMEOUT, _screenTimeoutIndex);
      break;
    case MI_LOCK:
      _locked = true;
      goTo(SCREEN_MAIN);
      showToast(F("Locked"), F("Hold Back 3 s"));
      break;
    case MI_EXIT:
      goTo(SCREEN_MAIN);
      break;
  }
}

void FrontPanel::askConfirm(const __FlashStringHelper *title, const __FlashStringHelper *line,
                            PanelActionType type, float value) {
  _confirmTitle = title;
  _confirmLine = line;
  _confirmAction.type = type;
  _confirmAction.value = value;
  goTo(SCREEN_CONFIRM);
}

void FrontPanel::queueAction(PanelActionType type, float value) {
  _action.type = type;
  _action.value = value;
  _hasAction = true;
}

bool FrontPanel::takeAction(PanelAction &out) {
  if (!_hasAction) return false;
  out = _action;
  _hasAction = false;
  return true;
}

void FrontPanel::goTo(Screen s) {
  _screen = s;
  _dirty = true;
}

void FrontPanel::cancelEdit() {
  if (_screen == SCREEN_EDIT ||
      (_screen == SCREEN_CONFIRM && _confirmAction.type == PANEL_ACTION_SET_SETPOINT)) {
    goTo(SCREEN_MAIN);
  }
}

void FrontPanel::showToast(const __FlashStringHelper *line1, const __FlashStringHelper *line2,
                           float value) {
  if (!_present) return;
  _toast1 = line1;
  _toast2 = line2;
  _toastValue = value;
  _toastUntil = millis() + Config::UI_TOAST_MS;
  if (_toastUntil == 0) _toastUntil = 1;
  _dirty = true;
}

// ---- Drawing ----
//
// A frame is steps 0..11:
//   0      status bar (row 0)
//   1..4   large-digit layout: one 2x4 digit each; otherwise rows 1..4
//   5..8   large-digit layout: the right-hand panel, rows 1..4
//   9..11  rows 5..7
// Steps with nothing to draw are skipped within the same call.

void FrontPanel::startFrame(const PanelStatus &st) {
  bool toast = _toastUntil != 0;
  _frameBig = !toast && (_screen == SCREEN_EDIT ||
                         (_screen == SCREEN_MAIN && !st.sensorFault && !st.commFault));
  _frameBigValue = (_screen == SCREEN_EDIT) ? _pending : st.rh;
  _step = 0;
}

void FrontPanel::renderStep(const PanelStatus &st) {
  Line l;
  for (;;) {
    uint8_t s = _step++;
    if (s >= 12) {
      _step = 255;
      return;
    }
    l.clear();
    if (s == 0) {
      buildStatusBar(st, l);
      sendLine(0, 0, l, 16);
    } else if (s <= 4) {
      if (_frameBig) {
        drawBigDigit(s - 1);
      } else {
        buildRow(st, s, l);
        sendLine(0, s, l, 16);
      }
    } else if (s <= 8) {
      if (!_frameBig) continue;  // nothing to draw: try the next step now
      buildRightPanel(st, s - 4, l);
      sendLine(8, s - 4, l, 8);
    } else {
      buildRow(st, s - 4, l);
      sendLine(0, s - 4, l, 16);
    }
    return;
  }
}

// Large value as 4 cells: " 5.3", "45.0", "100 ". Each is 2x4 tiles.
void FrontPanel::drawBigDigit(uint8_t index) {
  char text[5];
  float v = constrain(_frameBigValue, 0.0f, 100.0f);
  long tenths = lround(v * 10.0f);
  if (tenths >= 1000) {
    memcpy(text, "100 ", 5);
  } else {
    text[0] = tenths >= 100 ? (char)('0' + tenths / 100) : ' ';
    text[1] = (char)('0' + (tenths / 10) % 10);
    text[2] = '.';
    text[3] = (char)('0' + tenths % 10);
    text[4] = '\0';
  }
  uint8_t x = index * 2;
  if (text[index] == ' ') {
    uint8_t blank[16];
    memset(blank, 0, sizeof(blank));
    for (uint8_t y = 1; y <= 4; y++) u8x8.drawTile(x, y, 2, blank);
  } else {
    u8x8.setInverseFont(0);
    u8x8.setFont(FONT_BIG);
    u8x8.drawGlyph(x, 1, text[index]);
  }
}

void FrontPanel::buildStatusBar(const PanelStatus &st, Line &l) {
  l.inv = true;
  switch (_screen) {
    case SCREEN_EDIT: l.add(F("SET TARGET")); break;
    case SCREEN_CONFIRM: l.add(_confirmTitle); break;
    case SCREEN_MENU: l.add(F("MENU")); break;
    case SCREEN_SENSOR: l.add(F("SENSORS")); break;
    case SCREEN_PID: l.add(F("PID GAINS")); break;
    default:
      if (st.sensorFault) l.add(F("SENSOR FAULT"));
      else if (st.commFault) l.add(F("WEB APP SILENT"));
      else if (st.mode == PANEL_MODE_MANUAL || (st.mode == PANEL_MODE_STREAM && st.src == SRC_AUTOTUNE)) l.add(F("AUTOTUNE"));
      else if (st.mode == PANEL_MODE_STREAM && st.src == SRC_SCHEDULE) l.add(F("SCHEDULE"));
      else if (st.mode == PANEL_MODE_STREAM) l.add(F("h(t) FUNCTION"));
      else l.add(F("HOLDING"));
      break;
  }
  l.padTo(14);
  l.n = 14;  // titles never run under the icons
  l.add((char)(_locked ? ICON_LOCK : ' '));
  l.add((char)(st.usbActive ? ICON_USB : ' '));
}

// Rows 1..7 for everything except the large-digit right-hand panel.
void FrontPanel::buildRow(const PanelStatus &st, uint8_t row, Line &l) {
  // A toast covers rows 2-3 of any screen (rows 1 and 4 are blanked around it).
  if (_toastUntil != 0 && row >= 1 && row <= 4) {
    if (row == 2 || row == 3) {
      l.inv = true;
      if (row == 2) {
        l.add(_toast1);
      } else if (_toastValue == _toastValue) {  // not NaN
        l.addFixed(_toastValue, 1);
        l.add(F(" %RH"));
      } else if (_toast2) {
        l.add(_toast2);
      }
      l.center();
    }
    return;
  }

  switch (_screen) {
    case SCREEN_MAIN:
      if (row <= 4) {  // only reached on a fault (otherwise large digits)
        if (row == 2) {
          l.inv = true;
          l.add(st.sensorFault ? F("SENSOR FAULT") : F("WEB APP STOPPED"));
          l.center();
        } else if (row == 3) {
          l.add(st.sensorFault ? F("AHT20 no reply") : F("no data for 10 s"));
          l.center();
        }
      } else if (row == 5) {
        l.add(F("Valve"));
        uint8_t fill = (uint8_t)lround(constrain(st.duty, 0.0f, 100.0f) * 0.54f);  // 54 px
        l.barFill = fill;
        for (uint8_t i = 0; i < 7; i++) l.add(ICON_BAR);
        uint8_t from = l.n;
        l.addFixed(st.duty, 0);
        l.add('%');
        l.alignRight(from);
      } else if (row == 6) {
        if (st.hasTemp || st.hasPressure) {
          l.addFixed(st.hasTemp ? st.tempC : st.bmpTempC, 1);
          l.add(ICON_DEGREE);
          l.add('C');
        }
        if (st.hasPressure) {
          uint8_t from = l.n;
          l.addFixed(st.pressureHpa, 0);
          l.add(F(" hPa"));
          l.alignRight(from);
        }
      } else {  // row 7: what is going on
        if (st.sensorFault || st.commFault) {
          l.add(F("Valve held dry"));
        } else if (st.mode == PANEL_MODE_HOLD) {
          l.add(st.usbActive ? F("Web app linked") : F("Turn to adjust"));
        } else if (st.src == SRC_SCHEDULE) {
          l.add(F("Step "));
          l.addUint(st.seg + 1);
          l.add('/');
          l.addUint(st.count);
          uint8_t from = l.n;
          l.addDuration(st.remS);
          l.alignRight(from);
        } else if (st.src == SRC_AUTOTUNE || st.mode == PANEL_MODE_MANUAL) {
          l.add(F("Tuning, cycle "));
          l.addUint(st.cycle);
        } else {
          l.add(F("Following h(t)"));
        }
        if (row == 7 && st.mode == PANEL_MODE_HOLD && !st.sensorFault && !st.commFault) {
          l.center();
        }
      }
      break;

    case SCREEN_EDIT:
      if (row == 6) {
        l.add(F("was "));
        l.addFixed(_editFrom, 1);
        l.add('%');
        l.center();
      } else if (row == 7) {
        l.add(F("OK=set Back=undo"));
      }
      break;

    case SCREEN_CONFIRM:
      if (row == 2) {
        l.add(_confirmLine);
        l.center();
      } else if (row == 3) {
        l.addFixed(_confirmAction.value, 1);
        l.add(F(" %RH"));
        l.center();
      } else if (row == 7) {
        l.add(F("OK=yes   Back=no"));
      }
      break;

    case SCREEN_MENU:
      buildMenuRow(row, l);
      break;

    case SCREEN_SENSOR:
      if (row == 1) {
        l.add(F("AHT20"));
        if (st.sensorFault) {
          uint8_t from = l.n;
          l.add(F("no reply"));
          l.alignRight(from);
        }
      } else if (row == 2 && !st.sensorFault) {
        l.add(F("  "));
        l.addFixed(st.rh, 1);
        l.add(F(" %RH"));
      } else if (row == 3 && st.hasTemp) {
        l.add(F("  "));
        l.addFixed(st.tempC, 1);
        l.add(ICON_DEGREE);
        l.add('C');
      } else if (row == 4) {
        l.add(F("  offset "));
        l.addFixed(st.rhOffset, 1, true);
      } else if (row == 5) {
        l.add(F("BMP280"));
        if (!st.hasPressure) {
          uint8_t from = l.n;
          l.add(st.bmpPresent ? F("no data") : F("not found"));
          l.alignRight(from);
        }
      } else if (row == 6 && st.hasPressure) {
        l.add(F("  "));
        l.addFixed(st.pressureHpa, 1);
        l.add(F(" hPa"));
      } else if (row == 7 && st.hasPressure) {
        l.add(F("  "));
        l.addFixed(st.bmpTempC, 1);
        l.add(ICON_DEGREE);
        l.add('C');
      }
      break;

    case SCREEN_PID:
      if (row >= 2 && row <= 4) {
        l.add(row == 2 ? F("Kp  ") : row == 3 ? F("Ki  ") : F("Kd  "));
        l.addFixed(row == 2 ? st.kp : row == 3 ? st.ki : st.kd, 3);
      } else if (row == 6) {
        l.add(F("Change gains in"));
      } else if (row == 7) {
        l.add(F("the web app"));
      }
      break;
  }
}

// Large-digit screens: cells 8..15 of rows 1..4.
void FrontPanel::buildRightPanel(const PanelStatus &st, uint8_t row, Line &l) {
  if (row == 1) {
    l.add(F(" %RH"));
  } else if (row == 3) {
    l.add(_screen == SCREEN_EDIT ? F(" now") : F(" target"));
  } else if (row == 4) {
    l.add(' ');
    l.addFixed(_screen == SCREEN_EDIT ? st.rh : st.setpoint, 1);
    l.add('%');
  }
}

void FrontPanel::buildMenuRow(uint8_t row, Line &l) {
  uint8_t i = row - 1;
  if (i >= _menuCount) return;
  bool selected = (i == _menuIndex);
  l.inv = selected;
  l.add((char)(selected ? ICON_ARROW : ' '));
  switch (_menuItems[i]) {
    case MI_SET: l.add(F("Set target")); break;
    case MI_STOP_RUN: l.add(F("Stop app run")); break;
    case MI_SENSOR: l.add(F("Sensors")); break;
    case MI_PID: l.add(F("PID gains")); break;
    case MI_SCREEN: {
      l.add(F("Screen off "));
      uint8_t m = Config::screenTimeoutMinutes(_screenTimeoutIndex);
      if (m == 0) {
        l.add(F("never"));
      } else {
        l.addUint(m);
        l.add('m');
      }
      break;
    }
    case MI_LOCK: l.add(F("Lock controls")); break;
    case MI_EXIT: l.add(F("Exit")); break;
  }
}

// Sends one row: text first, then any icon cells drawn over it.
void FrontPanel::sendLine(uint8_t col, uint8_t row, Line &l, uint8_t width) {
  l.padTo(width);
  l.s[width] = '\0';
  u8x8.setFont(FONT_TEXT);
  u8x8.setInverseFont(l.inv ? 1 : 0);
  u8x8.drawString(col, row, l.s);

  uint8_t barCell = 0;
  for (uint8_t i = 0; i < width; i++) {
    char c = l.s[i];
    if (c < ICON_DEGREE || c > ICON_BAR) continue;
    uint8_t tile[8];
    if (c == ICON_BAR) {
      // 7-cell bar (54 px inside a 1 px frame): rows 1 and 6 are the
      // outline, rows 2-5 filled up to barFill.
      for (uint8_t x = 0; x < 8; x++) {
        uint8_t px = barCell * 8 + x;
        bool edge = (px == 0) || (px == 55);
        bool filled = px >= 1 && px <= l.barFill;
        tile[x] = (px > 55) ? 0x00 : (edge || filled) ? 0x7E : 0x42;
      }
      barCell++;
    } else {
      memcpy_P(tile, ICONS[c - ICON_DEGREE], 8);
    }
    if (l.inv) {
      for (uint8_t x = 0; x < 8; x++) tile[x] = ~tile[x];
    }
    u8x8.drawTile(col + i, row, 1, tile);
  }
}
