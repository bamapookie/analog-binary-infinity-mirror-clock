// Host-side unit tests for abimc_nmea. Run with: pio test -e native
#include <unity.h>

#include <string.h>

#include <abimc_nmea.h>

using namespace abimc;

void setUp(void) {}
void tearDown(void) {}

// Feed a whole string; returns how many sentences completed. The last
// completed sentence stays available in the reader.
static int feedAll(NmeaReader& reader, const char* text) {
  int completed = 0;
  for (; *text; text++) {
    if (reader.feed(*text)) {
      completed++;
    }
  }
  return completed;
}

// Build "$body*CS\r\n" and feed it.
static bool feedBody(NmeaReader& reader, const char* body) {
  char buffer[160];
  TEST_ASSERT_TRUE(formatNmea(body, buffer, sizeof(buffer) - 2) > 0);
  strcat(buffer, "\r\n");
  return feedAll(reader, buffer) == 1;
}

// --- framing ----------------------------------------------------------------

void test_checksum_matches_known_commands(void) {
  // Known-good sentences from lib/xa1110 and lib/mtk33x9.
  TEST_ASSERT_EQUAL_INT(0x35, nmeaChecksum("PMTK667"));
  TEST_ASSERT_EQUAL_INT(0x1F, nmeaChecksum("PMTK251,115200"));
  TEST_ASSERT_EQUAL_INT(0x2F, nmeaChecksum("PMTK220,10000"));
  char out[32];
  TEST_ASSERT_EQUAL_INT(11, (int)formatNmea("PMTK667", out, sizeof(out)));
  TEST_ASSERT_EQUAL_STRING("$PMTK667*35", out);
  TEST_ASSERT_EQUAL_INT(0, (int)formatNmea("PMTK667", out, 11));  // no room for the NUL
}

void test_reader_splits_fields(void) {
  NmeaReader reader;
  TEST_ASSERT_EQUAL_INT(1, feedAll(reader, "$GNZDA,123519.000,28,11,2026,,*49\r\n"));
  const NmeaSentence& s = reader.sentence();
  TEST_ASSERT_EQUAL_INT(7, s.fieldCount());
  TEST_ASSERT_EQUAL_STRING("GNZDA", s.field(0));
  TEST_ASSERT_EQUAL_STRING("123519.000", s.field(1));
  TEST_ASSERT_EQUAL_STRING("2026", s.field(4));
  TEST_ASSERT_EQUAL_STRING("", s.field(5));
  TEST_ASSERT_EQUAL_STRING("", s.field(6));
  TEST_ASSERT_EQUAL_STRING("", s.field(7));  // out of range
  TEST_ASSERT_TRUE(s.isType("ZDA"));
  TEST_ASSERT_FALSE(s.isType("RMC"));
  TEST_ASSERT_FALSE(s.isType("NZDA"));
  TEST_ASSERT_TRUE(s.isAddress("GNZDA"));
}

void test_reader_rejects_bad_checksum_and_recovers(void) {
  NmeaReader reader;
  TEST_ASSERT_EQUAL_INT(0, feedAll(reader, "$GNZDA,123519.000,28,11,2026,,*48\r\n"));
  TEST_ASSERT_EQUAL_INT(0, feedAll(reader, "$GNZDA,123519.000,28,11,2026,,\r\n"));  // no checksum
  TEST_ASSERT_EQUAL_INT(0, feedAll(reader, "$GNZDA,123519.000,28,11,2026,,*4\r\n"));  // short checksum
  TEST_ASSERT_EQUAL_INT(0, feedAll(reader, "$GNZDA,123519.000,28,11,2026,,*ZZ\r\n"));
  TEST_ASSERT_EQUAL_INT(0, feedAll(reader, "*49\r\n"));  // checksum with no sentence
  // Line noise, then a truncated sentence running straight into a good one.
  TEST_ASSERT_EQUAL_INT(1, feedAll(reader, "\xff\x01 garbage,*$GNZD$GNZDA,123519.000,28,11,2026,,*49\r\n"));
  TEST_ASSERT_EQUAL_STRING("GNZDA", reader.sentence().field(0));
}

void test_reader_drops_overlong_sentence(void) {
  NmeaReader reader;
  TEST_ASSERT_FALSE(reader.feed('$'));
  for (int i = 0; i < 400; i++) {
    TEST_ASSERT_FALSE(reader.feed('A'));
  }
  TEST_ASSERT_EQUAL_INT(0, feedAll(reader, "*00\r\n"));
  TEST_ASSERT_TRUE(feedBody(reader, "GPZDA,000000.000,01,01,2026,,"));
}

