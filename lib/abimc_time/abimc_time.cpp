#include "abimc_time.h"

namespace abimc {

int64_t floorDiv(int64_t a, int64_t d) {
  int64_t q = a / d;
  if ((a % d != 0) && ((a < 0) != (d < 0))) {
    q--;
  }
  return q;
}

int64_t floorMod(int64_t a, int64_t d) {
  return a - floorDiv(a, d) * d;
}

// Howard Hinnant's days_from_civil / civil_from_days algorithms.
int64_t daysFromCivil(int year, int month, int day) {
  int64_t y = year;
  y -= month <= 2;
  const int64_t era = floorDiv(y, 400);
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

void civilFromDays(int64_t days, int* year, int* month, int* day) {
  days += 719468;
  const int64_t era = floorDiv(days, 146097);
  const int64_t doe = days - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  const int d = (int)(doy - (153 * mp + 2) / 5 + 1);
  const int m = (int)(mp < 10 ? mp + 3 : mp - 9);
  *year = (int)(yoe + era * 400 + (m <= 2));
  *month = m;
  *day = d;
}

static int daysInMonth(int year, int month) {
  static const uint8_t kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month == 2) {
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return leap ? 29 : 28;
  }
  return kDays[month - 1];
}

bool isValidCivil(int year, int month, int day, int hour, int minute, int second) {
  if (month < 1 || month > 12 || day < 1 || day > daysInMonth(year, month)) {
    return false;
  }
  return hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59 && second >= 0 && second <= 59;
}

EpochSeconds toEpoch(const CivilTime& civil) {
  return daysFromCivil(civil.year, civil.month, civil.day) * 86400 + civil.hour * 3600L + civil.minute * 60 +
         civil.second;
}

CivilTime fromEpoch(EpochSeconds epoch) {
  const int64_t days = floorDiv(epoch, 86400);
  const int32_t secondOfDay = (int32_t)(epoch - days * 86400);
  int year, month, day;
  civilFromDays(days, &year, &month, &day);
  CivilTime civil;
  civil.year = (int16_t)year;
  civil.month = (uint8_t)month;
  civil.day = (uint8_t)day;
  civil.hour = (uint8_t)(secondOfDay / 3600);
  civil.minute = (uint8_t)(secondOfDay / 60 % 60);
  civil.second = (uint8_t)(secondOfDay % 60);
  civil.weekday = (uint8_t)floorMod(days + 4, 7);  // 1970-01-01 was a Thursday
  return civil;
}

// ---------------------------------------------------------------------------
// Time zones
// ---------------------------------------------------------------------------

TimeZone fixedZone(int offsetMinutes) {
  TimeZone zone = TimeZone();
  zone.standardOffsetMinutes = (int16_t)offsetMinutes;
  zone.daylightOffsetMinutes = (int16_t)offsetMinutes;
  zone.observesDaylight = false;
  return zone;
}

TimeZone usZone(int standardOffsetMinutes) {
  TimeZone zone = fixedZone(standardOffsetMinutes);
  zone.daylightOffsetMinutes = (int16_t)(standardOffsetMinutes + 60);
  zone.observesDaylight = true;
  const ChangeRule start = {2, 0, 3, 2};  // second Sunday of March, 02:00
  const ChangeRule end = {1, 0, 11, 2};   // first Sunday of November, 02:00
  zone.daylightStart = start;
  zone.daylightEnd = end;
  return zone;
}

TimeZone euZone(int standardOffsetMinutes) {
  TimeZone zone = fixedZone(standardOffsetMinutes);
  zone.daylightOffsetMinutes = (int16_t)(standardOffsetMinutes + 60);
  zone.observesDaylight = true;
  // The EU changes at 01:00 UTC everywhere, i.e. at local standard time
  // 01:00 + offset in spring, and one hour later by the (daylight) wall clock
  // in autumn. (Whole-hour offsets only, like every zone that uses the rule.)
  const int springHour = 1 + standardOffsetMinutes / 60;
  const ChangeRule start = {0, 0, 3, (int8_t)springHour};       // last Sunday of March
  const ChangeRule end = {0, 0, 10, (int8_t)(springHour + 1)};  // last Sunday of October
  zone.daylightStart = start;
  zone.daylightEnd = end;
  return zone;
}

EpochSeconds changeInstant(const ChangeRule& rule, int year, int offsetBeforeMinutes) {
  int64_t day;
  if (rule.week == 0) {
    // Last <weekday> of the month: step back from the first day of the next month.
    int nextYear = year, nextMonth = rule.month + 1;
    if (nextMonth > 12) {
      nextMonth = 1;
      nextYear++;
    }
    const int64_t firstOfNext = daysFromCivil(nextYear, nextMonth, 1);
    const int weekdayOfFirst = (int)floorMod(firstOfNext + 4, 7);
    day = firstOfNext - 1 - floorMod(weekdayOfFirst - 1 - rule.weekday, 7);
  } else {
    const int64_t first = daysFromCivil(year, rule.month, 1);
    const int weekdayOfFirst = (int)floorMod(first + 4, 7);
    day = first + floorMod(rule.weekday - weekdayOfFirst, 7) + 7 * (rule.week - 1);
  }
  return day * 86400 + rule.hour * 3600L - offsetBeforeMinutes * 60L;
}

int offsetMinutesAt(const TimeZone& zone, EpochSeconds utc) {
  if (!zone.observesDaylight) {
    return zone.standardOffsetMinutes;
  }
  // The year is taken from local standard time; the change rules never sit
  // close enough to New Year for the distinction to matter.
  const int year = fromEpoch(utc + zone.standardOffsetMinutes * 60L).year;
  const EpochSeconds start = changeInstant(zone.daylightStart, year, zone.standardOffsetMinutes);
  const EpochSeconds end = changeInstant(zone.daylightEnd, year, zone.daylightOffsetMinutes);
  bool daylight;
  if (start < end) {
    daylight = utc >= start && utc < end;  // northern hemisphere
  } else {
    daylight = !(utc >= end && utc < start);  // southern hemisphere
  }
  return daylight ? zone.daylightOffsetMinutes : zone.standardOffsetMinutes;
}

// ---------------------------------------------------------------------------
// Timekeeper
// ---------------------------------------------------------------------------

uint32_t pacedMillisOfDay(const TimeSnapshot& snapshot, int offsetMinutes) {
  const int64_t localMinute = snapshot.utcMinute + offsetMinutes * 60L;
  const uint32_t secondOfDay = (uint32_t)floorMod(localMinute, 86400);
  const uint32_t length = snapshot.secondsInMinute ? snapshot.secondsInMinute : 60;
  uint32_t paced = (uint32_t)((uint64_t)snapshot.millisIntoMinute * 60 / length);
  if (paced > 59999) {
    paced = 59999;
  }
  return secondOfDay * 1000 + paced;
}

Timekeeper::Timekeeper()
    : valid_(false),
      ppsSeen_(false),
      tickOnEdge_(false),
      utcMinute_(0),
      second_(0),
      tickMillis_(0),
      lastPpsMillis_(0),
      lastHeardMillis_(0),
      holdoverMillis_(kDefaultHoldoverMillis),
      leapEffective_(0),
      leapDelta_(0) {}

uint8_t Timekeeper::secondsInMinute(EpochSeconds utcMinute) const {
  if (leapDelta_ != 0 && utcMinute == leapEffective_ - 60) {
    return (uint8_t)(60 + leapDelta_);
  }
  return 60;
}

void Timekeeper::setPendingLeap(EpochSeconds effectiveUtc, int8_t delta) {
  if (delta > 1 || delta < -1) {
    return;  // UTC has only ever stepped by one second at a time
  }
  leapEffective_ = effectiveUtc;
  leapDelta_ = delta;
}

void Timekeeper::advanceSeconds(uint32_t seconds) {
  tickMillis_ += seconds * 1000;
  // Step to the end of the current minute first (it may be a leap minute),
  // then cover any remaining whole minutes one at a time. This only loops when
  // ticks were missed, and maintain() keeps the backlog short.
  while (seconds > 0) {
    const uint32_t remaining = (uint32_t)secondsInMinute(utcMinute_) - second_;
    if (seconds < remaining) {
      second_ = (uint8_t)(second_ + seconds);
      return;
    }
    seconds -= remaining;
    utcMinute_ += 60;
    second_ = 0;
    if (leapDelta_ != 0 && utcMinute_ >= leapEffective_) {
      leapDelta_ = 0;  // the leap second is now in the past
    }
  }
}

void Timekeeper::onPps(uint32_t nowMillis) {
  lastPpsMillis_ = nowMillis;
  lastHeardMillis_ = nowMillis;
  ppsSeen_ = true;
  if (!valid_) {
    return;
  }
  // Snap the start of the second to this edge.
  const uint32_t elapsed = nowMillis - tickMillis_;
  uint32_t seconds;
  if (tickOnEdge_) {
    // The last tick was an edge too: round to the nearest second, which
    // absorbs the drift of the MCU oscillator and steps over missed edges. An
    // edge that rounds to zero is a glitch or a duplicate and is ignored.
    seconds = (elapsed + 500) / 1000;
    if (seconds == 0) {
      return;
    }
  } else {
    // The last tick was pinned to a label's arrival, which is some unknown
    // fraction of a second after the second it named began. This edge is
    // therefore the start of the next whole second, however soon it comes.
    seconds = (elapsed + 999) / 1000;
    if (seconds == 0) {
      seconds = 1;
    }
  }
  advanceSeconds(seconds);
  tickMillis_ = nowMillis;
  tickOnEdge_ = true;
}

bool Timekeeper::onTimeLabel(EpochSeconds utcMinute, uint8_t second, uint32_t nowMillis, uint32_t labelAgeMillis) {
  if (floorMod(utcMinute, 60) != 0 || second > 60) {
    return false;
  }
  lastHeardMillis_ = nowMillis;

  // The instant the label describes: the last PPS edge if it is fresh,
  // otherwise our best guess from when the label was produced.
  uint32_t reference = nowMillis - labelAgeMillis;
  const bool onEdge = ppsSeen_ && (uint32_t)(nowMillis - lastPpsMillis_) < kPpsFreshMillis;
  if (onEdge) {
    reference = lastPpsMillis_;
  }

  if (valid_) {
    // Where do we think we were at the reference instant?
    const TimeSnapshot was = snapshot(reference);
    const uint32_t ourSecond = (was.millisIntoMinute + 500) / 1000;
    EpochSeconds ourMinute = was.utcMinute;
    uint32_t ourSecondInMinute = ourSecond;
    if (ourSecond >= was.secondsInMinute) {
      ourMinute += 60;
      ourSecondInMinute = 0;
    }
    if (ourMinute == utcMinute && ourSecondInMinute == second) {
      return false;  // already in agreement
    }
    // A source that cannot say "60" repeats :59 or jumps to :00 during an
    // inserted leap second. Trust our own count through that second rather
    // than stepping back and forth.
    if (was.secondsInMinute == 61 && ourMinute == was.utcMinute && ourSecondInMinute == 60 &&
        ((utcMinute == ourMinute && second == 59) || (utcMinute == ourMinute + 60 && second == 0))) {
      return false;
    }
  }

  utcMinute_ = utcMinute;
  second_ = second;
  tickMillis_ = reference;
  tickOnEdge_ = onEdge;
  if (second_ >= secondsInMinute(utcMinute_)) {
    // e.g. a label of :59 in a 59-second minute, or :60 with no leap announced:
    // roll it into the next minute.
    const uint8_t extra = (uint8_t)(second_ - secondsInMinute(utcMinute_));
    utcMinute_ += 60;
    second_ = extra;
  }
  valid_ = true;
  return true;
}

void Timekeeper::maintain(uint32_t nowMillis) {
  if (!valid_) {
    return;
  }
  if ((uint32_t)(nowMillis - lastHeardMillis_) > holdoverMillis_) {
    valid_ = false;
    return;
  }
  // No PPS for a while: keep the tick within a couple of seconds of now so the
  // 32-bit millisecond arithmetic never gets near wrapping.
  const uint32_t elapsed = nowMillis - tickMillis_;
  if (elapsed >= 2000 && elapsed < 0x80000000UL) {
    advanceSeconds(elapsed / 1000 - 1);
  }
}

TimeSnapshot Timekeeper::snapshot(uint32_t nowMillis) const {
  TimeSnapshot result;
  result.valid = valid_;
  result.utcMinute = utcMinute_;
  result.secondsInMinute = secondsInMinute(utcMinute_);
  result.millisIntoMinute = 0;
  if (!valid_) {
    // Nothing to compute, and the tick may be arbitrarily stale: do not walk
    // forward from it (this runs with interrupts masked).
    return result;
  }
  uint32_t elapsed = nowMillis - tickMillis_;
  if (elapsed >= 0x80000000UL) {
    elapsed = 0;  // asked about an instant just before the last tick
  }
  uint64_t millisIntoMinute = (uint64_t)second_ * 1000 + elapsed;
  // Free-run across minute boundaries if no tick has rolled us over yet.
  while (millisIntoMinute >= (uint64_t)result.secondsInMinute * 1000) {
    millisIntoMinute -= (uint64_t)result.secondsInMinute * 1000;
    result.utcMinute += 60;
    result.secondsInMinute = (leapDelta_ != 0 && result.utcMinute >= leapEffective_)
                                 ? (uint8_t)60
                                 : secondsInMinute(result.utcMinute);
  }
  result.millisIntoMinute = (uint32_t)millisIntoMinute;
  return result;
}

}  // namespace abimc
