// Host-side unit tests for abimc_time. Run with: pio test -e native
#include <unity.h>

#include <abimc_time.h>

using namespace abimc;

void setUp(void) {}
void tearDown(void) {}

static EpochSeconds utc(int y, int mo, int d, int h = 0, int mi = 0, int s = 0) {
  CivilTime c = CivilTime();
  c.year = (int16_t)y;
  c.month = (uint8_t)mo;
  c.day = (uint8_t)d;
  c.hour = (uint8_t)h;
  c.minute = (uint8_t)mi;
  c.second = (uint8_t)s;
  return toEpoch(c);
}

// --- civil calendar ---------------------------------------------------------

void test_floor_div_and_mod(void) {
  TEST_ASSERT_EQUAL_INT64(-1, floorDiv(-1, 60));
  TEST_ASSERT_EQUAL_INT64(59, floorMod(-1, 60));
  TEST_ASSERT_EQUAL_INT64(-2, floorDiv(-120, 60));
  TEST_ASSERT_EQUAL_INT64(0, floorMod(-120, 60));
  TEST_ASSERT_EQUAL_INT64(2, floorDiv(125, 60));
  TEST_ASSERT_EQUAL_INT64(5, floorMod(125, 60));
}

void test_known_epochs(void) {
  TEST_ASSERT_EQUAL_INT64(0, utc(1970, 1, 1));
  TEST_ASSERT_EQUAL_INT64(946684800LL, utc(2000, 1, 1));
  TEST_ASSERT_EQUAL_INT64(1483228800LL, utc(2017, 1, 1));
  TEST_ASSERT_EQUAL_INT64(315964800LL, utc(1980, 1, 6));  // GPS epoch
  TEST_ASSERT_EQUAL_INT64(-86400, utc(1969, 12, 31));
}

void test_from_epoch_fields_and_weekday(void) {
  CivilTime c = fromEpoch(utc(2026, 11, 28, 13, 45, 7));
  TEST_ASSERT_EQUAL_INT(2026, c.year);
  TEST_ASSERT_EQUAL_INT(11, c.month);
  TEST_ASSERT_EQUAL_INT(28, c.day);
  TEST_ASSERT_EQUAL_INT(13, c.hour);
  TEST_ASSERT_EQUAL_INT(45, c.minute);
  TEST_ASSERT_EQUAL_INT(7, c.second);
  TEST_ASSERT_EQUAL_INT(6, c.weekday);                       // a Saturday
  TEST_ASSERT_EQUAL_INT(4, fromEpoch(0).weekday);            // Thursday
  TEST_ASSERT_EQUAL_INT(6, fromEpoch(946684800LL).weekday);  // Saturday
  TEST_ASSERT_EQUAL_INT(3, fromEpoch(-1).weekday);           // Wednesday 1969-12-31
  TEST_ASSERT_EQUAL_INT(59, fromEpoch(-1).second);
}

void test_civil_round_trip_across_leap_years(void) {
  // Walk every day from 1999 to 2101 (covers the 2000 leap year and the 2100
  // non-leap year) and check the round trip and that days are consecutive.
  int64_t expected = daysFromCivil(1999, 1, 1);
  for (int y = 1999; y <= 2101; y++) {
    for (int m = 1; m <= 12; m++) {
      for (int d = 1; d <= 31; d++) {
        if (!isValidCivil(y, m, d, 0, 0, 0)) {
          continue;
        }
        TEST_ASSERT_EQUAL_INT64(expected, daysFromCivil(y, m, d));
        int yy, mm, dd;
        civilFromDays(expected, &yy, &mm, &dd);
        TEST_ASSERT_TRUE(yy == y && mm == m && dd == d);
        expected++;
      }
    }
  }
}