void test_reader_accepts_maximum_length_and_many_fields(void) {
  NmeaReader reader;
  char body[NmeaSentence::kMaxLength + 1];
  memset(body, ',', NmeaSentence::kMaxLength);  // 127 commas = 128 fields
  body[NmeaSentence::kMaxLength] = '\0';
  body[0] = 'X';
  char framed[NmeaSentence::kMaxLength + 8];
  TEST_ASSERT_TRUE(formatNmea(body, framed, sizeof(framed)) > 0);
  TEST_ASSERT_EQUAL_INT(1, feedAll(reader, framed));
  TEST_ASSERT_EQUAL_INT(NmeaSentence::kMaxFields, reader.sentence().fieldCount());
  TEST_ASSERT_EQUAL_STRING("X", reader.sentence().field(0));
  TEST_ASSERT_EQUAL_STRING("", reader.sentence().field(NmeaSentence::kMaxFields - 1));
}

// --- time sentences ---------------------------------------------------------

static const EpochSeconds k20261128_1235 = 1795869300LL;  // 2026-11-28T12:35:00Z

void test_parse_zda(void) {
  NmeaReader reader;
  NmeaTime t;
  TEST_ASSERT_TRUE(feedBody(reader, "GNZDA,123519.250,28,11,2026,,"));
  TEST_ASSERT_TRUE(parseZda(reader.sentence(), &t));
  TEST_ASSERT_EQUAL_INT64(k20261128_1235, t.utcMinute);
  TEST_ASSERT_EQUAL_INT(19, t.second);
  TEST_ASSERT_EQUAL_INT(250, t.millis);
  TEST_ASSERT_TRUE(t.fixValid);
  TEST_ASSERT_FALSE(parseRmc(reader.sentence(), &t));
  // GP talker, no fractional seconds, zone fields filled in.
  TEST_ASSERT_TRUE(feedBody(reader, "GPZDA,123500,28,11,2026,00,00"));
  TEST_ASSERT_TRUE(parseZda(reader.sentence(), &t));
  TEST_ASSERT_EQUAL_INT64(k20261128_1235, t.utcMinute);
  TEST_ASSERT_EQUAL_INT(0, t.second);
  TEST_ASSERT_EQUAL_INT(0, t.millis);
}

void test_parse_zda_leap_second(void) {
  NmeaReader reader;
  NmeaTime t;
  TEST_ASSERT_TRUE(feedBody(reader, "GNZDA,235960.000,31,12,2028,,"));
  TEST_ASSERT_TRUE(parseZda(reader.sentence(), &t));
  TEST_ASSERT_EQUAL_INT(60, t.second);
  TEST_ASSERT_EQUAL_INT64(daysFromCivil(2028, 12, 31) * 86400 + 23 * 3600 + 59 * 60, t.utcMinute);
}

void test_parse_zda_rejects_bad_input(void) {
  NmeaReader reader;
  NmeaTime t;
  const char* bad[] = {
      "GNZDA,,,,,,",                     // receiver has no time yet
      "GNZDA,123519.000,06,01,1980,,",   // cold-start date
      "GNZDA,123519.000,05,01,2080,,",   // the other cold-start date
      "GNZDA,123519.000,30,02,2026,,",   // no such day
      "GNZDA,123519.000,28,13,2026,,",   // no such month
      "GNZDA,243519.000,28,11,2026,,",   // hour 24
      "GNZDA,126019.000,28,11,2026,,",   // minute 60
      "GNZDA,123561.000,28,11,2026,,",   // second 61
      "GNZDA,1235,28,11,2026,,",         // truncated time
      "GNZDA,12351x.000,28,11,2026,,",   // junk in the time
      "GNZDA,123519.0x0,28,11,2026,,",   // junk in the fraction
      "GNZDA,123519000,28,11,2026,,",    // missing decimal point
      "GNZDA,123519.000,2x,11,2026,,",   // junk in the date
      "GNZDA,123519.000,28,11",          // too few fields
  };
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    TEST_ASSERT_TRUE(feedBody(reader, bad[i]));
    TEST_ASSERT_FALSE(parseZda(reader.sentence(), &t));
  }
}

