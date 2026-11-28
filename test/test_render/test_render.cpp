// Host-side unit tests for abimc_render. Run with: pio test -e native
#include <unity.h>

#include <abimc_render.h>

using namespace abimc;

void setUp(void) {}
void tearDown(void) {}

void test_mod_wraps_negatives_into_range(void) {
  TEST_ASSERT_EQUAL_INT64(9, mod(-1, 10));
  TEST_ASSERT_EQUAL_INT64(0, mod(10, 10));
  TEST_ASSERT_EQUAL_INT64(5, mod(25, 10));
  TEST_ASSERT_EQUAL_INT64(7, mod(-3, 10));
}

void test_mod_guards_nonpositive_modulus(void) {
  TEST_ASSERT_EQUAL_INT64(0, mod(5, 0));
  TEST_ASSERT_EQUAL_INT64(0, mod(5, -3));
}

void test_compute_hand_rejects_bad_input(void) {
  HandContribution out[8];
  TEST_ASSERT_EQUAL_INT(0, computeHand(1, 0, /*period=*/0, 10, 0, out));
  TEST_ASSERT_EQUAL_INT(0, computeHand(1, 0, /*period=*/-1, 10, 0, out));
  TEST_ASSERT_EQUAL_INT(0, computeHand(1, 0, 1000, /*pixels=*/0, 0, out));
}

void test_compute_hand_at_period_start(void) {
  // millis == 0 -> the hand sits exactly on pixel 0.
  HandContribution out[8];
  int n = computeHand(/*width=*/1, /*offset=*/0, /*period=*/1000, /*pixels=*/10,
                      /*millis=*/0, out);
  TEST_ASSERT_EQUAL_INT(2, n);
  TEST_ASSERT_EQUAL_INT(0, out[0].index);
  TEST_ASSERT_EQUAL_UINT8(0, out[0].fadeBy);  // leading edge full brightness
  TEST_ASSERT_EQUAL_INT(1, out[1].index);
  // trailing edge fully faded (FRACTIONAL_BRIGHTNESS - 1)
  TEST_ASSERT_EQUAL_UINT8(FRACTIONAL_BRIGHTNESS - 1, out[1].fadeBy);
}

void test_compute_hand_lands_on_whole_pixel(void) {
  // Half a period on a 10-pixel ring -> exactly pixel 5, no fractional fade.
  HandContribution out[8];
  int n = computeHand(1, 0, 1000, 10, 500, out);
  TEST_ASSERT_EQUAL_INT(2, n);
  TEST_ASSERT_EQUAL_INT(5, out[0].index);
  TEST_ASSERT_EQUAL_UINT8(0, out[0].fadeBy);
  TEST_ASSERT_EQUAL_INT(6, out[1].index);
  TEST_ASSERT_EQUAL_UINT8(FRACTIONAL_BRIGHTNESS - 1, out[1].fadeBy);
}

void test_compute_hand_sub_pixel_fade(void) {
  // travel = 502 * (10*255) / 1000 = 1280 sub-pixels = pixel 5 + 5 sub-pixels.
  HandContribution out[8];
  int n = computeHand(1, 0, 1000, 10, 502, out);
  TEST_ASSERT_EQUAL_INT(2, n);
  TEST_ASSERT_EQUAL_INT(5, out[0].index);
  TEST_ASSERT_EQUAL_UINT8(5, out[0].fadeBy);
  TEST_ASSERT_EQUAL_INT(6, out[1].index);
  TEST_ASSERT_EQUAL_UINT8(FRACTIONAL_BRIGHTNESS - 1 - 5, out[1].fadeBy);
}

void test_compute_hand_wraps_around_ring(void) {
  // Near the end of the period the hand straddles pixel 9 -> pixel 0.
  HandContribution out[8];
  int n = computeHand(1, 0, 1000, 10, 999, out);
  TEST_ASSERT_EQUAL_INT(2, n);
  TEST_ASSERT_EQUAL_INT(9, out[0].index);
  TEST_ASSERT_EQUAL_INT(0, out[1].index);  // wrapped back to the start
}

void test_compute_hand_interior_pixels_full_brightness(void) {
  // A wider hand: only the first and last LEDs are faded.
  HandContribution out[8];
  int n = computeHand(/*width=*/3, 0, 1000, 24, 502, out);
  TEST_ASSERT_EQUAL_INT(4, n);
  TEST_ASSERT_EQUAL_UINT8(0, out[1].fadeBy);
  TEST_ASSERT_EQUAL_UINT8(0, out[2].fadeBy);
  TEST_ASSERT_NOT_EQUAL(0, out[0].fadeBy);
  TEST_ASSERT_NOT_EQUAL(0, out[3].fadeBy);
}

void test_compute_hand_negative_offset(void) {
  // A negative offset must still map into a valid pixel range.
  HandContribution out[8];
  int n = computeHand(1, /*offset=*/-255, 1000, 10, 0, out);
  TEST_ASSERT_EQUAL_INT(2, n);
  TEST_ASSERT_TRUE(out[0].index >= 0 && out[0].index < 10);
  TEST_ASSERT_TRUE(out[1].index >= 0 && out[1].index < 10);
}

