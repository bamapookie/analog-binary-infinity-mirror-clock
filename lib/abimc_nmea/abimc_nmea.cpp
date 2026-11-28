#include "abimc_nmea.h"

#include <string.h>

namespace abimc {

// ---------------------------------------------------------------------------
// Sentences
// ---------------------------------------------------------------------------

const char* NmeaSentence::field(uint8_t index) const {
  return index < fieldCount_ ? text_ + fieldStart_[index] : "";
}

bool NmeaSentence::isType(const char* type) const {
  const char* address = field(0);
  return strlen(address) == strlen(type) + 2 && strcmp(address + 2, type) == 0;
}

bool NmeaSentence::isAddress(const char* address) const {
  return strcmp(field(0), address) == 0;
}

static int hexValue(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  return -1;
}

bool NmeaReader::feed(char c) {
  if (c == '$') {
    // Start (or restart) a sentence, whatever state we were in.
    state_ = kBody;
    length_ = 0;
    checksum_ = 0;
    sentence_.fieldCount_ = 0;
    return false;
  }
  switch (state_) {
    case kIdle:
      return false;

    case kBody:
      if (c == '*') {
        state_ = kChecksum;
        received_ = 0;
        checksumDigits_ = 0;
        return false;
      }
      if (c == '\r' || c == '\n' || length_ >= NmeaSentence::kMaxLength) {
        state_ = kIdle;  // no checksum, or overlong: drop it
        return false;
      }
      checksum_ ^= (uint8_t)c;
      sentence_.text_[length_++] = c;
      return false;

    case kChecksum: {
      const int value = hexValue(c);
      if (value < 0) {
        state_ = kIdle;
        return false;
      }
      received_ = (uint8_t)((received_ << 4) | value);
      if (++checksumDigits_ < 2) {
        return false;
      }
      state_ = kIdle;
      if (received_ != checksum_ || length_ == 0) {
        return false;
      }
      // Split into fields in place.
      sentence_.text_[length_] = '\0';
      sentence_.fieldCount_ = 0;
      sentence_.fieldStart_[sentence_.fieldCount_++] = 0;
      for (size_t i = 0; i < length_; i++) {
        if (sentence_.text_[i] == ',') {
          sentence_.text_[i] = '\0';
          if (sentence_.fieldCount_ < NmeaSentence::kMaxFields) {
            sentence_.fieldStart_[sentence_.fieldCount_++] = (uint8_t)(i + 1);
          }
        }
      }
      return true;
    }
  }
  return false;
}

uint8_t nmeaChecksum(const char* body) {
  uint8_t checksum = 0;
  for (; *body; body++) {
    checksum ^= (uint8_t)*body;
  }
  return checksum;
}

size_t formatNmea(const char* body, char* out, size_t outSize) {
  static const char kHex[] = "0123456789ABCDEF";
  const size_t bodyLength = strlen(body);
  const size_t total = bodyLength + 4;  // '$' + body + '*' + two hex digits
  if (outSize < total + 1) {
    return 0;
  }
  const uint8_t checksum = nmeaChecksum(body);
  out[0] = '$';
  memcpy(out + 1, body, bodyLength);
  out[bodyLength + 1] = '*';
  out[bodyLength + 2] = kHex[checksum >> 4];
  out[bodyLength + 3] = kHex[checksum & 0x0F];
  out[total] = '\0';
  return total;
}

// ---------------------------------------------------------------------------
// Field parsing
// ---------------------------------------------------------------------------

// Parse exactly `digits` decimal digits at `text`. Returns -1 if any is missing.
static int parseDigits(const char* text, int digits) {
  int value = 0;
  for (int i = 0; i < digits; i++) {
    if (text[i] < '0' || text[i] > '9') {
      return -1;
    }
    value = value * 10 + (text[i] - '0');
  }
  return value;
}

// Parse a whole field as a (possibly negative) decimal integer.
static bool parseInt(const char* text, long* out) {
  bool negative = false;
  if (*text == '-') {
    negative = true;
    text++;
  }
  if (*text == '\0') {
    return false;
  }
  long value = 0;
  for (; *text; text++) {
    if (*text < '0' || *text > '9' || value > 100000000L) {
      return false;
    }
    value = value * 10 + (*text - '0');
  }
  *out = negative ? -value : value;
  return true;
}

// "hhmmss" or "hhmmss.s..." -> fields. Second 60 is allowed here.
static bool parseTimeOfDay(const char* text, int* hour, int* minute, int* second, int* millis) {
  *hour = parseDigits(text, 2);
  *minute = parseDigits(text + (*hour < 0 ? 0 : 2), 2);
  if (*hour < 0 || *minute < 0) {
    return false;
  }
  *second = parseDigits(text + 4, 2);
  if (*second < 0 || *hour > 23 || *minute > 59 || *second > 60) {
    return false;
  }
  *millis = 0;
  const char* rest = text + 6;
  if (*rest == '.') {
    int scale = 100;
    for (rest++; *rest; rest++) {
      if (*rest < '0' || *rest > '9') {
        return false;
      }
      *millis += (*rest - '0') * scale;
      scale /= 10;
    }
  } else if (*rest != '\0') {
    return false;
  }
  return true;
}

static bool makeTime(int year, int month, int day, int hour, int minute, int second, int millis, NmeaTime* out) {
  if (year < kMinPlausibleYear || year > kMaxPlausibleYear || !isValidCivil(year, month, day, hour, minute, 0)) {
    return false;
  }
  out->utcMinute = daysFromCivil(year, month, day) * 86400 + hour * 3600L + minute * 60;
  out->second = (uint8_t)second;
  out->millis = (uint16_t)millis;
  return true;
}

bool parseZda(const NmeaSentence& sentence, NmeaTime* out) {
  // $--ZDA,hhmmss.sss,dd,mm,yyyy,zh,zm
  if (!sentence.isType("ZDA") || sentence.fieldCount() < 5) {
    return false;
  }
  int hour, minute, second, millis;
  long day, month, year;
  if (!parseTimeOfDay(sentence.field(1), &hour, &minute, &second, &millis) || !parseInt(sentence.field(2), &day) ||
      !parseInt(sentence.field(3), &month) || !parseInt(sentence.field(4), &year)) {
    return false;
  }
  out->fixValid = true;
  return makeTime((int)year, (int)month, (int)day, hour, minute, second, millis, out);
}

bool parseRmc(const NmeaSentence& sentence, NmeaTime* out) {
  // $--RMC,hhmmss.sss,A,lat,N,lon,E,speed,course,ddmmyy,...
  if (!sentence.isType("RMC") || sentence.fieldCount() < 10) {
    return false;
  }
  int hour, minute, second, millis;
  if (!parseTimeOfDay(sentence.field(1), &hour, &minute, &second, &millis)) {
    return false;
  }
  const char* date = sentence.field(9);
  if (strlen(date) != 6) {
    return false;
  }
  const int day = parseDigits(date, 2);
  const int month = parseDigits(date + 2, 2);
  const int year = parseDigits(date + 4, 2);
  if (day < 0 || month < 0 || year < 0) {
    return false;
  }
  out->fixValid = strcmp(sentence.field(2), "A") == 0;
  return makeTime(2000 + year, month, day, hour, minute, second, millis, out);
}

bool parseUtcCorrection(const NmeaSentence& sentence, UtcCorrection* out) {
  // $PMTK001,667,3,A0,A1,dtLS,Tot,WNt,WNLSF,DN,dtLSF
  if (!sentence.isAddress("PMTK001") || sentence.fieldCount() < 11 || strcmp(sentence.field(1), "667") != 0 ||
      strcmp(sentence.field(2), "3") != 0) {
    return false;
  }
  long leapSeconds, leapWeek, leapDay, leapSecondsAfter;
  if (!parseInt(sentence.field(5), &leapSeconds) || !parseInt(sentence.field(8), &leapWeek) ||
      !parseInt(sentence.field(9), &leapDay) || !parseInt(sentence.field(10), &leapSecondsAfter)) {
    return false;
  }
  if (leapSeconds < -128 || leapSeconds > 127 || leapSecondsAfter < -128 || leapSecondsAfter > 127 || leapWeek < 0 ||
      leapWeek > 32767 || leapDay < 0 || leapDay > 7) {
    return false;
  }
  out->leapSeconds = (int16_t)leapSeconds;
  out->leapWeek = (int16_t)leapWeek;
  out->leapDay = (int16_t)leapDay;
  out->leapSecondsAfter = (int16_t)leapSecondsAfter;
  return true;
}

bool pendingLeapSecond(const UtcCorrection& correction, EpochSeconds nowUtc, EpochSeconds* effectiveUtc,
                       int8_t* delta) {
  static const EpochSeconds kGpsEpoch = 315964800LL;  // 1980-01-06T00:00:00Z
  const int step = correction.leapSecondsAfter - correction.leapSeconds;
  if (step != 1 && step != -1) {
    return false;
  }
  if (correction.leapDay < 1 || correction.leapDay > 7) {
    return false;
  }
  // The next 1 July or 1 January 00:00 UTC strictly after now.
  const CivilTime now = fromEpoch(nowUtc);
  const EpochSeconds july = daysFromCivil(now.year, 7, 1) * 86400;
  const EpochSeconds candidate = nowUtc < july ? july : daysFromCivil(now.year + 1, 1, 1) * 86400;

  // The event falls at the end of day `leapDay` (1 = Sunday) of GPS week
  // `leapWeek`, i.e. at week start + leapDay days.
  const EpochSeconds weekStart = candidate - correction.leapDay * 86400L;
  if (floorMod(weekStart - kGpsEpoch, 604800) != 0) {
    return false;  // day of week does not match the candidate date
  }
  const int64_t week = (weekStart - kGpsEpoch) / 604800;
  if ((week & 0xFF) != (correction.leapWeek & 0xFF)) {
    return false;  // refers to some other (probably past) event
  }
  *effectiveUtc = candidate;
  *delta = (int8_t)step;
  return true;
}

// ---------------------------------------------------------------------------
// Link supervision
// ---------------------------------------------------------------------------

GpsLink::GpsLink()
    : everHeard_(false),
      everTimed_(false),
      everActed_(false),
      everQueried_(false),
      confirmPending_(false),
      lastSentenceMillis_(0),
      lastTimeMillis_(0),
      lastActionMillis_(0),
      lastQueryMillis_(0) {}

void GpsLink::onSentence(uint32_t nowMillis) {
  everHeard_ = true;
  lastSentenceMillis_ = nowMillis;
}

void GpsLink::onTimeSentence(uint32_t nowMillis) {
  everTimed_ = true;
  lastTimeMillis_ = nowMillis;
}

bool GpsLink::healthy(uint32_t nowMillis) const {
  return everTimed_ && (uint32_t)(nowMillis - lastTimeMillis_) < kTimeoutMillis;
}

GpsLink::Action GpsLink::poll(uint32_t nowMillis) {
  const uint32_t sinceAction = nowMillis - lastActionMillis_;
  const bool silent = !everHeard_ || (uint32_t)(nowMillis - lastSentenceMillis_) >= kTimeoutMillis;
  if (silent) {
    if (!everActed_ || sinceAction >= kRecoverRetryMillis) {
      everActed_ = true;
      lastActionMillis_ = nowMillis;
      everQueried_ = false;  // the module probably restarted; ask again once it is back
      confirmPending_ = true;
      return kRecover;
    }
    return kNone;
  }
  if (confirmPending_) {
    // The module answered after a recovery. The configuration that went out
    // straight after the baud change may have been lost while its UART was
    // restarting -- and its default output would still look healthy -- so send
    // it once more now that it is demonstrably listening.
    if (sinceAction >= kConfirmDelayMillis) {
      confirmPending_ = false;
      lastActionMillis_ = nowMillis;
      return kConfigure;
    }
    return kNone;
  }
  if (!healthy(nowMillis)) {
    // Leave a freshly configured module more than one reporting interval to
    // produce a time sentence before nagging it again.
    if (!everActed_ || sinceAction >= kConfigureRetryMillis) {
      everActed_ = true;
      lastActionMillis_ = nowMillis;
      return kConfigure;
    }
    return kNone;
  }
  if (!everQueried_ || (uint32_t)(nowMillis - lastQueryMillis_) >= kLeapQueryMillis) {
    everQueried_ = true;
    lastQueryMillis_ = nowMillis;
    return kQueryLeap;
  }
  return kNone;
}

}  // namespace abimc