void test_parse_rmc(void) {
  NmeaReader reader;
  NmeaTime t;
  TEST_ASSERT_TRUE(feedBody(reader, "GNRMC,123519.000,A,4807.038,N,01131.000,E,0.02,84.4,281126,,,A"));
  TEST_ASSERT_TRUE(parseRmc(reader.sentence(), &t));
  TEST_ASSERT_EQUAL_INT64(k20261128_1235, t.utcMinute);
  TEST_ASSERT_EQUAL_INT(19, t.second);
  TEST_ASSERT_TRUE(t.fixValid);
  TEST_ASSERT_FALSE(parseZda(reader.sentence(), &t));
  // No fix yet: time may still be usable (battery-backed RTC) but is flagged.
  TEST_ASSERT_TRUE(feedBody(reader, "GPRMC,123519.000,V,,,,,0.00,0.00,281126,,,N"));
  TEST_ASSERT_TRUE(parseRmc(reader.sentence(), &t));
  TEST_ASSERT_FALSE(t.fixValid);
}

void test_parse_rmc_rejects_bad_input(void) {
  NmeaReader reader;
  NmeaTime t;
  const char* bad[] = {
      "GPRMC,000012.800,V,,,,,0.00,0.00,060180,,,N",  // cold start: 1980
      "GPRMC,000012.800,V,,,,,0.00,0.00,050180,,",    // "80" would read as 2080
      "GPRMC,123519.000,A,,,,,0.00,0.00,2811,,,A",    // truncated date
      "GPRMC,123519.000,A,,,,,0.00,0.00,28112x,,,A",  // junk in the date
      "GPRMC,123519.000,A,,,,,0.00,0.00,311126,,,A",  // 31 November
      "GPRMC,,V,,,,,,,,,,N",                          // nothing known
      "GPRMC,123519.000,A,4807.038,N",                // too few fields
  };
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    TEST_ASSERT_TRUE(feedBody(reader, bad[i]));
    TEST_ASSERT_FALSE(parseRmc(reader.sentence(), &t));
  }
}

// --- leap seconds -----------------------------------------------------------

void test_parse_utc_correction(void) {
  NmeaReader reader;
  UtcCorrection c;
  // Example from the MediaTek documentation (checksum as documented).
  TEST_ASSERT_EQUAL_INT(1, feedAll(reader, "$PMTK001,667,3,0,0,16,507904,237,237,3,17*0A\r\n"));
  TEST_ASSERT_TRUE(parseUtcCorrection(reader.sentence(), &c));
  TEST_ASSERT_EQUAL_INT(16, c.leapSeconds);
  TEST_ASSERT_EQUAL_INT(237, c.leapWeek);
  TEST_ASSERT_EQUAL_INT(3, c.leapDay);
  TEST_ASSERT_EQUAL_INT(17, c.leapSecondsAfter);
  // "Not available yet", "unsupported", other acknowledgements, junk.
  TEST_ASSERT_EQUAL_INT(1, feedAll(reader, "$PMTK001,667,2*36\r\n"));
  TEST_ASSERT_FALSE(parseUtcCorrection(reader.sentence(), &c));
  TEST_ASSERT_TRUE(feedBody(reader, "PMTK001,667,1"));
  TEST_ASSERT_FALSE(parseUtcCorrection(reader.sentence(), &c));
  TEST_ASSERT_TRUE(feedBody(reader, "PMTK001,314,3,0,0,16,507904,237,237,3,17"));
  TEST_ASSERT_FALSE(parseUtcCorrection(reader.sentence(), &c));
  TEST_ASSERT_TRUE(feedBody(reader, "PMTK001,667,3,0,0,x,507904,237,237,3,17"));
  TEST_ASSERT_FALSE(parseUtcCorrection(reader.sentence(), &c));
  TEST_ASSERT_TRUE(feedBody(reader, "PMTK001,667,3,0,0,16,507904,237,237,9,17"));
  TEST_ASSERT_FALSE(parseUtcCorrection(reader.sentence(), &c));
  TEST_ASSERT_TRUE(feedBody(reader, "PMTK001,667,3,0,0,16,507904,237,237,3,"));
  TEST_ASSERT_FALSE(parseUtcCorrection(reader.sentence(), &c));
}

static EpochSeconds day(int y, int m, int d) {
  return daysFromCivil(y, m, d) * 86400;
}

