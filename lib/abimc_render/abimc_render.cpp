#include "abimc_render.h"

namespace abimc {

// ---------------------------------------------------------------------------
// Hand geometry
// ---------------------------------------------------------------------------

long long mod(long long a, long long m) {
  if (m <= 0) {
    return 0;
  }
  return ((a % m) + m) % m;
}

int computeHandAt(int width, long long position, int pixels, HandContribution* out) {
  if (pixels <= 0 || width < 0 || width > MAX_HAND_WIDTH) {
    return 0;
  }
  const long long subpixels = (long long)pixels * kSubpixelsPerPixel;
  position = mod(position, subpixels);
  const int wholePosition = (int)(position / kSubpixelsPerPixel);
  const int fractionalPosition = (int)(position % kSubpixelsPerPixel);

  for (int i = 0; i <= width; i++) {
    out[i].index = (int)mod((long long)wholePosition + i, pixels);
    if (i == 0) {
      // The first LED fades out as the hand advances past it...
      out[i].fadeBy = (uint8_t)fractionalPosition;
    } else if (i == width) {
      // ...while the last fades in as the hand advances onto it.
      out[i].fadeBy = (uint8_t)(kSubpixelsPerPixel - fractionalPosition);
    } else {
      out[i].fadeBy = 0;
    }
  }
  return width + 1;
}

int computeHand(int width, long offset, long long period, int pixels, unsigned long long millis,
                HandContribution* out) {
  if (period <= 0 || pixels <= 0) {
    return 0;
  }
  // Mirrors the original ST() macro, which was called with
  // pixels * (FRACTIONAL_BRIGHTNESS - 1) as its pixel count.
  const unsigned long long subpixels = (unsigned long long)pixels * kSubpixelsPerPixel;
  const unsigned long long elapsed = millis % (unsigned long long)period;
  const unsigned long long travel = elapsed * subpixels / (unsigned long long)period;
  return computeHandAt(width, (long long)offset + (long long)travel, pixels, out);
}

// ---------------------------------------------------------------------------
// Hand motion
// ---------------------------------------------------------------------------

// numerator / denominator of a full turn, for numerator < denominator < 2^31.
static Turn fractionOfTurn(uint64_t numerator, uint64_t denominator) {
  return (Turn)((numerator << 32) / denominator);
}

Turn cyclePhase(uint64_t elapsed, uint64_t cycleLength, uint64_t period) {
  if (period == 0 || cycleLength == 0) {
    return 0;
  }
  elapsed %= cycleLength;
  const uint64_t wholeRevolutions = cycleLength / period;
  const uint64_t finalLength = cycleLength % period;  // length of the cut-short revolution
  const uint64_t finalStart = wholeRevolutions * period;
  if (finalLength == 0 || elapsed < finalStart) {
    return fractionOfTurn(elapsed % period, period);
  }
  const uint64_t into = elapsed - finalStart;
  const uint64_t half = period / 2;
  if (finalLength <= half || into < half) {
    return fractionOfTurn(into, period);
  }
  // Past the bottom of the final revolution: cover the remaining half turn in
  // the time that is left.
  return kHalfTurn + (Turn)(((into - half) << 31) / (finalLength - half));
}

Turn slewToward(Turn current, Turn target, uint32_t maxStep) {
  const uint32_t ahead = target - current;  // distance going clockwise
  if (ahead == 0) {
    return current;
  }
  const uint32_t behind = current - target;  // distance going anticlockwise
  if (behind < kQuarterTurn) {
    return behind <= maxStep ? target : current - maxStep;
  }
  return ahead <= maxStep ? target : current + maxStep;
}

// ---------------------------------------------------------------------------
// Colour
// ---------------------------------------------------------------------------

Rgb hueToRgb(uint8_t hue) {
  // Eight anchor colours 32 hue steps apart, linearly interpolated: the same
  // wheel as FastLED's hsv2rgb_rainbow at full saturation and value, which
  // gives yellow and orange more room than a plain HSV spectrum does.
  static const uint8_t kAnchors[9][3] = {
      {255, 0, 0},   // red
      {171, 85, 0},  // orange
      {171, 171, 0}, // yellow
      {0, 255, 0},   // green
      {0, 171, 85},  // aqua
      {0, 0, 255},   // blue
      {85, 0, 171},  // purple
      {171, 0, 85},  // pink
      {255, 0, 0},   // back to red
  };
  const int section = hue >> 5;
  const int within = hue & 31;
  const uint8_t* from = kAnchors[section];
  const uint8_t* to = kAnchors[section + 1];
  Rgb color;
  color.r = (uint8_t)(from[0] + (to[0] - from[0]) * within / 32);
  color.g = (uint8_t)(from[1] + (to[1] - from[1]) * within / 32);
  color.b = (uint8_t)(from[2] + (to[2] - from[2]) * within / 32);
  return color;
}

static uint8_t mix(uint8_t under, uint8_t over, uint8_t alpha) {
  return (uint8_t)((under * (255 - alpha) + over * alpha + 127) / 255);
}

void blendOver(Rgb* under, Rgb color, uint8_t alpha) {
  under->r = mix(under->r, color.r, alpha);
  under->g = mix(under->g, color.g, alpha);
  under->b = mix(under->b, color.b, alpha);
}

// ---------------------------------------------------------------------------
// The clock face
// ---------------------------------------------------------------------------

static const uint32_t kMillisPerSecond = 1000;
static const uint32_t kMillisPerMinute = 60000;
static const uint32_t kMillisPerHour = 3600000;
static const uint32_t kMillisPerDay = 86400000;

// The colour wheel turns once every 8.192 s (one hue step per 32 ms).
static const uint32_t kMillisPerHueStep = 32;
// Hue spacing between neighbouring rings, and between the three kinds of hand
// on one ring.
static const uint8_t kHuePerRing = 32;
static const uint8_t kHourHue = 0;
static const uint8_t kSecondHue = 96;
static const uint8_t kMinuteHue = 160;
// The no-signal display is lit for the first 512 ms of every 1024.
static const uint32_t kFlashPeriodMillis = 1024;
static const uint32_t kFlashOnMillis = 512;

FaceSpec defaultFaceSpec() {
  static const uint16_t kPixels[kRings] = {144, 120, 96, 72, 48, 24};
  FaceSpec spec = FaceSpec();
  for (int ring = 0; ring < kRings; ring++) {
    spec.rings[ring].pixels = kPixels[ring];
    spec.rings[ring].topPixel = 0;
    spec.rings[ring].reversed = false;
  }
  spec.hourHandWidth = 3;
  spec.minuteHandWidth = 1;
  spec.secondHandWidth = 1;
  spec.rippleReach = 5;
  spec.rippleMillis = 500;
  spec.maxHandSpeed = 0xFFFFFFFFUL / 6000;  // one turn in six seconds
  spec.seconds = kSecondsOff;
  return spec;
}

Face::Face(const FaceSpec& spec) : spec_(spec), lastMillis_(0), started_(false), snapNext_(false) {
  ringStart_[0] = 0;
  for (int ring = 0; ring < kRings; ring++) {
    ringStart_[ring + 1] = (uint16_t)(ringStart_[ring] + spec_.rings[ring].pixels);
  }
  for (int i = 0; i < kHourHands; i++) {
    hour_[i] = 0;
  }
  for (int i = 0; i < kMinuteHands; i++) {
    minute_[i] = 0;
  }
  for (int i = 0; i < kSecondHands; i++) {
    second_[i] = 0;
  }
}

Turn Face::hourTarget(int ring, uint32_t pacedMillisOfDay) {
  return cyclePhase(pacedMillisOfDay, kMillisPerDay, (uint64_t)kMillisPerHour << (ring + 1));
}

Turn Face::minuteTarget(int ring, uint32_t pacedMillisOfDay) {
  return cyclePhase(pacedMillisOfDay % kMillisPerHour, kMillisPerHour, (uint64_t)kMillisPerMinute << (ring + 1));
}

Turn Face::secondTarget(int ring, uint32_t pacedMillisOfDay) {
  return cyclePhase(pacedMillisOfDay % kMillisPerMinute, kMillisPerMinute, (uint64_t)kMillisPerSecond << (ring + 1));
}

void Face::clear(Rgb* out) const {
  const Rgb black = {0, 0, 0};
  for (uint16_t i = 0; i < totalPixels(); i++) {
    out[i] = black;
  }
}

uint32_t Face::stepFor(uint32_t speed, uint32_t elapsedMillis) const {
  const uint64_t step = (uint64_t)speed * elapsedMillis;
  return step > kHalfTurn ? kHalfTurn : (uint32_t)step;
}

void Face::drawHand(int ring, int width, Turn phase, int64_t shiftSubpixels, Rgb color, uint8_t opacity,
                    Rgb* out) const {
  const RingSpec& spec = spec_.rings[ring];
  if (spec.pixels == 0) {
    return;
  }
  const int64_t subpixels = (int64_t)spec.pixels * kSubpixelsPerPixel;
  // Centre of the hand, in sub-pixels clockwise from the top of the ring.
  int64_t centre = (int64_t)(((uint64_t)phase * (uint64_t)subpixels) >> 32) + shiftSubpixels;
  if (spec.reversed) {
    centre = -centre;
  }
  // A hand of width w lights w + 1 LEDs, the outer two sharing one LED's worth
  // of light, so its centre of brightness is (w - 1) / 2 pixels past its first
  // LED.
  const int64_t first = centre + (int64_t)spec.topPixel * kSubpixelsPerPixel - (width - 1) * kSubpixelsPerPixel / 2;
  HandContribution lit[MAX_HAND_WIDTH + 1];
  const int count = computeHandAt(width, first, spec.pixels, lit);
  Rgb* ringPixels = out + ringStart_[ring];
  for (int i = 0; i < count; i++) {
    const uint8_t coverage = (uint8_t)(255 - lit[i].fadeBy);
    blendOver(&ringPixels[lit[i].index], color, (uint8_t)((coverage * opacity + 127) / 255));
  }
}

void Face::renderTime(uint32_t pacedMillisOfDay, uint32_t nowMillis, Rgb* out) {
  pacedMillisOfDay %= kMillisPerDay;
  const uint32_t elapsed = started_ ? nowMillis - lastMillis_ : 0;
  lastMillis_ = nowMillis;
  started_ = true;

  // Move every hand toward where the time says it should be. The cap is far
  // above any hand's normal speed, so in steady state this simply tracks the
  // target; it only shows when the target itself jumps (first fix, a time
  // correction, a daylight-saving change, or a cut-short revolution).
  const uint32_t step = stepFor(spec_.maxHandSpeed, elapsed);
  for (int ring = 0; ring < kHourHands; ring++) {
    const Turn target = hourTarget(ring, pacedMillisOfDay);
    hour_[ring] = snapNext_ ? target : slewToward(hour_[ring], target, step);
  }
  for (int ring = 0; ring < kMinuteHands; ring++) {
    const Turn target = minuteTarget(ring, pacedMillisOfDay);
    minute_[ring] = snapNext_ ? target : slewToward(minute_[ring], target, step);
  }
  for (int ring = 0; ring < kSecondHands; ring++) {
    // Second hands are much faster, so each gets a cap of three times its own
    // normal speed (never less than the common cap).
    const uint32_t normalSpeed = (uint32_t)(((uint64_t)1 << 32) / ((uint64_t)kMillisPerSecond << (ring + 1)));
    const uint32_t speed = normalSpeed * 3 > spec_.maxHandSpeed ? normalSpeed * 3 : spec_.maxHandSpeed;
    const Turn target = secondTarget(ring, pacedMillisOfDay);
    second_[ring] = snapNext_ ? target : slewToward(second_[ring], target, stepFor(speed, elapsed));
  }
  snapNext_ = false;

  clear(out);
  const uint8_t hue = (uint8_t)(nowMillis / kMillisPerHueStep);

  // Hour hands at the bottom of the stack: wide, so they stay visible on both
  // sides of a minute hand lying on top of them.
  for (int ring = 0; ring < kHourHands; ring++) {
    drawHand(ring, spec_.hourHandWidth, hour_[ring], 0, hueToRgb((uint8_t)(hue + kHourHue + ring * kHuePerRing)),
             255, out);
  }
  for (int ring = 0; ring < kMinuteHands; ring++) {
    drawHand(ring, spec_.minuteHandWidth, minute_[ring], 0,
             hueToRgb((uint8_t)(hue + kMinuteHue + ring * kHuePerRing)), 255, out);
  }

  const uint32_t millisOfMinute = pacedMillisOfDay % kMillisPerMinute;
  if (spec_.seconds == kSecondsHands) {
    for (int ring = 0; ring < kSecondHands; ring++) {
      // Pale, so it reads as a different kind of hand from the minute hand it
      // shares a width with.
      Rgb color = hueToRgb((uint8_t)(hue + kSecondHue + ring * kHuePerRing));
      const Rgb white = {255, 255, 255};
      blendOver(&color, white, 150);
      drawHand(ring, spec_.secondHandWidth, second_[ring], 0, color, 255, out);
    }
  } else if (spec_.seconds == kSecondsRipple && spec_.rippleMillis > 0) {
    const uint32_t second = millisOfMinute / kMillisPerSecond;
    const uint32_t millisOfSecond = millisOfMinute % kMillisPerSecond;
    if (millisOfSecond < spec_.rippleMillis) {
      // Two wavefronts leave the minute hand in opposite directions, fading as
      // they go.
      const int64_t travelled =
          (int64_t)spec_.rippleReach * kSubpixelsPerPixel * millisOfSecond / spec_.rippleMillis;
      const uint8_t opacity = (uint8_t)(255 - 255 * millisOfSecond / spec_.rippleMillis);
      for (int ring = 0; ring < kSecondHands; ring++) {
        if (((second >> ring) & 1) == 0) {
          continue;
        }
        const Rgb color = hueToRgb((uint8_t)(hue + kSecondHue + ring * kHuePerRing));
        drawHand(ring, 1, minute_[ring], travelled, color, opacity, out);
        drawHand(ring, 1, minute_[ring], -travelled, color, opacity, out);
      }
    }
  }
}

void Face::renderNoSignal(uint8_t flashHour, uint32_t nowMillis, Rgb* out) {
  lastMillis_ = nowMillis;
  started_ = true;
  // Park the hands where they are drawn, so that when the time arrives they
  // sweep from here to the real time instead of jumping.
  for (int ring = 0; ring < kHourHands; ring++) {
    hour_[ring] = ((flashHour >> ring) & 1) ? kHalfTurn : 0;
  }
  for (int ring = 0; ring < kMinuteHands; ring++) {
    minute_[ring] = 0;
  }
  for (int ring = 0; ring < kSecondHands; ring++) {
    second_[ring] = 0;
  }

  clear(out);
  if (nowMillis % kFlashPeriodMillis >= kFlashOnMillis) {
    return;
  }
  const uint8_t hue = (uint8_t)(nowMillis / kMillisPerHueStep);
  for (int ring = 0; ring < kHourHands; ring++) {
    drawHand(ring, spec_.hourHandWidth, hour_[ring], 0, hueToRgb((uint8_t)(hue + kHourHue + ring * kHuePerRing)),
             255, out);
  }
  for (int ring = 0; ring < kMinuteHands; ring++) {
    drawHand(ring, spec_.minuteHandWidth, minute_[ring], 0,
             hueToRgb((uint8_t)(hue + kMinuteHue + ring * kHuePerRing)), 255, out);
  }
}

}  // namespace abimc
