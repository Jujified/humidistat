#include "SerialProtocol.h"
#include <string.h>

// ---------------------------------------------------------------------------
// Parsing: flat objects only - string keys; number, string, true/false/null
// values. Unknown keys are skipped and key order doesn't matter.
// ---------------------------------------------------------------------------

namespace {

constexpr uint8_t TOKEN_LEN = 20;

struct Fields {
  char cmd[TOKEN_LEN];
  char src[8];
  float kp, ki, kd, value;
  long seg, n, rem, cyc;
  bool start, relay;
};

const char *skipWs(const char *p) {
  while (*p == ' ' || *p == '\t') p++;
  return p;
}

// Reads a quoted string into out (truncated). Returns the position after
// the closing quote, or nullptr if malformed.
const char *readString(const char *p, char *out, uint8_t len) {
  if (*p != '"') return nullptr;
  p++;
  uint8_t n = 0;
  while (*p && *p != '"') {
    char c = *p++;
    if (c == '\\' && *p) c = *p++;
    if (n < len - 1) out[n++] = c;
  }
  out[n] = '\0';
  return (*p == '"') ? p + 1 : nullptr;
}

// Decimal number with optional sign, fraction and exponent (as produced
// by JavaScript's JSON.stringify, e.g. 0.30000000000000004 or 1e-7).
const char *readNumber(const char *p, float &f, long &whole) {
  bool neg = (*p == '-');
  if (neg) p++;
  if (*p < '0' || *p > '9') return nullptr;
  uint32_t mant = 0;
  int8_t exp10 = 0;
  bool frac = false;
  whole = 0;
  for (;; p++) {
    if (*p >= '0' && *p <= '9') {
      uint8_t d = *p - '0';
      if (!frac && whole < 100000000L) whole = whole * 10 + d;
      if (mant < 100000000UL) {
        mant = mant * 10 + d;
        if (frac) exp10--;
      } else if (!frac) {
        exp10++;
      }
    } else if (*p == '.' && !frac) {
      frac = true;
    } else {
      break;
    }
  }
  if (*p == 'e' || *p == 'E') {
    p++;
    bool eneg = (*p == '-');
    if (*p == '+' || *p == '-') p++;
    int8_t e = 0;
    while (*p >= '0' && *p <= '9') {
      if (e < 60) e = e * 10 + (*p - '0');
      p++;
    }
    exp10 += eneg ? -e : e;
    if (eneg) whole = 0;
  }
  f = (float)mant;
  for (; exp10 > 0; exp10--) f *= 10.0f;
  for (; exp10 < 0; exp10++) f /= 10.0f;
  if (neg) {
    f = -f;
    whole = -whole;
  }
  return p;
}

bool is(const char *s, const char *progmemName) {
  return strcmp_P(s, progmemName) == 0;
}

void storeNumber(Fields &fl, const char *key, float f, long whole) {
  if (is(key, PSTR("value"))) fl.value = f;
  else if (is(key, PSTR("kp"))) fl.kp = f;
  else if (is(key, PSTR("ki"))) fl.ki = f;
  else if (is(key, PSTR("kd"))) fl.kd = f;
  else if (is(key, PSTR("seg"))) fl.seg = whole;
  else if (is(key, PSTR("n"))) fl.n = whole;
  else if (is(key, PSTR("rem"))) fl.rem = whole;
  else if (is(key, PSTR("cyc"))) fl.cyc = whole;
}

bool tokenize(const char *p, Fields &fl) {
  p = skipWs(p);
  if (*p++ != '{') return false;
  p = skipWs(p);
  if (*p == '}') return true;
  char key[12];
  char str[TOKEN_LEN];
  for (;;) {
    p = readString(skipWs(p), key, sizeof(key));
    if (!p) return false;
    p = skipWs(p);
    if (*p++ != ':') return false;
    p = skipWs(p);
    if (*p == '"') {
      p = readString(p, str, sizeof(str));
      if (!p) return false;
      if (is(key, PSTR("cmd"))) strcpy(fl.cmd, str);
      else if (is(key, PSTR("src"))) strncpy(fl.src, str, sizeof(fl.src) - 1);
    } else if (strncmp_P(p, PSTR("true"), 4) == 0 || strncmp_P(p, PSTR("false"), 5) == 0) {
      bool b = (*p == 't');
      p += b ? 4 : 5;
      if (is(key, PSTR("start"))) fl.start = b;
      else if (is(key, PSTR("relay"))) fl.relay = b;
    } else if (strncmp_P(p, PSTR("null"), 4) == 0) {
      p += 4;
    } else {
      float f;
      long whole;
      p = readNumber(p, f, whole);
      if (!p) return false;
      storeNumber(fl, key, f, whole);
    }
    p = skipWs(p);
    if (*p == ',') {
      p++;
      continue;
    }
    return *p == '}';
  }
}

uint8_t toU8(long v) { return v < 0 ? 0 : (v > 255 ? 255 : (uint8_t)v); }

} // namespace

void SerialProtocol::begin(unsigned long baud) {
  Serial.begin(baud);
  _len = 0;
  _lastMessageMillis = millis();
}

bool SerialProtocol::poll(Command &outCmd) {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\n') {
      _buf[_len] = '\0';
      _len = 0;
      _lastMessageMillis = millis();
      _hasReceived = true;
      outCmd = Command();
      return parseLine(_buf, outCmd);
    } else if (c == '\r') {
      continue;
    } else if (_len < Config::SERIAL_LINE_BUF_LEN - 1) {
      _buf[_len++] = c;
    } else {
      _len = 0;  // line too long: drop it rather than overflow
    }
  }
  return false;
}

