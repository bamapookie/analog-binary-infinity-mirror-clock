// abimc_nmea -- pure NMEA 0183 handling for the clock's GPS time source.
//
// No Arduino dependency (host-tested with `pio test -e native`). Provides:
//
//   * NmeaReader: assembles characters into checksum-verified sentences.
//   * parseZda / parseRmc: pull a UTC time label out of the two sentences that
//     carry a full date, with plausibility checks, for abimc::Timekeeper.
//   * parseUtcCorrection / pendingLeapSecond: decode the MediaTek PMTK667
//     reply so a scheduled leap second can be announced to the Timekeeper.
//   * GpsLink: decides when the module needs to be (re)configured, so a GPS
//     that boots slower than the MCU, or reverts to its default baud rate after
//     a power cycle, is recovered without a manual reset.
#ifndef ABIMC_NMEA_H
#define ABIMC_NMEA_H

#include <stddef.h>
#include <stdint.h>

#include <abimc_time.h>

namespace abimc {

// Dates outside this window are treated as "the receiver does not know the
// date yet": MediaTek modules report 1980 or 2080 from a cold start.
const int kMinPlausibleYear = 2025;
const int kMaxPlausibleYear = 2079;

// One complete sentence, split into fields. field(0) is the address, e.g.
// "GNZDA" or "PMTK001".
class NmeaSentence {
 public:
  static const size_t kMaxLength = 127;  // PMTK replies exceed NMEA's 82
  static const uint8_t kMaxFields = 24;

  NmeaSentence() : fieldCount_(0) { text_[0] = '\0'; }

  uint8_t fieldCount() const { return fieldCount_; }
  // Never null: out-of-range fields read as "".
  const char* field(uint8_t index) const;
  // True if the address is a two-letter talker ID followed by `type`
  // (e.g. isType("ZDA") matches both GPZDA and GNZDA).
  bool isType(const char* type) const;
  // True if the address is exactly `address` (for proprietary sentences).
  bool isAddress(const char* address) const;

 private:
  friend class NmeaReader;
  char text_[kMaxLength + 1];
  uint8_t fieldStart_[kMaxFields];
  uint8_t fieldCount_;
};

class NmeaReader {
 public:
  NmeaReader() : length_(0), state_(kIdle), checksum_(0), received_(0), checksumDigits_(0) {}

  // Feed one received character. Returns true when it completes a sentence
  // whose checksum verifies; sentence() is then valid until the next feed().
  // Sentences without a checksum, with a bad one, or too long are dropped.
  bool feed(char c);
  const NmeaSentence& sentence() const { return sentence_; }

 private:
  enum State { kIdle, kBody, kChecksum };
  NmeaSentence sentence_;
  size_t length_;
  State state_;
  uint8_t checksum_;
  uint8_t received_;
  uint8_t checksumDigits_;
};

// XOR checksum of an NMEA sentence body (the text between '$' and '*').
uint8_t nmeaChecksum(const char* body);

// Write "$<body>*<checksum>" into out (NUL-terminated, no CR/LF). Returns the
// length written, or 0 if it does not fit in outSize.
size_t formatNmea(const char* body, char* out, size_t outSize);

// A UTC time label taken from a sentence.
struct NmeaTime {
  EpochSeconds utcMinute;  // start of the minute
  uint8_t second;          // 0-59, or 60 during an inserted leap second
  uint16_t millis;         // fractional part of the fix time
  bool fixValid;           // RMC status 'A'; always true for ZDA (it has no status)
};

// Each returns false if the sentence is of another type, has empty or
// malformed time/date fields, or carries an implausible date.
bool parseZda(const NmeaSentence& sentence, NmeaTime* out);
bool parseRmc(const NmeaSentence& sentence, NmeaTime* out);

// The GPS navigation message's UTC parameters, as relayed by the MediaTek
// "$PMTK001,667,3,A0,A1,dtLS,Tot,WNt,WNLSF,DN,dtLSF" reply to "$PMTK667".
struct UtcCorrection {
  int16_t leapSeconds;        // dtLS: GPS - UTC now
  int16_t leapWeek;           // WNLSF: GPS week of the leap event (8 bit)
  int16_t leapDay;            // DN: day of that week, 1 = Sunday; event at end of day
  int16_t leapSecondsAfter;   // dtLSF: GPS - UTC after the event
};

// Returns false unless the sentence is a PMTK667 reply with data available.
bool parseUtcCorrection(const NmeaSentence& sentence, UtcCorrection* out);

// If the correction announces a leap second still to come, compute what
// Timekeeper::setPendingLeap() needs and return true.
//
// Deliberately conservative: UTC only steps at the end of June or December, so
// the event is taken to be the next such boundary after `nowUtc`, and it is
// accepted only if the receiver's day-of-week and (truncated) week number both
// agree with that date. A stale announcement of a leap second already in the
// past therefore never matches.
bool pendingLeapSecond(const UtcCorrection& correction, EpochSeconds nowUtc, EpochSeconds* effectiveUtc,
                       int8_t* delta);

// ---------------------------------------------------------------------------
// Link supervision
// ---------------------------------------------------------------------------

class GpsLink {
 public:
  enum Action {
    kNone,
    // Nothing intelligible has arrived (ever, or for kTimeoutMillis). The
    // module may still be booting, or
    // may be back at its power-on baud rate: tell it (at the default baud) to
    // switch to ours, return to our baud rate, then send the configuration.
    kRecover,
    // Sentences arrive but no time sentence has for kTimeoutMillis: resend the
    // configuration.
    kConfigure,
    // Time to ask for the leap-second data again.
    kQueryLeap
  };

  // The clock asks for one report every 10 s, so the link is only considered
  // lost after missing two of them.
  static const uint32_t kTimeoutMillis = 25000;
  static const uint32_t kRecoverRetryMillis = 2000;
  static const uint32_t kConfirmDelayMillis = 1000;   // recover -> repeat configuration
  static const uint32_t kConfigureRetryMillis = 15000;
  static const uint32_t kLeapQueryMillis = 10UL * 60UL * 1000UL;

  GpsLink();

  // Call onSentence() for every checksum-valid sentence, and onTimeSentence()
  // additionally for every ZDA or RMC one (whether or not its date was
  // plausible: before the first fix it will not be, and resending the
  // configuration would not help).
  void onSentence(uint32_t nowMillis);
  void onTimeSentence(uint32_t nowMillis);

  // Call every loop; perform the returned action (at most one per call).
  Action poll(uint32_t nowMillis);

  bool healthy(uint32_t nowMillis) const;

 private:
  bool everHeard_;
  bool everTimed_;
  bool everActed_;
  bool everQueried_;
  bool confirmPending_;
  uint32_t lastSentenceMillis_;
  uint32_t lastTimeMillis_;
  uint32_t lastActionMillis_;
  uint32_t lastQueryMillis_;
};

}  // namespace abimc

#endif  // ABIMC_NMEA_H