void test_pending_leap_second_matches_history(void) {
  EpochSeconds effective = 0;
  int8_t delta = 0;
  // 31 December 2016 (a Saturday, DN = 7, GPS week 1929 -> 137 mod 256): 17 -> 18.
  UtcCorrection c = {17, 137, 7, 18};
  TEST_ASSERT_TRUE(pendingLeapSecond(c, day(2016, 12, 1), &effective, &delta));
  TEST_ASSERT_EQUAL_INT64(1483228800LL, effective);
  TEST_ASSERT_EQUAL_INT(1, delta);
  // Still pending one second before it happens...
  TEST_ASSERT_TRUE(pendingLeapSecond(c, 1483228799LL, &effective, &delta));
  // ...but afterwards the same (now stale) data must not schedule another.
  TEST_ASSERT_FALSE(pendingLeapSecond(c, 1483228800LL, &effective, &delta));
  TEST_ASSERT_FALSE(pendingLeapSecond(c, day(2017, 3, 1), &effective, &delta));
  TEST_ASSERT_FALSE(pendingLeapSecond(c, day(2026, 11, 28), &effective, &delta));

  // 30 June 2015 (a Tuesday, DN = 3, GPS week 1851 -> 59 mod 256): 16 -> 17.
  UtcCorrection june = {16, 59, 3, 17};
  TEST_ASSERT_TRUE(pendingLeapSecond(june, day(2015, 4, 1), &effective, &delta));
  TEST_ASSERT_EQUAL_INT64(day(2015, 7, 1), effective);
  // Announced more than six months ahead: wait until it is the next boundary.
  TEST_ASSERT_FALSE(pendingLeapSecond(june, day(2014, 12, 1), &effective, &delta));
}

void test_pending_leap_second_rejects_inconsistent_data(void) {
  EpochSeconds effective = 0;
  int8_t delta = 0;
  const EpochSeconds now = day(2016, 12, 1);
  UtcCorrection none = {18, 137, 7, 18};  // dtLS == dtLSF: nothing pending
  TEST_ASSERT_FALSE(pendingLeapSecond(none, now, &effective, &delta));
  UtcCorrection wrongDay = {17, 137, 6, 18};
  TEST_ASSERT_FALSE(pendingLeapSecond(wrongDay, now, &effective, &delta));
  UtcCorrection wrongWeek = {17, 136, 7, 18};
  TEST_ASSERT_FALSE(pendingLeapSecond(wrongWeek, now, &effective, &delta));
  UtcCorrection bigStep = {17, 137, 7, 19};
  TEST_ASSERT_FALSE(pendingLeapSecond(bigStep, now, &effective, &delta));
  UtcCorrection noDay = {17, 137, 0, 18};
  TEST_ASSERT_FALSE(pendingLeapSecond(noDay, now, &effective, &delta));
  // The documentation example's week number (237) matches no real event.
  UtcCorrection documented = {16, 237, 3, 17};
  TEST_ASSERT_FALSE(pendingLeapSecond(documented, day(2015, 4, 1), &effective, &delta));
  // A negative leap second is representable.
  UtcCorrection negative = {18, 137, 7, 17};
  TEST_ASSERT_TRUE(pendingLeapSecond(negative, now, &effective, &delta));
  TEST_ASSERT_EQUAL_INT(-1, delta);
  // Full (untruncated) week numbers are accepted too.
  UtcCorrection fullWeek = {17, 1929, 7, 18};
  TEST_ASSERT_TRUE(pendingLeapSecond(fullWeek, now, &effective, &delta));
}

// --- link supervision -------------------------------------------------------

void test_link_recovers_a_silent_module(void) {
  GpsLink link;
  // Cold power-up: nothing heard, so recover immediately and keep retrying.
  TEST_ASSERT_EQUAL(GpsLink::kRecover, link.poll(0));
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(1));
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(1999));
  TEST_ASSERT_EQUAL(GpsLink::kRecover, link.poll(2000));
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(3000));
  TEST_ASSERT_EQUAL(GpsLink::kRecover, link.poll(4000));
  TEST_ASSERT_FALSE(link.healthy(4000));
}

void test_link_settles_once_time_arrives(void) {
  GpsLink link;
  TEST_ASSERT_EQUAL(GpsLink::kRecover, link.poll(0));
  link.onSentence(500);  // acknowledgements start arriving
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(600));
  // The module is demonstrably listening now: the configuration is repeated
  // once, in case the copy sent right after the baud change was lost.
  TEST_ASSERT_EQUAL(GpsLink::kConfigure, link.poll(1000));
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(1001));
  link.onSentence(2500);
  link.onTimeSentence(2500);
  TEST_ASSERT_TRUE(link.healthy(2600));
  // First healthy poll asks for the leap-second data, then goes quiet.
  TEST_ASSERT_EQUAL(GpsLink::kQueryLeap, link.poll(2600));
  for (uint32_t t = 12500; t < 600000; t += 10000) {
    link.onSentence(t);
    link.onTimeSentence(t);
    TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(t + 1));
    TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(t + 9000));  // quiet between 10 s reports
  }
  link.onSentence(602500);
  link.onTimeSentence(602500);
  TEST_ASSERT_EQUAL(GpsLink::kQueryLeap, link.poll(602600));  // ten minutes on
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(602601));
}