void test_compute_hand_at_wraps_any_position(void) {
  HandContribution out[8];
  // One pixel before the start of a 10-pixel ring, plus 5 sub-pixels.
  int n = computeHandAt(1, -kSubpixelsPerPixel + 5, 10, out);
  TEST_ASSERT_EQUAL_INT(2, n);
  TEST_ASSERT_EQUAL_INT(9, out[0].index);
  TEST_ASSERT_EQUAL_UINT8(5, out[0].fadeBy);
  TEST_ASSERT_EQUAL_INT(0, out[1].index);
  // Many revolutions ahead lands in the same place.
  n = computeHandAt(1, 7LL * 10 * kSubpixelsPerPixel + 3 * kSubpixelsPerPixel, 10, out);
  TEST_ASSERT_EQUAL_INT(3, out[0].index);
  TEST_ASSERT_EQUAL_UINT8(0, out[0].fadeBy);
  TEST_ASSERT_EQUAL_INT(0, computeHandAt(MAX_HAND_WIDTH + 1, 0, 10, out));
  TEST_ASSERT_EQUAL_INT(0, computeHandAt(-1, 0, 10, out));
}

// --- cyclePhase -------------------------------------------------------------

static const uint64_t kMinuteMs = 60000;
static const uint64_t kHourMs = 3600000;
static const uint64_t kDayMs = 86400000;

// Circular distance between two angles.
static uint32_t turnDistance(Turn a, Turn b) {
  const uint32_t d = a - b;
  return d <= kHalfTurn ? d : (uint32_t)(0u - d);
}

void test_cycle_phase_plain_revolutions(void) {
  // A 4-minute hand in a 60-minute hour: 15 whole revolutions, no catch-up.
  const uint64_t period = 4 * kMinuteMs;
  TEST_ASSERT_EQUAL_UINT32(0, cyclePhase(0, kHourMs, period));
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn / 2, cyclePhase(kMinuteMs, kHourMs, period));
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn, cyclePhase(2 * kMinuteMs, kHourMs, period));
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn, cyclePhase(58 * kMinuteMs, kHourMs, period));
  TEST_ASSERT_EQUAL_UINT32(0, cyclePhase(56 * kMinuteMs, kHourMs, period));
  TEST_ASSERT_EQUAL_UINT32(0, cyclePhase(1234, 0, period));
  TEST_ASSERT_EQUAL_UINT32(0, cyclePhase(1234, kHourMs, 0));
}

void test_cycle_phase_catches_up_after_the_bottom(void) {
  // The 64-minute hand: normal speed for 32 minutes, then the remaining half
  // turn in the 28 minutes that are left.
  const uint64_t period = 64 * kMinuteMs;
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn / 2, cyclePhase(16 * kMinuteMs, kHourMs, period));
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn, cyclePhase(32 * kMinuteMs, kHourMs, period));
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn + kHalfTurn / 2, cyclePhase(46 * kMinuteMs, kHourMs, period));
  // One millisecond before the hour it is a hair short of the top.
  TEST_ASSERT_TRUE(turnDistance(0, cyclePhase(kHourMs - 1, kHourMs, period)) < 4000);
  // The 16-minute hand: three whole turns, then 48-56 normal, 56-60 double speed.
  const uint64_t p16 = 16 * kMinuteMs;
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn / 2, cyclePhase(52 * kMinuteMs, kHourMs, p16));
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn, cyclePhase(56 * kMinuteMs, kHourMs, p16));
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn + kHalfTurn / 2, cyclePhase(58 * kMinuteMs, kHourMs, p16));
}

void test_cycle_phase_cut_off_before_the_bottom_runs_at_normal_speed(void) {
  // The 8-minute hand's last revolution (56-60) only reaches the bottom.
  const uint64_t period = 8 * kMinuteMs;
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn / 2, cyclePhase(58 * kMinuteMs, kHourMs, period));
  TEST_ASSERT_TRUE(turnDistance(kHalfTurn, cyclePhase(kHourMs - 1, kHourMs, period)) < 20000);
}

// For every hand of a family: starts at the top, never moves backwards within
// the cycle, never moves faster than twice its normal speed, and is past the
// bottom (in the second half of its turn) exactly when its bit of the count is
// set.
static void checkFamily(uint64_t unit, uint64_t unitsPerCycle, int hands, uint64_t sampleStep) {
  const uint64_t cycle = unit * unitsPerCycle;
  for (int ring = 0; ring < hands; ring++) {
    const uint64_t period = unit << (ring + 1);
    const uint64_t normalStep = (((uint64_t)1 << 32) * sampleStep) / period;
    TEST_ASSERT_EQUAL_UINT32(0, cyclePhase(0, cycle, period));
    Turn previous = 0;
    int failures = 0;
    for (uint64_t t = sampleStep; t < cycle; t += sampleStep) {
      const Turn phase = cyclePhase(t, cycle, period);
      const uint32_t moved = phase - previous;  // clockwise movement
      if (moved > 2 * normalStep + 2) {
        failures++;
      }
      const bool bit = ((t / unit) >> ring) & 1;
      if (bit != (phase >= kHalfTurn)) {
        failures++;
      }
      previous = phase;
    }
    TEST_ASSERT_EQUAL_INT(0, failures);
  }
}

