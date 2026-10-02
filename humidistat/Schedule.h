// Schedule.h
//
// Timed setpoint schedule: an ordered list of intervals, each with a
// duration and a target %RH, that the device steps through on its own
// clock. Like PIDController and Autotune it owns no knowledge of serial,
// EEPROM, or the actuator - the caller uploads intervals, starts the run,
// and asks for the current setpoint each control tick.
//
// The schedule runs entirely on the device, so (unlike the browser-driven
// h(t) stream) it needs no heartbeat from the panel and keeps going with
// the tab closed or the laptop asleep. It lives in RAM only: a reset or
// power cycle ends the run. The panel copes with that by re-uploading the
// schedule and restarting it part-way through (see the offsetS argument to
// start()), since it knows the wall-clock time the run began.
//
// Interval shapes:
//   - step (default): hold the interval's %RH for its whole duration.
//   - ramp: move linearly from the previous interval's %RH to this one's
//     over the interval's duration. The first interval of the first pass
//     ramps from the fromRh given to start(); on later passes it ramps
//     from the last interval's %RH.

#ifndef SCHEDULE_H
#define SCHEDULE_H

#include <Arduino.h>
#include "Config.h"

enum SchedulePhase {
  SCHEDULE_IDLE,
  SCHEDULE_RUNNING,
  SCHEDULE_DONE
};

struct ScheduleSegment {
  uint32_t durationS;
  float rh;
  bool ramp;
};

class Schedule {
public:
  Schedule();

  // Stops any run and removes all intervals.
  void clear();

  // Writes interval `index`. index == count() appends; a lower index
  // overwrites in place (so a retried upload line is harmless). Returns
  // false if a run is in progress, the index would leave a gap or exceed
  // Config::SCHEDULE_MAX_SEGMENTS, or the duration is 0 or longer than
  // Config::SCHEDULE_MAX_SEGMENT_S. rh is clamped to 0-100.
  bool setSegment(uint8_t index, uint32_t durationS, float rh, bool ramp);

  uint8_t count() const { return _count; }

  // Begins a run. passes is how many times to go through the whole list
  // (0 = repeat forever). When the last pass ends the schedule holds the
  // last interval's %RH, or endRh if hasEndRh is set. offsetS starts the
  // run that many seconds in (0 = from the beginning); an offset past the
  // end of a finite run completes it immediately. Returns false if no
  // intervals are stored.
  bool start(uint16_t passes, float fromRh, bool hasEndRh, float endRh,
             uint32_t offsetS, unsigned long nowMs);

  // Call every control-loop tick while running. Advances the schedule
  // clock and returns the setpoint to use now. Once the run has finished
  // (or been stopped) it keeps returning the last value.
  float update(unsigned long nowMs);

  // Ends a run early, keeping the stored intervals.
  void stop();

  bool isRunning() const { return _phase == SCHEDULE_RUNNING; }
  bool isDone() const { return _phase == SCHEDULE_DONE; }

  // Progress, for reporting. Segment and pass are 0-based.
  uint8_t currentSegment() const { return _seg; }
  uint32_t remainingInSegmentS() const;
  uint32_t currentPass() const { return _pass; }
  uint16_t passes() const { return _passes; }
  uint32_t elapsedS() const { return _elapsedS; }

private:
  ScheduleSegment _segments[Config::SCHEDULE_MAX_SEGMENTS];
  uint8_t _count;
  SchedulePhase _phase;

  uint16_t _passes;
  float _fromRh;
  bool _hasEndRh;
  float _endRh;

  uint8_t _seg;
  uint32_t _pass;
  uint32_t _segElapsedS;
  uint32_t _elapsedS;       // total since the start of the run, all passes
  uint32_t _carryMs;        // sub-second remainder not yet counted above
  unsigned long _lastUpdateMs;
  float _currentRh;

  uint32_t totalDurationS() const;
  void advance(uint32_t seconds);
  void finish();
  float valueNow() const;
};

#endif // SCHEDULE_H