void test_link_repeats_configuration_even_if_default_output_looks_healthy(void) {
  // After the baud change the configuration is lost, and the module starts
  // its default 1 Hz output, RMC included. That must not pass for "configured".
  GpsLink link;
  TEST_ASSERT_EQUAL(GpsLink::kRecover, link.poll(0));
  link.onSentence(300);
  link.onTimeSentence(300);
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(400));
  TEST_ASSERT_EQUAL(GpsLink::kConfigure, link.poll(1000));
  link.onSentence(1300);
  link.onTimeSentence(1300);
  TEST_ASSERT_EQUAL(GpsLink::kQueryLeap, link.poll(1400));
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(1500));
}

void test_link_reconfigures_a_module_sending_the_wrong_sentences(void) {
  // MCU reset with the module already running but (somehow) unconfigured:
  // sentences arrive, none of them time sentences.
  GpsLink link;
  link.onSentence(0);
  TEST_ASSERT_EQUAL(GpsLink::kConfigure, link.poll(10));
  for (uint32_t t = 1000; t < 15000; t += 1000) {
    link.onSentence(t);
    TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(t + 10));
  }
  link.onSentence(15000);
  TEST_ASSERT_EQUAL(GpsLink::kConfigure, link.poll(15010));
  link.onTimeSentence(16000);
  link.onSentence(16000);
  TEST_ASSERT_EQUAL(GpsLink::kQueryLeap, link.poll(16010));
}

void test_link_notices_a_module_that_restarts(void) {
  GpsLink link;
  link.onSentence(100);
  link.onTimeSentence(100);
  TEST_ASSERT_EQUAL(GpsLink::kQueryLeap, link.poll(200));
  // With 10 s reporting the module is silent most of the time. That must not
  // look like a dead link while it is still healthy... 
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(9000));
  link.onSentence(10100);
  link.onTimeSentence(10100);
  // ...but once the time sentences stop for good, recover it.
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(35000));
  TEST_ASSERT_EQUAL(GpsLink::kRecover, link.poll(35100));
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(36000));
  TEST_ASSERT_EQUAL(GpsLink::kRecover, link.poll(37100));
  // Back again: the configuration is confirmed, then the leap query repeated
  // because the module lost its state.
  link.onSentence(38000);
  link.onTimeSentence(38000);
  TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(38010));
  TEST_ASSERT_EQUAL(GpsLink::kConfigure, link.poll(38100));
  TEST_ASSERT_EQUAL(GpsLink::kQueryLeap, link.poll(38110));
}

void test_link_survives_millis_wraparound(void) {
  GpsLink link;
  uint32_t now = 0xFFFFFFFFUL - 25000;
  link.onSentence(now);
  link.onTimeSentence(now);
  TEST_ASSERT_EQUAL(GpsLink::kQueryLeap, link.poll(now));
  for (int i = 0; i < 6; i++) {
    now += 10000;  // wraps during the loop
    link.onSentence(now);
    link.onTimeSentence(now);
    TEST_ASSERT_EQUAL(GpsLink::kNone, link.poll(now + 5));
    TEST_ASSERT_TRUE(link.healthy(now + 5));
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_checksum_matches_known_commands);
  RUN_TEST(test_reader_splits_fields);
  RUN_TEST(test_reader_rejects_bad_checksum_and_recovers);
  RUN_TEST(test_reader_drops_overlong_sentence);
  RUN_TEST(test_reader_accepts_maximum_length_and_many_fields);
  RUN_TEST(test_parse_zda);
  RUN_TEST(test_parse_zda_leap_second);
  RUN_TEST(test_parse_zda_rejects_bad_input);
  RUN_TEST(test_parse_rmc);
  RUN_TEST(test_parse_rmc_rejects_bad_input);
  RUN_TEST(test_parse_utc_correction);
  RUN_TEST(test_pending_leap_second_matches_history);
  RUN_TEST(test_pending_leap_second_rejects_inconsistent_data);
  RUN_TEST(test_link_recovers_a_silent_module);
  RUN_TEST(test_link_settles_once_time_arrives);
  RUN_TEST(test_link_repeats_configuration_even_if_default_output_looks_healthy);
  RUN_TEST(test_link_reconfigures_a_module_sending_the_wrong_sentences);
  RUN_TEST(test_link_notices_a_module_that_restarts);
  RUN_TEST(test_link_survives_millis_wraparound);
  return UNITY_END();
}
