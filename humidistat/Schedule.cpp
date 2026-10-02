#include "Schedule.h"

static float clampRh(float rh) {
  if (rh < 0.0f) {
    return 0.0f;
  }
  if (rh > 100.0f) {
    return 100.0f;
  }
  return rh;
}

Schedule::Schedule()
  : _count(0), _phase(SCHEDULE_IDLE),
    _passes(1), _fromRh(0.0f), _hasEndRh(false), _endRh(0.0f),
    _seg(0), _pass(0), _segElapsedS(0), _elapsedS(0), _carryMs(0),
    _lastUpdateMs(0), _currentRh(0.0f) {}

void Schedule::clear() {
  _phase = SCHEDULE_IDLE;
  _count = 0;
  _seg = 0;
}

bool Schedule::setSegment(uint8_t index, uint32_t durationS, float rh, bool ramp) {
  if (_phase == SCHEDULE_RUNNING) {
    return false;
  }
  if (index >= Config::SCHEDULE_MAX_SEGMENTS || index > _count) {
    return false;
  }
  if (durationS == 0 || durationS > Config::SCHEDULE_MAX_SEGMENT_S) {
    return false;
  }

  _segments[index].durationS = durationS;
  _segments[index].rh = clampRh(rh);
  _segments[index].ramp = ramp;
  if (index == _count) {
    _count++;
  }
  return true;
}

bool Schedule::start(uint16_t passes, float fromRh, bool hasEndRh, float endRh,
                      uint32_t offsetS, unsigned long nowMs) {
  if (_count == 0) {
    return false;
  }

  _passes = passes;
  _fromRh = clampRh(fromRh);
  _hasEndRh = hasEndRh;
  _endRh = clampRh(endRh);

  _seg = 0;
  _pass = 0;
  _segElapsedS = 0;
  _elapsedS = 0;
  _carryMs = 0;
  _lastUpdateMs = nowMs;
  _phase = SCHEDULE_RUNNING;

  if (offsetS > 0) {
    // Skip whole passes arithmetically so a large offset into a short,
    // repeating schedule doesn't have to be walked interval by interval.
    uint32_t total = totalDurationS();
    _pass = offsetS / total;
    _elapsedS = _pass * total;
    if (_passes != 0 && _pass >= _passes) {
      finish();
    } else {
      advance(offsetS % total);
    }
  }

  if (_phase == SCHEDULE_RUNNING) {
    _currentRh = valueNow();
  }
  return true;
}

float Schedule::update(unsigned long nowMs) {
  if (_phase != SCHEDULE_RUNNING) {
    return _currentRh;
  }

  // Unsigned subtraction keeps this correct across the millis() rollover.
  _carryMs += (uint32_t)(nowMs - _lastUpdateMs);
  _lastUpdateMs = nowMs;
  if (_carryMs >= 1000UL) {
    uint32_t wholeS = _carryMs / 1000UL;
    _carryMs -= wholeS * 1000UL;
    advance(wholeS);
  }

  if (_phase == SCHEDULE_RUNNING) {
    _currentRh = valueNow();
  }
  return _currentRh;
}

void Schedule::stop() {
  if (_phase == SCHEDULE_RUNNING) {
    _phase = SCHEDULE_IDLE;
  }
}

uint32_t Schedule::remainingInSegmentS() const {
  if (_phase != SCHEDULE_RUNNING) {
    return 0;
  }
  return _segments[_seg].durationS - _segElapsedS;
}

uint32_t Schedule::totalDurationS() const {
  uint32_t total = 0;
  for (uint8_t i = 0; i < _count; i++) {
    total += _segments[i].durationS;
  }
  return total;
}

void Schedule::advance(uint32_t seconds) {
  _elapsedS += seconds;
  _segElapsedS += seconds;

  // setSegment() rejects zero-length intervals, so every iteration consumes
  // time and this terminates.
  while (_segElapsedS >= _segments[_seg].durationS) {
    _segElapsedS -= _segments[_seg].durationS;
    _seg++;
    if (_seg >= _count) {
      _seg = 0;
      _pass++;
      if (_passes != 0 && _pass >= _passes) {
        finish();
        return;
      }
    }
  }
}

void Schedule::finish() {
  _phase = SCHEDULE_DONE;
  _seg = _count - 1;
  _segElapsedS = 0;
  _carryMs = 0;
  if (_passes != 0) {
    _pass = _passes - 1;
  }
  _currentRh = _hasEndRh ? _endRh : _segments[_count - 1].rh;
}

float Schedule::valueNow() const {
  const ScheduleSegment &seg = _segments[_seg];
  if (!seg.ramp) {
    return seg.rh;
  }

  float from;
  if (_seg > 0) {
    from = _segments[_seg - 1].rh;
  } else if (_pass > 0) {
    from = _segments[_count - 1].rh;
  } else {
    from = _fromRh;
  }

  float fraction = ((float)_segElapsedS + (float)_carryMs / 1000.0f) /
                   (float)seg.durationS;
  if (fraction > 1.0f) {
    fraction = 1.0f;
  }
  return from + (seg.rh - from) * fraction;
}