void test_cycle_phase_minute_hands_read_as_binary(void) {
  checkFamily(kMinuteMs, 60, kMinuteHands, 250);
}

void test_cycle_phase_hour_hands_read_as_binary(void) {
  checkFamily(kHourMs, 24, kHourHands, 10000);
}

void test_cycle_phase_second_hands_read_as_binary(void) {
  checkFamily(1000, 60, kSecondHands, 5);
}

void test_cycle_phase_ends_at_top_or_bottom(void) {
  // At the end of the cycle each hand is either arriving at the top (so the
  // wrap to 0 is seamless) or was cut off at the bottom or earlier.
  struct Case {
    uint64_t unit, units;
    int hands;
  } cases[] = {{kMinuteMs, 60, kMinuteHands}, {kHourMs, 24, kHourHands}, {1000, 60, kSecondHands}};
  for (int c = 0; c < 3; c++) {
    const uint64_t cycle = cases[c].unit * cases[c].units;
    for (int ring = 0; ring < cases[c].hands; ring++) {
      const uint64_t period = cases[c].unit << (ring + 1);
      const uint64_t finalLength = cycle % period;
      const Turn last = cyclePhase(cycle - 1, cycle, period);
      if (finalLength == 0 || finalLength > period / 2) {
        // Seamless: one time unit (at up to double speed) short of the top.
        TEST_ASSERT_TRUE(turnDistance(0, last) <= 2 * (((uint64_t)1 << 32) / period) + 2);
      } else {
        TEST_ASSERT_TRUE(last <= kHalfTurn);  // slew needed; never past the bottom
      }
    }
  }
}

// --- slewing ----------------------------------------------------------------

void test_slew_toward(void) {
  TEST_ASSERT_EQUAL_UINT32(100, slewToward(100, 100, 10));
  TEST_ASSERT_EQUAL_UINT32(110, slewToward(100, 200, 10));    // clockwise
  TEST_ASSERT_EQUAL_UINT32(200, slewToward(100, 200, 100));   // arrives exactly
  TEST_ASSERT_EQUAL_UINT32(200, slewToward(100, 200, 5000));  // never overshoots
  TEST_ASSERT_EQUAL_UINT32(190, slewToward(200, 100, 10));    // a little behind: step back
  TEST_ASSERT_EQUAL_UINT32(100, slewToward(200, 100, 100));
  // Across the top in both directions.
  TEST_ASSERT_EQUAL_UINT32(5, slewToward(0xFFFFFFF0UL, 50, 21));
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFBUL, slewToward(16, 0xFFFFFF00UL, 21));
  // Opposite, or nearly: go clockwise, even when back would be a hair shorter.
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn + 10, slewToward(kHalfTurn, 0, 10));
  TEST_ASSERT_EQUAL_UINT32(10, slewToward(0, kHalfTurn, 10));
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn - 90, slewToward(kHalfTurn - 100, 0, 10));
  // A quarter turn behind or more: clockwise the long way. Just under: back.
  TEST_ASSERT_EQUAL_UINT32(kQuarterTurn + 10, slewToward(kQuarterTurn, 0, 10));
  TEST_ASSERT_EQUAL_UINT32(kQuarterTurn - 11, slewToward(kQuarterTurn - 1, 0, 10));
  // A zero step holds still.
  TEST_ASSERT_EQUAL_UINT32(100, slewToward(100, 200, 0));
}

// --- colour -----------------------------------------------------------------

void test_hue_to_rgb_anchors(void) {
  Rgb c = hueToRgb(0);
  TEST_ASSERT_TRUE(c.r == 255 && c.g == 0 && c.b == 0);
  c = hueToRgb(96);
  TEST_ASSERT_TRUE(c.r == 0 && c.g == 255 && c.b == 0);
  c = hueToRgb(160);
  TEST_ASSERT_TRUE(c.r == 0 && c.g == 0 && c.b == 255);
  c = hueToRgb(64);
  TEST_ASSERT_TRUE(c.r == 171 && c.g == 171 && c.b == 0);
  // Every hue is a lit colour and the wheel is continuous, including the wrap.
  for (int h = 0; h < 256; h++) {
    Rgb a = hueToRgb((uint8_t)h), b = hueToRgb((uint8_t)(h + 1));
    TEST_ASSERT_TRUE(a.r + a.g + a.b >= 250);
    TEST_ASSERT_INT_WITHIN(9, a.r, b.r);
    TEST_ASSERT_INT_WITHIN(9, a.g, b.g);
    TEST_ASSERT_INT_WITHIN(9, a.b, b.b);
  }
}

