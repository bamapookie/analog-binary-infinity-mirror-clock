// abimc_render -- pure, framework-agnostic rendering for the Analog Binary
// Infinity Mirror Clock.
//
// This library deliberately has no Arduino or FastLED dependency so it can be
// unit tested on a host with `pio test -e native` (and compiled to WebAssembly
// for the browser simulator). It turns a time of day into the colour of every
// LED on the six rings; the firmware only copies the result to the strands.
//
// Layers, lowest first:
//
//   computeHandAt()  which LEDs a hand of a given width lights, with sub-pixel
//                    fading of its two edge LEDs.
//   cyclePhase()     where a hand with a power-of-two period points, including
//                    the catch-up that lands it on the top of the ring when a
//                    60-minute hour / 24-hour day / 60-second minute is not a
//                    whole number of its revolutions.
//   slewToward()     capped-speed motion, so a hand never jumps.
//   Face             all 17 hands, the seconds display, colours, stacking and
//                    the no-signal flash.
#ifndef ABIMC_RENDER_H
#define ABIMC_RENDER_H

#include <stdint.h>

namespace abimc {

// ---------------------------------------------------------------------------
// Hand geometry
// ---------------------------------------------------------------------------

// Sub-pixel brightness resolution. A hand's position is tracked in units of
// 1/(FRACTIONAL_BRIGHTNESS - 1) of a pixel so a hand can glide smoothly between
// adjacent LEDs instead of snapping from one to the next.
const int FRACTIONAL_BRIGHTNESS = 256;
const int kSubpixelsPerPixel = FRACTIONAL_BRIGHTNESS - 1;

// Generous upper bound on a hand's width, used to size contribution buffers.
const int MAX_HAND_WIDTH = 32;

// One LED lit by a hand: which pixel on the ring, and how much to fade the hand
// colour when applying it. fadeBy matches FastLED's fadeToBlackBy(): 0 leaves
// the colour untouched, 255 fades it to black.
struct HandContribution {
  int index;
  uint8_t fadeBy;
};

// Positive modulo: the result is always in [0, m) for m > 0 (unlike C's % which
// keeps the sign of the dividend). Returns 0 if m <= 0.
long long mod(long long a, long long m);

// Compute the LEDs lit by a hand whose first LED sits at `position` sub-pixels
// around a ring of `pixels` LEDs (any value; it is wrapped onto the ring).
//
// The hand spans width + 1 LEDs. Interior LEDs get the full colour; the first
// LED fades out and the last fades in as the position advances, so the hand
// appears to slide smoothly around the ring.
//
// `out` must hold at least width + 1 contributions. Returns the number written
// (width + 1), or 0 if pixels <= 0 or width is out of range.
int computeHandAt(int width, long long position, int pixels, HandContribution* out);

// The firmware's original time-based form: the hand makes one revolution per
// `period`, `millis` positions it within that period, and `offset` (in
// sub-pixels) is added before wrapping. Returns 0 if period <= 0.
int computeHand(int width, long offset, long long period, int pixels, unsigned long long millis,
                HandContribution* out);

// ---------------------------------------------------------------------------
// Hand motion
// ---------------------------------------------------------------------------

// An angle as a fraction of a revolution: 0 is the top of the ring, 2^31 the
// bottom, and it wraps naturally at 2^32. Hands turn clockwise.
typedef uint32_t Turn;
const Turn kHalfTurn = 0x80000000UL;
const Turn kQuarterTurn = 0x40000000UL;

// Where a hand that revolves once per `period` points, `elapsed` units into a
// cycle of `cycleLength` units (0 <= elapsed < cycleLength; all three in the
// same unit, e.g. milliseconds).
//
// A binary hand has a power-of-two period, but the cycle it lives in (60
// minutes, 24 hours, 60 seconds) is not a power of two, so the final
// revolution of each cycle is cut short. To keep the clock readable -- every
// hand pointing straight up at the top of the hour -- the hand runs at its
// normal speed until it passes the bottom of that final revolution, then
// speeds up just enough to reach the top exactly as the cycle ends. Whether it
// has passed the bottom yet -- its binary reading -- is never disturbed.
//
// If the final revolution is cut off at or before the bottom there is nothing
// to speed up: the hand ends the cycle part-way round and the next cycle starts
// at the top. Face covers that gap with a capped-speed clockwise slew.
Turn cyclePhase(uint64_t elapsed, uint64_t cycleLength, uint64_t period);

// Move `current` toward `target` by at most `maxStep`. Hands are clocks: they
// go clockwise, and only step back when the target is less than a quarter turn
// behind (a small correction). Returns the new position.
Turn slewToward(Turn current, Turn target, uint32_t maxStep);

// ---------------------------------------------------------------------------
// Colour
// ---------------------------------------------------------------------------

struct Rgb {
  uint8_t r, g, b;
};

// Fully saturated colour for a hue on FastLED's "rainbow" wheel: 0 red,
// 32 orange, 64 yellow, 96 green, 128 aqua, 160 blue, 192 purple, 224 pink.
Rgb hueToRgb(uint8_t hue);

// Paint `color` over `*under` with the given opacity (0 = leave, 255 = replace).
void blendOver(Rgb* under, Rgb color, uint8_t alpha);

// ---------------------------------------------------------------------------
// The clock face
// ---------------------------------------------------------------------------

const int kRings = 6;        // ring 0 is the outermost and carries the fastest hands
const int kHourHands = 5;    // rings 0-4: periods of 2, 4, 8, 16, 32 hours
const int kMinuteHands = 6;  // rings 0-5: periods of 2 ... 64 minutes
const int kSecondHands = 6;  // rings 0-5: periods of 2 ... 64 seconds

struct RingSpec {
  uint16_t pixels;    // LEDs on the ring
  int16_t topPixel;   // index of the LED at the top (12 o'clock) of the ring
  bool reversed;      // true if LED indices increase anticlockwise
};

enum SecondsMode {
  kSecondsOff = 0,
  // Each second, a ripple spreads out from the minute hand of every ring whose
  // bit is set in the binary seconds count.
  kSecondsRipple = 1,
  // A third, pale, hand on every ring with a period of 2 ... 64 seconds.
  kSecondsHands = 2
};

struct FaceSpec {
  RingSpec rings[kRings];
  uint8_t hourHandWidth;    // in pixels; the hand lights width + 1 LEDs
  uint8_t minuteHandWidth;
  uint8_t secondHandWidth;
  uint8_t rippleReach;      // how far a seconds ripple travels each way, pixels
  uint16_t rippleMillis;    // how long it takes to get there
  // Fastest any hour or minute hand may move, in Turn units per millisecond.
  // Must exceed the normal speed of the fastest of them (one turn per two
  // minutes) or it could never keep up.
  uint32_t maxHandSpeed;
  SecondsMode seconds;
};

// The original clock: rings of 144, 120, 96, 72, 48 and 24 LEDs, LED 0 at the
// top, indices running clockwise; hour hands 3 wide, minute hands 1 wide.
FaceSpec defaultFaceSpec();

class Face {
 public:
  explicit Face(const FaceSpec& spec);

