// abimc_time -- pure, framework-agnostic timekeeping for the Analog Binary
// Infinity Mirror Clock.
//
// No Arduino dependency: everything here builds and unit-tests on a host with
// `pio test -e native`. Three pieces:
//
//   * Civil-calendar helpers (epoch seconds <-> year/month/day/...).
//   * TimeZone: a fixed UTC offset plus an optional pair of daylight-saving
//     change rules, evaluated for any year.
//   * Timekeeper: a leap-second-aware, sub-second UTC clock disciplined by a
//     1 PPS edge and labelled by whatever time source is available (GPS NMEA
//     today; NTP/RTC later). It free-runs on the MCU's millisecond counter when
//     the PPS or the labels go away.
#ifndef ABIMC_TIME_H
#define ABIMC_TIME_H

#include <stdint.h>

namespace abimc {

// Seconds since 1970-01-01T00:00:00Z, POSIX style: every day is 86400 seconds,
// so an inserted leap second 23:59:60 has no value of its own. The Timekeeper
// represents it as "second 60 of the minute starting at 23:59:00".
typedef int64_t EpochSeconds;

struct CivilTime {
  int16_t year;     // e.g. 2026
  uint8_t month;    // 1-12
  uint8_t day;      // 1-31
  uint8_t hour;     // 0-23
  uint8_t minute;   // 0-59
  uint8_t second;   // 0-59
  uint8_t weekday;  // 0 = Sunday ... 6 = Saturday (output only)
};

// Floor division / positive modulo for signed values (d > 0).
int64_t floorDiv(int64_t a, int64_t d);
int64_t floorMod(int64_t a, int64_t d);

// Days since 1970-01-01 for a proleptic Gregorian date, and the inverse.
int64_t daysFromCivil(int year, int month, int day);
void civilFromDays(int64_t days, int* year, int* month, int* day);

// True if the fields name a real calendar date and a time of day in range
// (second 60 is rejected; leap seconds are handled by the Timekeeper).
bool isValidCivil(int year, int month, int day, int hour, int minute, int second);

// Conversions. toEpoch() ignores CivilTime::weekday.
EpochSeconds toEpoch(const CivilTime& civil);
CivilTime fromEpoch(EpochSeconds epoch);

// ---------------------------------------------------------------------------
// Time zones
// ---------------------------------------------------------------------------

// "The <week> <weekday> of <month> at <hour>:00 local time". Mirrors the rule
// shape of the Arduino Timezone library this replaces.
struct ChangeRule {
  uint8_t week;     // 1-4 = first..fourth, 0 = last
  uint8_t weekday;  // 0 = Sunday ... 6 = Saturday
  uint8_t month;    // 1-12
  int8_t hour;      // local time in effect just before the change; normally 0-23,
                    // but may run outside that for rules pinned to a UTC instant
};

struct TimeZone {
  int16_t standardOffsetMinutes;  // local standard time minus UTC
  int16_t daylightOffsetMinutes;  // local daylight time minus UTC
  bool observesDaylight;          // false: the rules below are ignored
  ChangeRule daylightStart;       // standard -> daylight
  ChangeRule daylightEnd;         // daylight -> standard
};

// A fixed-offset zone with no daylight saving.
TimeZone fixedZone(int offsetMinutes);
// Zones following the current United States / European Union change rules.
TimeZone usZone(int standardOffsetMinutes);
TimeZone euZone(int standardOffsetMinutes);

// UTC instant at which `rule` fires in `year`, given the offset in effect just
// before the change.
EpochSeconds changeInstant(const ChangeRule& rule, int year, int offsetBeforeMinutes);

// Offset from UTC, in minutes, in effect at the given UTC instant. Handles both
// northern (start < end within a year) and southern hemisphere rule pairs.
int offsetMinutesAt(const TimeZone& zone, EpochSeconds utc);

// ---------------------------------------------------------------------------
// Timekeeper
// ---------------------------------------------------------------------------

// What the display needs to know about "now".
struct TimeSnapshot {
  bool valid;                // false until the first time label arrives
  EpochSeconds utcMinute;    // start of the current UTC minute
  uint32_t millisIntoMinute; // 0 .. secondsInMinute * 1000 - 1
  uint8_t secondsInMinute;   // 60 normally; 61 / 59 in a leap-second minute
};

// Local wall-clock position of a snapshot, "paced" so that every minute spans
// exactly 60000 units regardless of leap seconds: in a 61-second minute the
// value advances 60/61 as fast, so hands driven from it still land exactly on
// the minute boundary. Range 0 .. 86399999.
uint32_t pacedMillisOfDay(const TimeSnapshot& snapshot, int offsetMinutes);

class Timekeeper {
 public:
  // If nothing (neither a PPS edge nor a time label) is heard from the time
  // source for this long, the clock declares itself invalid again and the
  // display goes back to the no-signal flash.
  static const uint32_t kDefaultHoldoverMillis = 6UL * 60UL * 60UL * 1000UL;

  // A PPS edge is trusted as "the start of the second the next label names"
  // only if it is at most this old when the label arrives.
  static const uint32_t kPpsFreshMillis = 1000;

  Timekeeper();

  void setHoldoverMillis(uint32_t holdoverMillis) { holdoverMillis_ = holdoverMillis; }

  // Call on every PPS rising edge with the current millisecond counter. Cheap
  // and allocation free, so it may be called straight from an interrupt
  // handler -- but then every other member must be called with that interrupt
  // masked.
  void onPps(uint32_t nowMillis);

  // Call when the time source labels the current second: `utcMinute` is the
  // start of the minute (a multiple of 60) and `second` is 0-59, or 60 during
  // an inserted leap second. If a fresh PPS edge was seen the label is pinned
  // to that edge; otherwise it is pinned to `nowMillis - labelAgeMillis`.
  // Returns true if the clock had to be (re)set, false if it already agreed.
  bool onTimeLabel(EpochSeconds utcMinute, uint8_t second, uint32_t nowMillis,
                   uint32_t labelAgeMillis = 0);

  // Announce a leap second: `effectiveUtc` is the POSIX time of the 00:00:00
  // that follows it (so the minute starting at effectiveUtc - 60 is 61 seconds
  // long for delta = +1, or 59 for delta = -1). delta = 0 clears it.
  void setPendingLeap(EpochSeconds effectiveUtc, int8_t delta);

  // Housekeeping; call regularly (every loop is fine). Keeps the internal
  // counters normalised so the 32-bit millisecond counter may wrap, and applies
  // the holdover timeout.
  void maintain(uint32_t nowMillis);

  // Current time. Does not modify the keeper.
  TimeSnapshot snapshot(uint32_t nowMillis) const;

  bool valid() const { return valid_; }
  // Number of seconds in the UTC minute starting at `utcMinute`.
  uint8_t secondsInMinute(EpochSeconds utcMinute) const;

 private:
  void advanceSeconds(uint32_t seconds);

  bool valid_;
  bool ppsSeen_;
  bool tickOnEdge_;            // tickMillis_ is a PPS edge, not a label's arrival
  EpochSeconds utcMinute_;     // start of the minute containing the last tick
  uint8_t second_;             // second of that minute at the last tick
  uint32_t tickMillis_;        // millis() at the start of that second
  uint32_t lastPpsMillis_;     // millis() of the most recent PPS edge
  uint32_t lastHeardMillis_;   // millis() of the most recent PPS edge or label
  uint32_t holdoverMillis_;
  EpochSeconds leapEffective_; // see setPendingLeap()
  int8_t leapDelta_;
};

}  // namespace abimc

#endif  // ABIMC_TIME_H