void test_is_valid_civil(void) {
  TEST_ASSERT_TRUE(isValidCivil(2024, 2, 29, 23, 59, 59));
  TEST_ASSERT_FALSE(isValidCivil(2026, 2, 29, 0, 0, 0));
  TEST_ASSERT_FALSE(isValidCivil(2100, 2, 29, 0, 0, 0));
  TEST_ASSERT_TRUE(isValidCivil(2000, 2, 29, 0, 0, 0));
  TEST_ASSERT_FALSE(isValidCivil(2026, 13, 1, 0, 0, 0));
  TEST_ASSERT_FALSE(isValidCivil(2026, 0, 1, 0, 0, 0));
  TEST_ASSERT_FALSE(isValidCivil(2026, 4, 31, 0, 0, 0));
  TEST_ASSERT_FALSE(isValidCivil(2026, 4, 0, 0, 0, 0));
  TEST_ASSERT_FALSE(isValidCivil(2026, 4, 1, 24, 0, 0));
  TEST_ASSERT_FALSE(isValidCivil(2026, 4, 1, 0, 60, 0));
  TEST_ASSERT_FALSE(isValidCivil(2026, 4, 1, 0, 0, 60));
}

// --- time zones -------------------------------------------------------------

void test_fixed_zone(void) {
  TimeZone z = fixedZone(330);  // India
  TEST_ASSERT_EQUAL_INT(330, offsetMinutesAt(z, utc(2026, 1, 1)));
  TEST_ASSERT_EQUAL_INT(330, offsetMinutesAt(z, utc(2026, 7, 1)));
}

void test_us_eastern_2026(void) {
  TimeZone z = usZone(-300);
  // Starts Sunday 8 March 2026 at 02:00 EST = 07:00 UTC.
  TEST_ASSERT_EQUAL_INT64(utc(2026, 3, 8, 7), changeInstant(z.daylightStart, 2026, -300));
  TEST_ASSERT_EQUAL_INT(-300, offsetMinutesAt(z, utc(2026, 3, 8, 6, 59, 59)));
  TEST_ASSERT_EQUAL_INT(-240, offsetMinutesAt(z, utc(2026, 3, 8, 7, 0, 0)));
  // Ends Sunday 1 November 2026 at 02:00 EDT = 06:00 UTC.
  TEST_ASSERT_EQUAL_INT(-240, offsetMinutesAt(z, utc(2026, 11, 1, 5, 59, 59)));
  TEST_ASSERT_EQUAL_INT(-300, offsetMinutesAt(z, utc(2026, 11, 1, 6, 0, 0)));
  TEST_ASSERT_EQUAL_INT(-300, offsetMinutesAt(z, utc(2026, 12, 31, 23, 59, 59)));
  TEST_ASSERT_EQUAL_INT(-300, offsetMinutesAt(z, utc(2027, 1, 1, 3, 0, 0)));  // still 2026 locally
  TEST_ASSERT_EQUAL_INT(-240, offsetMinutesAt(z, utc(2026, 7, 4)));
}

void test_us_rules_other_years(void) {
  TimeZone z = usZone(-480);  // Pacific
  // 2025: 9 March and 2 November; 2027: 14 March and 7 November.
  TEST_ASSERT_EQUAL_INT64(utc(2025, 3, 9, 10), changeInstant(z.daylightStart, 2025, -480));
  TEST_ASSERT_EQUAL_INT64(utc(2025, 11, 2, 9), changeInstant(z.daylightEnd, 2025, -420));
  TEST_ASSERT_EQUAL_INT64(utc(2027, 3, 14, 10), changeInstant(z.daylightStart, 2027, -480));
  TEST_ASSERT_EQUAL_INT64(utc(2027, 11, 7, 9), changeInstant(z.daylightEnd, 2027, -420));
}