void test_blend_over(void) {
  const Rgb red = {255, 0, 0};
  const Rgb blue = {0, 0, 255};
  Rgb p = red;
  blendOver(&p, blue, 0);
  TEST_ASSERT_TRUE(p.r == 255 && p.b == 0);
  blendOver(&p, blue, 255);
  TEST_ASSERT_TRUE(p.r == 0 && p.b == 255);
  p = red;
  blendOver(&p, blue, 128);
  TEST_ASSERT_INT_WITHIN(1, 127, p.r);
  TEST_ASSERT_INT_WITHIN(1, 128, p.b);
}

// --- the face ---------------------------------------------------------------

// A pixel buffer with guard bands either side to catch out-of-range writes.
struct Canvas {
  static const int kGuard = 16;
  Rgb storage[504 + 2 * kGuard];
  Canvas() {
    for (int i = 0; i < 504 + 2 * kGuard; i++) {
      storage[i].r = storage[i].g = storage[i].b = 0xA5;
    }
  }
  Rgb* pixels() { return storage + kGuard; }
  bool guardsIntact() const {
    for (int i = 0; i < kGuard; i++) {
      const Rgb& a = storage[i];
      const Rgb& b = storage[504 + kGuard + i];
      if (a.r != 0xA5 || a.g != 0xA5 || a.b != 0xA5 || b.r != 0xA5 || b.g != 0xA5 || b.b != 0xA5) {
        return false;
      }
    }
    return true;
  }
};

static bool lit(const Rgb& c) {
  return c.r || c.g || c.b;
}

static bool same(const Rgb& a, const Rgb& b) {
  return a.r == b.r && a.g == b.g && a.b == b.b;
}

static int litCount(const Face& face, Rgb* pixels, int ring) {
  int count = 0;
  for (int i = face.ringStart(ring); i < face.ringStart(ring + 1); i++) {
    count += lit(pixels[i]);
  }
  return count;
}

static uint32_t timeOfDay(int h, int m, int s, int ms = 0) {
  return (uint32_t)(((h * 60 + m) * 60 + s) * 1000 + ms);
}

void test_face_layout(void) {
  Face face(defaultFaceSpec());
  TEST_ASSERT_EQUAL_INT(504, face.totalPixels());
  TEST_ASSERT_EQUAL_INT(0, face.ringStart(0));
  TEST_ASSERT_EQUAL_INT(144, face.ringStart(1));
  TEST_ASSERT_EQUAL_INT(264, face.ringStart(2));
  TEST_ASSERT_EQUAL_INT(480, face.ringStart(5));
}

void test_face_midnight_all_hands_up(void) {
  Face face(defaultFaceSpec());
  Canvas canvas;
  Rgb* px = canvas.pixels();
  face.snap();
  face.renderTime(0, 0, px);
  TEST_ASSERT_TRUE(canvas.guardsIntact());
  for (int ring = 0; ring < kRings; ring++) {
    const int start = face.ringStart(ring);
    const int n = face.spec().rings[ring].pixels;
    // Minute hand on LED 0 with the colour for this ring (hue 160 + 32 * ring at t = 0).
    TEST_ASSERT_TRUE(same(px[start], hueToRgb((uint8_t)(160 + 32 * ring))));
    if (ring < kHourHands) {
      // Hour hand three wide, showing either side of the minute hand.
      const Rgb hourColor = hueToRgb((uint8_t)(32 * ring));
      TEST_ASSERT_TRUE(same(px[start + 1], hourColor));
      TEST_ASSERT_TRUE(same(px[start + n - 1], hourColor));
      TEST_ASSERT_EQUAL_INT(3, litCount(face, px, ring));
    } else {
      TEST_ASSERT_EQUAL_INT(1, litCount(face, px, ring));
    }
  }
}