  const FaceSpec& spec() const { return spec_; }
  void setSecondsMode(SecondsMode mode) { spec_.seconds = mode; }

  // Size of the pixel buffer the render calls fill, and where each ring starts
  // within it (ring 0 first).
  uint16_t totalPixels() const { return ringStart_[kRings]; }
  uint16_t ringStart(int ring) const { return ringStart_[ring]; }

  // Draw the time. `pacedMillisOfDay` is local time of day in milliseconds
  // with leap-second minutes stretched to 60000 (see abimc::pacedMillisOfDay);
  // `nowMillis` is a free-running millisecond counter that drives the colour
  // cycle and the hands' capped-speed motion. Overwrites all of `out`.
  void renderTime(uint32_t pacedMillisOfDay, uint32_t nowMillis, Rgb* out);

  // Draw the "no time yet" display: the given hour (0-31) and minute zero as
  // plain binary -- each hand straight up for 0 or straight down for 1 --
  // flashing about once a second. 12 is the VCR classic. Overwrites all of
  // `out`.
  void renderNoSignal(uint8_t flashHour, uint32_t nowMillis, Rgb* out);

  // Make the next renderTime() place every hand directly on its target instead
  // of slewing there.
  void snap() { snapNext_ = true; }

  // Where each hand is currently drawn.
  Turn hourPhase(int ring) const { return hour_[ring]; }
  Turn minutePhase(int ring) const { return minute_[ring]; }
  Turn secondPhase(int ring) const { return second_[ring]; }

  // Where each hand would point with no slewing.
  static Turn hourTarget(int ring, uint32_t pacedMillisOfDay);
  static Turn minuteTarget(int ring, uint32_t pacedMillisOfDay);
  static Turn secondTarget(int ring, uint32_t pacedMillisOfDay);

 private:
  void clear(Rgb* out) const;
  void drawHand(int ring, int width, Turn phase, int64_t shiftSubpixels, Rgb color, uint8_t opacity,
                Rgb* out) const;
  uint32_t stepFor(uint32_t speed, uint32_t elapsedMillis) const;

  FaceSpec spec_;
  uint16_t ringStart_[kRings + 1];
  Turn hour_[kHourHands];
  Turn minute_[kMinuteHands];
  Turn second_[kSecondHands];
  uint32_t lastMillis_;
  bool started_;
  bool snapNext_;
};

}  // namespace abimc

#endif  // ABIMC_RENDER_H