void test_eu_central_2026(void) {
  TimeZone z = euZone(60);
  // Last Sunday of March / October, both at 01:00 UTC.
  TEST_ASSERT_EQUAL_INT(60, offsetMinutesAt(z, utc(2026, 3, 29, 0, 59, 59)));
  TEST_ASSERT_EQUAL_INT(120, offsetMinutesAt(z, utc(2026, 3, 29, 1, 0, 0)));
  TEST_ASSERT_EQUAL_INT(120, offsetMinutesAt(z, utc(2026, 10, 25, 0, 59, 59)));
  TEST_ASSERT_EQUAL_INT(60, offsetMinutesAt(z, utc(2026, 10, 25, 1, 0, 0)));
  // The same instants apply in the UK (offset 0) and Finland (offset +120).
  TEST_ASSERT_EQUAL_INT(60, offsetMinutesAt(euZone(0), utc(2026, 3, 29, 1, 0, 0)));
  TEST_ASSERT_EQUAL_INT(0, offsetMinutesAt(euZone(0), utc(2026, 3, 29, 0, 59, 59)));
  TEST_ASSERT_EQUAL_INT(120, offsetMinutesAt(euZone(120), utc(2026, 10, 25, 1, 0, 0)));
  TEST_ASSERT_EQUAL_INT(180, offsetMinutesAt(euZone(120), utc(2026, 10, 25, 0, 59, 59)));
  // West of Greenwich the rule's local hour goes negative (the Azores, and
  // further for the sake of the arithmetic); the instant is still 01:00 UTC.
  TEST_ASSERT_EQUAL_INT(-60, offsetMinutesAt(euZone(-60), utc(2026, 3, 29, 0, 59, 59)));
  TEST_ASSERT_EQUAL_INT(0, offsetMinutesAt(euZone(-60), utc(2026, 3, 29, 1, 0, 0)));
  TEST_ASSERT_EQUAL_INT(-240, offsetMinutesAt(euZone(-300), utc(2026, 10, 25, 0, 59, 59)));
  TEST_ASSERT_EQUAL_INT(-300, offsetMinutesAt(euZone(-300), utc(2026, 10, 25, 1, 0, 0)));
  TEST_ASSERT_EQUAL_INT(840, offsetMinutesAt(euZone(840), utc(2026, 3, 29, 0, 59, 59)));
  TEST_ASSERT_EQUAL_INT(900, offsetMinutesAt(euZone(840), utc(2026, 3, 29, 1, 0, 0)));
}

void test_last_week_rule_when_month_has_five_sundays(void) {
  // March 2025 has five Sundays (2, 9, 16, 23, 30); the last is the 30th.
  TEST_ASSERT_EQUAL_INT64(utc(2025, 3, 30, 1), changeInstant(euZone(0).daylightStart, 2025, 0));
  // December rule exercises the year wrap when finding "last".
  const ChangeRule lastSatDec = {0, 6, 12, 0};
  TEST_ASSERT_EQUAL_INT64(utc(2026, 12, 26), changeInstant(lastSatDec, 2026, 0));
}

void test_southern_hemisphere_zone(void) {
  // Sydney: daylight starts first Sunday of October 02:00 AEST, ends first
  // Sunday of April 03:00 AEDT.
  TimeZone z = fixedZone(600);
  z.daylightOffsetMinutes = 660;
  z.observesDaylight = true;
  const ChangeRule start = {1, 0, 10, 2};
  const ChangeRule end = {1, 0, 4, 3};
  z.daylightStart = start;
  z.daylightEnd = end;
  TEST_ASSERT_EQUAL_INT(660, offsetMinutesAt(z, utc(2026, 1, 15)));
  TEST_ASSERT_EQUAL_INT(660, offsetMinutesAt(z, utc(2026, 4, 4, 15, 59, 59)));
  TEST_ASSERT_EQUAL_INT(600, offsetMinutesAt(z, utc(2026, 4, 4, 16, 0, 0)));
  TEST_ASSERT_EQUAL_INT(600, offsetMinutesAt(z, utc(2026, 7, 1)));
  TEST_ASSERT_EQUAL_INT(600, offsetMinutesAt(z, utc(2026, 10, 3, 15, 59, 59)));
  TEST_ASSERT_EQUAL_INT(660, offsetMinutesAt(z, utc(2026, 10, 3, 16, 0, 0)));
  TEST_ASSERT_EQUAL_INT(660, offsetMinutesAt(z, utc(2026, 12, 31, 12)));
}