void test_face_hand_positions_at_a_known_time(void) {
  // 12:30:00. Minute 30 = 011110b, hour 12 = 01100b.
  Face face(defaultFaceSpec());
  Canvas canvas;
  Rgb* px = canvas.pixels();
  face.snap();
  face.renderTime(timeOfDay(12, 30, 0), 0, px);
  // Minute hands: ring r has period 2^(r+1) minutes.
  TEST_ASSERT_EQUAL_UINT32(0, face.minutePhase(0));                      // 30 mod 2 = 0
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn, face.minutePhase(1));              // 30 mod 4 = 2
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn + kHalfTurn / 2, face.minutePhase(2));  // 6 / 8
  TEST_ASSERT_EQUAL_UINT32(0xE0000000UL, face.minutePhase(3));           // 14 / 16
  TEST_ASSERT_EQUAL_UINT32(0xF0000000UL, face.minutePhase(4));           // 30 / 32
  TEST_ASSERT_EQUAL_UINT32(0x78000000UL, face.minutePhase(5));           // 30 / 64
  // Hour hands at 12.5 hours.
  TEST_ASSERT_EQUAL_UINT32(0x40000000UL, face.hourPhase(0));  // 0.5 / 2
  TEST_ASSERT_EQUAL_UINT32(0x20000000UL, face.hourPhase(1));  // 0.5 / 4
  TEST_ASSERT_EQUAL_UINT32(0x90000000UL, face.hourPhase(2));  // 4.5 / 8
  TEST_ASSERT_EQUAL_UINT32(0xC8000000UL, face.hourPhase(3));  // 12.5 / 16
  TEST_ASSERT_EQUAL_UINT32(0x64000000UL, face.hourPhase(4));  // 12.5 / 32
  // Spot-check the LEDs: ring 1 (120 LEDs) minute hand at the bottom = LED 60;
  // ring 0 (144 LEDs) hour hand a quarter of the way round = LEDs 35-37.
  TEST_ASSERT_TRUE(lit(px[face.ringStart(1) + 60]));
  TEST_ASSERT_TRUE(lit(px[face.ringStart(0) + 35]));
  TEST_ASSERT_TRUE(lit(px[face.ringStart(0) + 36]));
  TEST_ASSERT_TRUE(lit(px[face.ringStart(0) + 37]));
  TEST_ASSERT_FALSE(lit(px[face.ringStart(0) + 34]));
  TEST_ASSERT_FALSE(lit(px[face.ringStart(0) + 38]));
  TEST_ASSERT_TRUE(canvas.guardsIntact());
}

void test_face_minute_hand_stacks_over_hour_hand(void) {
  // 02:01:00 -- on ring 0 the hour hand (2 h period) is 1/120 of a turn past
  // the top (LED 1.2) and the minute hand (2 min period) is at the bottom.
  // 00:00 has them coincident; check that there the minute colour wins
  // outright on its own LED instead of mixing with the hour colour.
  Face face(defaultFaceSpec());
  Canvas canvas;
  Rgb* px = canvas.pixels();
  face.snap();
  face.renderTime(0, 0, px);
  const Rgb minuteColor = hueToRgb(160);
  const Rgb hourColor = hueToRgb(0);
  TEST_ASSERT_TRUE(same(px[0], minuteColor));
  TEST_ASSERT_FALSE(same(px[0], hourColor));
  // Half a pixel on, the minute hand covers LEDs 0 and 1 half each, and the
  // hour colour shows through in proportion.
  face.snap();
  face.renderTime((uint32_t)(kMinuteMs * 2 / 144 / 2), 0, px);  // half a pixel on ring 0
  TEST_ASSERT_TRUE(px[0].r > 100 && px[0].b > 100);
  TEST_ASSERT_TRUE(px[1].r > 100 && px[1].b > 100);
}

void test_face_respects_ring_orientation(void) {
  FaceSpec spec = defaultFaceSpec();
  spec.rings[5].topPixel = 6;
  spec.rings[5].reversed = true;
  spec.rings[4].topPixel = -2;  // i.e. LED 46 of 48
  Face face(spec);
  Canvas canvas;
  Rgb* px = canvas.pixels();
  face.snap();
  face.renderTime(0, 0, px);
  TEST_ASSERT_TRUE(lit(px[face.ringStart(5) + 6]));
  TEST_ASSERT_EQUAL_INT(1, litCount(face, px, 5));
  TEST_ASSERT_TRUE(lit(px[face.ringStart(4) + 46]));
  TEST_ASSERT_EQUAL_INT(3, litCount(face, px, 4));
  // A quarter turn clockwise on the reversed 24-LED ring is six LEDs *down*.
  face.snap();
  face.renderTime(timeOfDay(0, 16, 0), 0, px);  // ring 5 minute hand: 16 / 64
  TEST_ASSERT_TRUE(lit(px[face.ringStart(5) + 0]));
  TEST_ASSERT_EQUAL_INT(1, litCount(face, px, 5));
  TEST_ASSERT_TRUE(canvas.guardsIntact());
}