bool SerialProtocol::parseLine(const char *line, Command &out) {
  Fields fl;
  memset(&fl, 0, sizeof(fl));
  if (!tokenize(line, fl)) {
    return false;
  }
  const char *cmd = fl.cmd;
  if (is(cmd, PSTR("ping"))) {
    out.type = CMD_PING;
  } else if (is(cmd, PSTR("getConfig"))) {
    out.type = CMD_GET_CONFIG;
  } else if (is(cmd, PSTR("setGains"))) {
    out.type = CMD_SET_GAINS;
  } else if (is(cmd, PSTR("setSetpoint"))) {
    out.type = CMD_SET_SETPOINT;
  } else if (is(cmd, PSTR("setSetpointStream"))) {
    out.type = CMD_SET_SETPOINT_STREAM;
  } else if (is(cmd, PSTR("setOutput"))) {
    out.type = CMD_SET_OUTPUT;
  } else if (is(cmd, PSTR("setRhOffset"))) {
    out.type = CMD_SET_RH_OFFSET;
  } else {
    return false;
  }
  out.kp = fl.kp;
  out.ki = fl.ki;
  out.kd = fl.kd;
  out.value = fl.value;
  out.start = fl.start;
  out.relay = fl.relay;
  out.src = is(fl.src, PSTR("sched")) ? SRC_SCHEDULE
            : is(fl.src, PSTR("tune")) ? SRC_AUTOTUNE
                                       : SRC_FUNCTION;
  out.seg = toU8(fl.seg);
  out.count = toU8(fl.n);
  out.remS = fl.rem < 0 ? 0 : (uint32_t)fl.rem;
  out.cycle = toU8(fl.cyc);
  return true;
}

// ---------------------------------------------------------------------------
// Printing
// ---------------------------------------------------------------------------

namespace {

void open(const __FlashStringHelper *type) {
  Serial.print(F("{\"type\":\""));
  Serial.print(type);
  Serial.print('"');
}

void key(const __FlashStringHelper *k) {
  Serial.print(F(",\""));
  Serial.print(k);
  Serial.print(F("\":"));
}

void close() {
  Serial.print(F("}\n"));
}

// Up to `decimals` places, trailing zeros dropped: 45, 45.5, 1006.53.
void num(float v, uint8_t decimals) {
  if (v != v) {
    Serial.print('0');
    return;
  }
  long scale = 1;
  for (uint8_t i = 0; i < decimals; i++) scale *= 10;
  while (decimals > 0 && fabs(v) * scale > 2.0e9f) {
    decimals--;
    scale /= 10;
  }
  long n = lround(v * scale);
  if (n < 0) {
    Serial.print('-');
    n = -n;
  }
  Serial.print((unsigned long)(n / scale));
  long frac = n % scale;
  if (frac == 0) return;
  while (frac % 10 == 0) {
    frac /= 10;
    decimals--;
  }
  Serial.print('.');
  char digits[6];  // fraction digits, keeping leading zeros (".05")
  for (int8_t i = decimals - 1; i >= 0; i--) {
    digits[i] = (char)('0' + frac % 10);
    frac /= 10;
  }
  digits[decimals] = '\0';
  Serial.print(digits);
}

void kNum(const __FlashStringHelper *k, float v, uint8_t decimals) {
  key(k);
  num(v, decimals);
}

void kUint(const __FlashStringHelper *k, unsigned long v) {
  key(k);
  Serial.print(v);
}

void kBool(const __FlashStringHelper *k, bool b) {
  key(k);
  Serial.print(b ? F("true") : F("false"));
}

void kStr(const __FlashStringHelper *k, const __FlashStringHelper *s) {
  key(k);
  Serial.print('"');
  Serial.print(s);
  Serial.print('"');
}

} // namespace

void SerialProtocol::sendTelemetry(const Telemetry &tm) {
  open(F("telemetry"));
  kUint(F("t"), tm.t);
  kNum(F("rh"), tm.rh, 2);
  kNum(F("setpoint"), tm.setpoint, 2);
  kNum(F("output"), tm.output, 2);
  kBool(F("fault"), tm.fault);
  kStr(F("mode"), tm.mode);
  if (tm.hasTemp) {
    kNum(F("temp"), tm.tempC, 2);
  }
  if (tm.hasPressure) {
    kNum(F("temp2"), tm.bmpTempC, 2);
    kNum(F("pres"), tm.pressureHpa, 2);
  }
  close();
}

void SerialProtocol::sendConfig(float kp, float ki, float kd, float rhOffset,
                                bool aht, bool bmp, bool oled) {
  open(F("config"));
  kStr(F("fw"), F(FIRMWARE_NAME));
  kNum(F("kp"), kp, 4);
  kNum(F("ki"), ki, 4);
  kNum(F("kd"), kd, 4);
  kUint(F("minOnMs"), Config::VALVE_MIN_ON_MS);
  kUint(F("minOffMs"), Config::VALVE_MIN_OFF_MS);
  kUint(F("windowMs"), Config::PWM_WINDOW_MS);
  kNum(F("rhOffset"), rhOffset, 2);
  kBool(F("aht"), aht);
  kBool(F("bmp"), bmp);
  kBool(F("oled"), oled);
  close();
}

void SerialProtocol::sendLocalEvent(const __FlashStringHelper *what, float value,
                                    const __FlashStringHelper *stopped) {
  open(F("local"));
  kStr(F("what"), what);
  kNum(F("value"), value, 2);
  kStr(F("stopped"), stopped);
  close();
}