// --- timekeeper -------------------------------------------------------------

static const EpochSeconds kMinute = 1795873500LL;  // some minute boundary

void test_keeper_invalid_until_labelled(void) {
  TEST_ASSERT_EQUAL_INT64(0, kMinute % 60);
  Timekeeper k;
  TEST_ASSERT_FALSE(k.valid());
  k.onPps(1000);
  k.onPps(2000);
  TEST_ASSERT_FALSE(k.snapshot(2500).valid);
}

void test_keeper_label_without_pps_uses_arrival_time(void) {
  Timekeeper k;
  TEST_ASSERT_TRUE(k.onTimeLabel(kMinute, 12, 5000, 40));
  TimeSnapshot s = k.snapshot(5000);
  TEST_ASSERT_TRUE(s.valid);
  TEST_ASSERT_EQUAL_INT64(kMinute, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(12040, s.millisIntoMinute);
  TEST_ASSERT_EQUAL_INT(60, s.secondsInMinute);
}

void test_keeper_label_pins_to_fresh_pps_edge(void) {
  Timekeeper k;
  k.onPps(7000);
  TEST_ASSERT_TRUE(k.onTimeLabel(kMinute, 30, 7350));
  TEST_ASSERT_EQUAL_UINT32(30350, k.snapshot(7350).millisIntoMinute);
  // A stale PPS edge (signal lost) is not used.
  Timekeeper k2;
  k2.onPps(1000);
  k2.onTimeLabel(kMinute, 30, 9000);
  TEST_ASSERT_EQUAL_UINT32(30000, k2.snapshot(9000).millisIntoMinute);
}

void test_keeper_rejects_malformed_labels(void) {
  Timekeeper k;
  TEST_ASSERT_FALSE(k.onTimeLabel(kMinute + 1, 0, 0));
  TEST_ASSERT_FALSE(k.onTimeLabel(kMinute, 61, 0));
  TEST_ASSERT_FALSE(k.valid());
}

void test_keeper_rolls_minutes_on_pps(void) {
  Timekeeper k;
  k.onPps(1000);
  k.onTimeLabel(kMinute, 58, 1200);
  k.onPps(2000);  // :59
  TEST_ASSERT_EQUAL_UINT32(59500, k.snapshot(2500).millisIntoMinute);
  k.onPps(3000);  // next minute :00
  TimeSnapshot s = k.snapshot(3250);
  TEST_ASSERT_EQUAL_INT64(kMinute + 60, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(250, s.millisIntoMinute);
}

void test_keeper_free_runs_without_pps(void) {
  Timekeeper k;
  k.onTimeLabel(kMinute, 0, 0);
  TimeSnapshot s = k.snapshot(60000UL * 3 + 4321);
  TEST_ASSERT_EQUAL_INT64(kMinute + 180, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(4321, s.millisIntoMinute);
  // maintain() must not change what the clock reads.
  for (uint32_t t = 0; t <= 60000UL * 3 + 4321; t += 777) {
    k.maintain(t);
  }
  s = k.snapshot(60000UL * 3 + 4321);
  TEST_ASSERT_EQUAL_INT64(kMinute + 180, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(4321, s.millisIntoMinute);
}

void test_keeper_tracks_pps_despite_oscillator_drift(void) {
  // MCU clock runs 1% fast: PPS edges arrive every 1010 "milliseconds".
  Timekeeper k;
  uint32_t now = 500;
  k.onPps(now);
  k.onTimeLabel(kMinute, 0, now + 100);
  for (int i = 1; i <= 600; i++) {
    now += 1010;
    k.onPps(now);
    TimeSnapshot s = k.snapshot(now);
    TEST_ASSERT_EQUAL_INT64(kMinute + (i / 60) * 60, s.utcMinute);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)(i % 60) * 1000, s.millisIntoMinute);
  }
}

void test_keeper_steps_over_missed_pps_edges(void) {
  Timekeeper k;
  k.onPps(0);
  k.onTimeLabel(kMinute, 57, 100);
  k.onPps(5003);  // four edges missed; this one is 5 s later -> :02 of next minute
  TimeSnapshot s = k.snapshot(5003);
  TEST_ASSERT_EQUAL_INT64(kMinute + 60, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(2000, s.millisIntoMinute);
}

void test_keeper_ignores_pps_glitch(void) {
  Timekeeper k;
  k.onPps(0);
  k.onTimeLabel(kMinute, 10, 100);
  k.onPps(120);  // bounce
  TEST_ASSERT_EQUAL_UINT32(10300, k.snapshot(300).millisIntoMinute);
  k.onPps(1000);
  TEST_ASSERT_EQUAL_UINT32(11000, k.snapshot(1000).millisIntoMinute);
}

void test_keeper_reacquires_pps_after_running_on_labels(void) {
  // No PPS at first: the label for :10 arrives 600 ms into that second and is
  // pinned there. When PPS appears, its first edge (400 ms later) is the start
  // of :11 even though less than half a second has passed on our count.
  Timekeeper k;
  k.onTimeLabel(kMinute, 10, 5600);
  k.onPps(6000);
  TEST_ASSERT_EQUAL_UINT32(11000, k.snapshot(6000).millisIntoMinute);
  k.onPps(7000);
  TEST_ASSERT_EQUAL_UINT32(12000, k.snapshot(7000).millisIntoMinute);
  // From then on edges are rounded as usual, so a bounce is still ignored.
  k.onPps(7050);
  TEST_ASSERT_EQUAL_UINT32(12100, k.snapshot(7100).millisIntoMinute);
  // The same after a long stretch on labels alone, kept tidy by maintain().
  Timekeeper k2;
  k2.onTimeLabel(kMinute, 0, 300);
  for (uint32_t t = 300; t <= 30300; t += 500) {
    k2.maintain(t);
  }
  k2.onPps(31000);  // the true start of :31
  TEST_ASSERT_EQUAL_UINT32(31000, k2.snapshot(31000).millisIntoMinute);
}

void test_keeper_snapshot_is_cheap_and_empty_when_unset(void) {
  // Unset from power-on, and unset again after holdover with a very stale tick:
  // either way the snapshot is just "not valid".
  Timekeeper k;
  TimeSnapshot s = k.snapshot(0xF0000000UL);
  TEST_ASSERT_FALSE(s.valid);
  TEST_ASSERT_EQUAL_UINT32(0, s.millisIntoMinute);
  k.setHoldoverMillis(1000);
  k.onTimeLabel(kMinute, 0, 0);
  k.maintain(2000);
  s = k.snapshot(0x7FFFFFFFUL);
  TEST_ASSERT_FALSE(s.valid);
  TEST_ASSERT_EQUAL_INT64(kMinute, s.utcMinute);
}

void test_keeper_agreeing_label_is_a_no_op(void) {
  Timekeeper k;
  k.onPps(0);
  TEST_ASSERT_TRUE(k.onTimeLabel(kMinute, 10, 300));
  for (uint32_t t = 1000; t <= 10000; t += 1000) {
    k.onPps(t);
  }
  TEST_ASSERT_FALSE(k.onTimeLabel(kMinute, 20, 10250));
  TEST_ASSERT_EQUAL_UINT32(20250, k.snapshot(10250).millisIntoMinute);
}

void test_keeper_agreeing_label_at_minute_boundary(void) {
  Timekeeper k;
  k.onPps(0);
  k.onTimeLabel(kMinute, 59, 100);
  k.onPps(1000);
  TEST_ASSERT_FALSE(k.onTimeLabel(kMinute + 60, 0, 1200));
  // Without PPS, a label landing just before our own rollover still agrees.
  Timekeeper k2;
  k2.onTimeLabel(kMinute, 59, 0);
  TEST_ASSERT_FALSE(k2.onTimeLabel(kMinute + 60, 0, 900));
}

void test_keeper_disagreeing_label_resets_clock(void) {
  Timekeeper k;
  k.onPps(0);
  k.onTimeLabel(kMinute, 10, 100);
  k.onPps(1000);
  TEST_ASSERT_TRUE(k.onTimeLabel(kMinute + 3600, 42, 1300));
  TimeSnapshot s = k.snapshot(1300);
  TEST_ASSERT_EQUAL_INT64(kMinute + 3600, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(42300, s.millisIntoMinute);
}

void test_keeper_inserted_leap_second(void) {
  const EpochSeconds effective = 1483228800LL;  // 2017-01-01T00:00:00Z
  Timekeeper k;
  k.setPendingLeap(effective, 1);
  TEST_ASSERT_EQUAL_INT(61, k.secondsInMinute(effective - 60));
  TEST_ASSERT_EQUAL_INT(60, k.secondsInMinute(effective - 120));
  TEST_ASSERT_EQUAL_INT(60, k.secondsInMinute(effective));

  k.onPps(0);
  k.onTimeLabel(effective - 120, 59, 100);  // 23:58:59
  k.onPps(1000);                            // 23:59:00
  TimeSnapshot s = k.snapshot(1500);
  TEST_ASSERT_EQUAL_INT64(effective - 60, s.utcMinute);
  TEST_ASSERT_EQUAL_INT(61, s.secondsInMinute);
  for (uint32_t t = 2000; t <= 61000; t += 1000) {
    k.onPps(t);  // ... 23:59:60 at t = 61000
  }
  s = k.snapshot(61500);
  TEST_ASSERT_EQUAL_INT64(effective - 60, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(60500, s.millisIntoMinute);
  // A source that says :60 agrees; so does one that repeats :59 or says :00.
  TEST_ASSERT_FALSE(k.onTimeLabel(effective - 60, 60, 61300));
  TEST_ASSERT_FALSE(k.onTimeLabel(effective - 60, 59, 61300));
  TEST_ASSERT_FALSE(k.onTimeLabel(effective, 0, 61300));
  k.onPps(62000);  // 00:00:00
  s = k.snapshot(62000);
  TEST_ASSERT_EQUAL_INT64(effective, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(0, s.millisIntoMinute);
  TEST_ASSERT_EQUAL_INT(60, s.secondsInMinute);
  // Once passed, the leap is forgotten.
  TEST_ASSERT_EQUAL_INT(60, k.secondsInMinute(effective - 60));
  TEST_ASSERT_FALSE(k.onTimeLabel(effective, 0, 62200));
}

void test_keeper_leap_second_label_60_sets_clock(void) {
  const EpochSeconds effective = 1483228800LL;
  Timekeeper k;
  k.setPendingLeap(effective, 1);
  k.onTimeLabel(effective - 60, 60, 0);
  TEST_ASSERT_EQUAL_UINT32(60400, k.snapshot(400).millisIntoMinute);
  // With no leap announced, :60 can only mean the start of the next minute.
  Timekeeper k2;
  k2.onTimeLabel(effective - 60, 60, 0);
  TimeSnapshot s = k2.snapshot(400);
  TEST_ASSERT_EQUAL_INT64(effective, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(400, s.millisIntoMinute);
}

void test_keeper_leap_second_while_free_running(void) {
  const EpochSeconds effective = 1483228800LL;
  Timekeeper k;
  k.setPendingLeap(effective, 1);
  k.onTimeLabel(effective - 60, 0, 0);
  TimeSnapshot s = k.snapshot(60999);
  TEST_ASSERT_EQUAL_INT64(effective - 60, s.utcMinute);
  s = k.snapshot(61000 + 60000 + 5);  // one leap minute + one normal minute
  TEST_ASSERT_EQUAL_INT64(effective + 60, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(5, s.millisIntoMinute);
  TEST_ASSERT_EQUAL_INT(60, s.secondsInMinute);
}

void test_keeper_removed_leap_second(void) {
  const EpochSeconds effective = 1483228800LL;
  Timekeeper k;
  k.setPendingLeap(effective, -1);
  k.onPps(0);
  k.onTimeLabel(effective - 60, 57, 100);
  TEST_ASSERT_EQUAL_INT(59, k.snapshot(100).secondsInMinute);
  k.onPps(1000);  // :58
  k.onPps(2000);  // 00:00:00 -- :59 never happens
  TimeSnapshot s = k.snapshot(2000);
  TEST_ASSERT_EQUAL_INT64(effective, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(0, s.millisIntoMinute);
  // Out-of-range deltas are ignored.
  Timekeeper k2;
  k2.setPendingLeap(effective, 2);
  TEST_ASSERT_EQUAL_INT(60, k2.secondsInMinute(effective - 60));
}

void test_keeper_holdover_timeout(void) {
  Timekeeper k;
  k.setHoldoverMillis(10000);
  k.onTimeLabel(kMinute, 0, 0);
  k.maintain(9000);
  TEST_ASSERT_TRUE(k.valid());
  k.onPps(9500);  // anything heard from the source restarts the timer
  k.maintain(19000);
  TEST_ASSERT_TRUE(k.valid());
  k.maintain(19501);
  TEST_ASSERT_FALSE(k.valid());
  TEST_ASSERT_FALSE(k.snapshot(19501).valid);
  // A new label brings it back.
  k.onTimeLabel(kMinute + 600, 5, 30000);
  TEST_ASSERT_TRUE(k.snapshot(30000).valid);
  TEST_ASSERT_EQUAL_UINT32(5000, k.snapshot(30000).millisIntoMinute);
}

void test_keeper_survives_millis_wraparound(void) {
  Timekeeper k;
  uint32_t now = 0xFFFFFFFFUL - 2500;
  k.onPps(now);
  k.onTimeLabel(kMinute, 0, now + 200);
  for (int i = 1; i <= 10; i++) {
    now += 1000;  // wraps past zero on the third edge
    k.onPps(now);
    k.maintain(now + 10);
  }
  TimeSnapshot s = k.snapshot(now + 250);
  TEST_ASSERT_TRUE(s.valid);
  TEST_ASSERT_EQUAL_INT64(kMinute, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(10250, s.millisIntoMinute);
}

void test_keeper_free_run_with_maintain_over_millis_wrap(void) {
  // No PPS at all for 50 days of 30-second maintain() calls, with labels often
  // enough to stay inside the holdover window.
  Timekeeper k;
  k.onTimeLabel(kMinute, 0, 0);
  uint32_t now = 0;
  const uint32_t step = 30000;
  const uint32_t steps = 50UL * 24 * 3600 / 30;
  for (uint32_t i = 1; i <= steps; i++) {
    now += step;
    k.maintain(now);
    if (i % 100 == 0) {
      TEST_ASSERT_FALSE(k.onTimeLabel(kMinute + (EpochSeconds)i * 30, 0, now));
    }
  }
  TimeSnapshot s = k.snapshot(now);
  TEST_ASSERT_TRUE(s.valid);
  TEST_ASSERT_EQUAL_INT64(kMinute + (EpochSeconds)steps * 30, s.utcMinute);
  TEST_ASSERT_EQUAL_UINT32(0, s.millisIntoMinute);
}

// --- paced local time -------------------------------------------------------

void test_paced_millis_of_day(void) {
  TimeSnapshot s;
  s.valid = true;
  s.utcMinute = utc(2026, 11, 28, 17, 30);
  s.millisIntoMinute = 15250;
  s.secondsInMinute = 60;
  TEST_ASSERT_EQUAL_UINT32((17UL * 3600 + 30 * 60 + 15) * 1000 + 250, pacedMillisOfDay(s, 0));
  TEST_ASSERT_EQUAL_UINT32((12UL * 3600 + 30 * 60 + 15) * 1000 + 250, pacedMillisOfDay(s, -300));
  // Offsets that cross midnight in either direction.
  TEST_ASSERT_EQUAL_UINT32((3UL * 3600 + 15) * 1000 + 250, pacedMillisOfDay(s, 570));
  s.utcMinute = utc(2026, 11, 28, 2, 0);
  TEST_ASSERT_EQUAL_UINT32((21UL * 3600 + 15) * 1000 + 250, pacedMillisOfDay(s, -300));
}

void test_paced_millis_stretches_leap_minute(void) {
  TimeSnapshot s;
  s.valid = true;
  s.utcMinute = utc(2016, 12, 31, 23, 59);
  s.secondsInMinute = 61;
  const uint32_t base = (23UL * 3600 + 59 * 60) * 1000;
  s.millisIntoMinute = 0;
  TEST_ASSERT_EQUAL_UINT32(base, pacedMillisOfDay(s, 0));
  s.millisIntoMinute = 30500;  // half way through the 61 s
  TEST_ASSERT_EQUAL_UINT32(base + 30000, pacedMillisOfDay(s, 0));
  s.millisIntoMinute = 60999;
  TEST_ASSERT_EQUAL_UINT32(base + 59999, pacedMillisOfDay(s, 0));
  // A 59-second minute runs fast instead.
  s.secondsInMinute = 59;
  s.millisIntoMinute = 29500;
  TEST_ASSERT_EQUAL_UINT32(base + 30000, pacedMillisOfDay(s, 0));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_floor_div_and_mod);
  RUN_TEST(test_known_epochs);
  RUN_TEST(test_from_epoch_fields_and_weekday);
  RUN_TEST(test_civil_round_trip_across_leap_years);
  RUN_TEST(test_is_valid_civil);
  RUN_TEST(test_fixed_zone);
  RUN_TEST(test_us_eastern_2026);
  RUN_TEST(test_us_rules_other_years);
  RUN_TEST(test_eu_central_2026);
  RUN_TEST(test_last_week_rule_when_month_has_five_sundays);
  RUN_TEST(test_southern_hemisphere_zone);
  RUN_TEST(test_keeper_invalid_until_labelled);
  RUN_TEST(test_keeper_label_without_pps_uses_arrival_time);
  RUN_TEST(test_keeper_label_pins_to_fresh_pps_edge);
  RUN_TEST(test_keeper_rejects_malformed_labels);
  RUN_TEST(test_keeper_rolls_minutes_on_pps);
  RUN_TEST(test_keeper_free_runs_without_pps);
  RUN_TEST(test_keeper_tracks_pps_despite_oscillator_drift);
  RUN_TEST(test_keeper_steps_over_missed_pps_edges);
  RUN_TEST(test_keeper_ignores_pps_glitch);
  RUN_TEST(test_keeper_reacquires_pps_after_running_on_labels);
  RUN_TEST(test_keeper_snapshot_is_cheap_and_empty_when_unset);
  RUN_TEST(test_keeper_agreeing_label_is_a_no_op);
  RUN_TEST(test_keeper_agreeing_label_at_minute_boundary);
  RUN_TEST(test_keeper_disagreeing_label_resets_clock);
  RUN_TEST(test_keeper_inserted_leap_second);
  RUN_TEST(test_keeper_leap_second_label_60_sets_clock);
  RUN_TEST(test_keeper_leap_second_while_free_running);
  RUN_TEST(test_keeper_removed_leap_second);
  RUN_TEST(test_keeper_holdover_timeout);
  RUN_TEST(test_keeper_survives_millis_wraparound);
  RUN_TEST(test_keeper_free_run_with_maintain_over_millis_wrap);
  RUN_TEST(test_paced_millis_of_day);
  RUN_TEST(test_paced_millis_stretches_leap_minute);
  return UNITY_END();
}