void test_face_no_signal_flashes_twelve(void) {
  Face face(defaultFaceSpec());
  Canvas canvas;
  Rgb* px = canvas.pixels();
  face.renderNoSignal(12, 0, px);
  TEST_ASSERT_TRUE(canvas.guardsIntact());
  for (int ring = 0; ring < kRings; ring++) {
    const int start = face.ringStart(ring);
    const int n = face.spec().rings[ring].pixels;
    TEST_ASSERT_TRUE(lit(px[start]));  // every minute hand straight up
    if (ring == 2 || ring == 3) {
      // 12 = 01100b: the 4s and 8s hour hands point straight down.
      TEST_ASSERT_TRUE(lit(px[start + n / 2 - 1]));
      TEST_ASSERT_TRUE(lit(px[start + n / 2]));
      TEST_ASSERT_TRUE(lit(px[start + n / 2 + 1]));
      TEST_ASSERT_EQUAL_INT(4, litCount(face, px, ring));
    } else if (ring < kHourHands) {
      TEST_ASSERT_TRUE(lit(px[start + 1]));
      TEST_ASSERT_TRUE(lit(px[start + n - 1]));
      TEST_ASSERT_EQUAL_INT(3, litCount(face, px, ring));
    } else {
      TEST_ASSERT_EQUAL_INT(1, litCount(face, px, ring));
    }
  }
  // Dark for the second half of each 1024 ms.
  face.renderNoSignal(12, 512, px);
  for (int ring = 0; ring < kRings; ring++) {
    TEST_ASSERT_EQUAL_INT(0, litCount(face, px, ring));
  }
  face.renderNoSignal(12, 1024, px);
  TEST_ASSERT_TRUE(lit(px[0]));
  // Five o'clock somewhere: 17 = 10001b.
  face.renderNoSignal(17, 2048, px);
  TEST_ASSERT_TRUE(lit(px[face.ringStart(0) + 72]));
  TEST_ASSERT_TRUE(lit(px[face.ringStart(4) + 24]));
  TEST_ASSERT_FALSE(lit(px[face.ringStart(2) + 48]));
}

void test_face_sweeps_from_flash_to_time_without_jumping(void) {
  Face face(defaultFaceSpec());
  Canvas canvas;
  Rgb* px = canvas.pixels();
  uint32_t now = 0;
  face.renderNoSignal(12, now, px);
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn, face.hourPhase(2));
  const uint32_t maxStep = face.spec().maxHandSpeed * 20;
  uint32_t time = timeOfDay(15, 47, 31);
  bool settled = false;
  for (int frame = 0; frame < 400 && !settled; frame++) {
    Turn before[kMinuteHands + kHourHands];
    for (int r = 0; r < kMinuteHands; r++) {
      before[r] = face.minutePhase(r);
    }
    for (int r = 0; r < kHourHands; r++) {
      before[kMinuteHands + r] = face.hourPhase(r);
    }
    now += 20;
    time += 20;
    face.renderTime(time, now, px);
    settled = true;
    for (int r = 0; r < kMinuteHands; r++) {
      TEST_ASSERT_TRUE(turnDistance(face.minutePhase(r), before[r]) <= maxStep);
      settled = settled && face.minutePhase(r) == Face::minuteTarget(r, time);
    }
    for (int r = 0; r < kHourHands; r++) {
      TEST_ASSERT_TRUE(turnDistance(face.hourPhase(r), before[kMinuteHands + r]) <= maxStep);
      settled = settled && face.hourPhase(r) == Face::hourTarget(r, time);
    }
  }
  TEST_ASSERT_TRUE(settled);        // every hand arrives...
  TEST_ASSERT_TRUE(now <= 4600);    // ...within 3/4 turn at one turn per six seconds
  TEST_ASSERT_TRUE(canvas.guardsIntact());
}

// Run the face through [from, to) of local time at 50 frames a second and
// return the largest movement any hour or minute hand made in one frame.
static uint32_t largestFrameMovement(Face& face, uint32_t from, uint32_t to, Rgb* px) {
  uint32_t now = 1000;
  face.snap();
  face.renderTime(from, now, px);
  uint32_t largest = 0;
  for (uint32_t time = from + 20; time < to; time += 20) {
    Turn before[kMinuteHands + kHourHands];
    for (int r = 0; r < kMinuteHands; r++) {
      before[r] = face.minutePhase(r);
    }
    for (int r = 0; r < kHourHands; r++) {
      before[kMinuteHands + r] = face.hourPhase(r);
    }
    now += 20;
    face.renderTime(time % 86400000UL, now, px);
    for (int r = 0; r < kMinuteHands; r++) {
      const uint32_t moved = turnDistance(face.minutePhase(r), before[r]);
      largest = moved > largest ? moved : largest;
    }
    for (int r = 0; r < kHourHands; r++) {
      const uint32_t moved = turnDistance(face.hourPhase(r), before[kMinuteHands + r]);
      largest = moved > largest ? moved : largest;
    }
  }
  return largest;
}

void test_face_hands_never_jump_across_the_hour_or_midnight(void) {
  Face face(defaultFaceSpec());
  Canvas canvas;
  const uint32_t cap = face.spec().maxHandSpeed * 20;
  // Mid-hour: nothing comes close to the cap (fastest hand: one turn in 120 s).
  const uint32_t cruising = largestFrameMovement(face, timeOfDay(9, 10, 0), timeOfDay(9, 14, 0), canvas.pixels());
  TEST_ASSERT_TRUE(cruising < cap / 10);
  // Across the top of an hour the 8-minute hand has half a turn to make up;
  // across midnight the 16-hour hand does too. Both are held to the cap.
  const uint32_t hourly = largestFrameMovement(face, timeOfDay(9, 59, 50), timeOfDay(10, 0, 10), canvas.pixels());
  TEST_ASSERT_TRUE(hourly <= cap);
  TEST_ASSERT_TRUE(hourly > cap / 2);
  const uint32_t midnight =
      largestFrameMovement(face, timeOfDay(23, 59, 50), timeOfDay(24, 0, 10), canvas.pixels());
  TEST_ASSERT_TRUE(midnight <= cap);
  // Ten seconds after the hour everything has caught up again.
  for (int r = 0; r < kMinuteHands; r++) {
    TEST_ASSERT_EQUAL_UINT32(Face::minuteTarget(r, 9980), face.minutePhase(r));
  }
  for (int r = 0; r < kHourHands; r++) {
    TEST_ASSERT_EQUAL_UINT32(Face::hourTarget(r, 9980), face.hourPhase(r));
  }
  TEST_ASSERT_TRUE(canvas.guardsIntact());
}

void test_face_cut_short_hand_sweeps_clockwise(void) {
  // The 8-minute hand ends the hour a hair short of the bottom and must carry
  // on round to the top, never back the way it came.
  Face face(defaultFaceSpec());
  Canvas canvas;
  uint32_t now = 0;
  face.snap();
  face.renderTime(timeOfDay(4, 59, 59), now, canvas.pixels());
  Turn previous = face.minutePhase(2);
  TEST_ASSERT_TRUE(previous < kHalfTurn && previous > kHalfTurn - kHalfTurn / 100);
  uint32_t travelled = 0;
  for (uint32_t time = timeOfDay(4, 59, 59) + 20; time <= timeOfDay(5, 0, 5); time += 20) {
    now += 20;
    face.renderTime(time, now, canvas.pixels());
    const uint32_t step = face.minutePhase(2) - previous;  // clockwise movement
    TEST_ASSERT_TRUE(step < kHalfTurn / 50);               // forwards, and not far
    travelled += step;
    previous = face.minutePhase(2);
  }
  // Half a turn, plus the five seconds of normal motion after the hour.
  TEST_ASSERT_EQUAL_UINT32(Face::minuteTarget(2, timeOfDay(5, 0, 5)), face.minutePhase(2));
  TEST_ASSERT_TRUE(travelled > kHalfTurn && travelled < kHalfTurn + kHalfTurn / 10);
}

void test_face_seconds_off_draws_no_seconds(void) {
  Face face(defaultFaceSpec());
  Canvas a, b;
  face.snap();
  face.renderTime(timeOfDay(3, 3, 3, 100), 0, a.pixels());
  face.setSecondsMode(kSecondsRipple);
  face.snap();
  face.renderTime(timeOfDay(3, 3, 3, 100), 0, b.pixels());
  int differing = 0;
  for (int i = 0; i < 504; i++) {
    differing += !same(a.pixels()[i], b.pixels()[i]);
  }
  TEST_ASSERT_TRUE(differing > 0);
}

void test_face_seconds_ripple_shows_binary_seconds(void) {
  FaceSpec spec = defaultFaceSpec();
  spec.seconds = kSecondsRipple;
  Face rippling(spec);
  Face plain(defaultFaceSpec());
  Canvas a, b;
  // Second 37 = 100101b: ripples on rings 0, 2 and 5 only. Sample mid-ripple.
  const uint32_t time = timeOfDay(8, 20, 37, 250);
  rippling.snap();
  rippling.renderTime(time, 0, a.pixels());
  plain.snap();
  plain.renderTime(time, 0, b.pixels());
  for (int ring = 0; ring < kRings; ring++) {
    int differing = 0;
    for (int i = plain.ringStart(ring); i < plain.ringStart(ring + 1); i++) {
      differing += !same(a.pixels()[i], b.pixels()[i]);
    }
    const bool expected = (37 >> ring) & 1;
    TEST_ASSERT_TRUE(expected ? differing >= 2 : differing == 0);
  }
  // On ring 5 the two wavefronts are 2.5 LEDs either side of the minute hand
  // (20 min 37.25 s on a 64-minute, 24-LED ring = LED 7.73).
  const Rgb* ring5 = a.pixels() + rippling.ringStart(5);
  TEST_ASSERT_TRUE(lit(ring5[5]) && lit(ring5[10]));
  TEST_ASSERT_FALSE(lit(ring5[3]));
  TEST_ASSERT_FALSE(lit(ring5[12]));
  // The ripple is over after half a second.
  rippling.snap();
  rippling.renderTime(timeOfDay(8, 20, 37, 500), 0, a.pixels());
  plain.snap();
  plain.renderTime(timeOfDay(8, 20, 37, 500), 0, b.pixels());
  for (int i = 0; i < 504; i++) {
    TEST_ASSERT_TRUE(same(a.pixels()[i], b.pixels()[i]));
  }
  TEST_ASSERT_TRUE(a.guardsIntact());
}

void test_face_seconds_hands(void) {
  FaceSpec spec = defaultFaceSpec();
  spec.seconds = kSecondsHands;
  Face face(spec);
  Canvas canvas;
  Rgb* px = canvas.pixels();
  // :45 = 101101b -> second hands: 1/2, 1/4, 5/8, 13/16, 13/32 turn, and the
  // 64 s hand in its catch-up: half way plus (45 - 32) / 28 of the other half.
  face.snap();
  face.renderTime(timeOfDay(1, 0, 45), 0, px);
  TEST_ASSERT_EQUAL_UINT32(kHalfTurn, face.secondPhase(0));
  TEST_ASSERT_EQUAL_UINT32(0x40000000UL, face.secondPhase(1));
  TEST_ASSERT_EQUAL_UINT32(0xA0000000UL, face.secondPhase(2));
  TEST_ASSERT_EQUAL_UINT32(0xD0000000UL, face.secondPhase(3));
  TEST_ASSERT_EQUAL_UINT32(0x68000000UL, face.secondPhase(4));
  TEST_ASSERT_UINT32_WITHIN(2, kHalfTurn + (uint32_t)(((uint64_t)13 << 31) / 28), face.secondPhase(5));
  // Drawn pale: on ring 0 the second hand sits alone at the bottom (LED 72).
  const Rgb c = px[face.ringStart(0) + 72];
  TEST_ASSERT_TRUE(c.r > 100 && c.g > 100 && c.b > 100);
  // Second hands keep up at 50 frames a second, including the fastest (2 s).
  uint32_t now = 0;
  for (uint32_t time = timeOfDay(1, 0, 45); time < timeOfDay(1, 2, 5); time += 20) {
    now += 20;
    face.renderTime(time, now, px);
  }
  for (int r = 0; r < kSecondHands; r++) {
    TEST_ASSERT_EQUAL_UINT32(Face::secondTarget(r, timeOfDay(1, 2, 4, 980)), face.secondPhase(r));
  }
  TEST_ASSERT_TRUE(canvas.guardsIntact());
}

void test_face_never_writes_outside_its_buffer(void) {
  // Sweep a whole day in coarse steps with every seconds mode and awkward ring
  // orientations.
  FaceSpec spec = defaultFaceSpec();
  spec.rings[0].topPixel = 143;
  spec.rings[1].topPixel = -119;
  spec.rings[2].reversed = true;
  spec.rings[3].reversed = true;
  spec.rings[3].topPixel = 71;
  for (int mode = 0; mode < 3; mode++) {
    spec.seconds = (SecondsMode)mode;
    Face face(spec);
    Canvas canvas;
    uint32_t now = 0;
    for (uint32_t time = 0; time < 86400000UL; time += 7919) {
      now += 7919;
      face.renderTime(time, now, canvas.pixels());
    }
    face.renderNoSignal(31, now, canvas.pixels());
    TEST_ASSERT_TRUE(canvas.guardsIntact());
  }
}


int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_mod_wraps_negatives_into_range);
  RUN_TEST(test_mod_guards_nonpositive_modulus);
  RUN_TEST(test_compute_hand_rejects_bad_input);
  RUN_TEST(test_compute_hand_at_period_start);
  RUN_TEST(test_compute_hand_lands_on_whole_pixel);
  RUN_TEST(test_compute_hand_sub_pixel_fade);
  RUN_TEST(test_compute_hand_wraps_around_ring);
  RUN_TEST(test_compute_hand_interior_pixels_full_brightness);
  RUN_TEST(test_compute_hand_negative_offset);
  RUN_TEST(test_compute_hand_at_wraps_any_position);
  RUN_TEST(test_cycle_phase_plain_revolutions);
  RUN_TEST(test_cycle_phase_catches_up_after_the_bottom);
  RUN_TEST(test_cycle_phase_cut_off_before_the_bottom_runs_at_normal_speed);
  RUN_TEST(test_cycle_phase_minute_hands_read_as_binary);
  RUN_TEST(test_cycle_phase_hour_hands_read_as_binary);
  RUN_TEST(test_cycle_phase_second_hands_read_as_binary);
  RUN_TEST(test_cycle_phase_ends_at_top_or_bottom);
  RUN_TEST(test_slew_toward);
  RUN_TEST(test_hue_to_rgb_anchors);
  RUN_TEST(test_blend_over);
  RUN_TEST(test_face_layout);
  RUN_TEST(test_face_midnight_all_hands_up);
  RUN_TEST(test_face_hand_positions_at_a_known_time);
  RUN_TEST(test_face_minute_hand_stacks_over_hour_hand);
  RUN_TEST(test_face_respects_ring_orientation);
  RUN_TEST(test_face_no_signal_flashes_twelve);
  RUN_TEST(test_face_sweeps_from_flash_to_time_without_jumping);
  RUN_TEST(test_face_hands_never_jump_across_the_hour_or_midnight);
  RUN_TEST(test_face_cut_short_hand_sweeps_clockwise);
  RUN_TEST(test_face_seconds_off_draws_no_seconds);
  RUN_TEST(test_face_seconds_ripple_shows_binary_seconds);
  RUN_TEST(test_face_seconds_hands);
  RUN_TEST(test_face_never_writes_outside_its_buffer);
  return UNITY_END();
}
