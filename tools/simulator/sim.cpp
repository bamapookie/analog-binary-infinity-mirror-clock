// WebAssembly wrapper around the clock's real timekeeping and rendering
// libraries, for the browser simulator (see README.md in this folder).
//
// The page plays the part of the hardware: it calls sim_pps() once per
// simulated second, sim_label() whenever the simulated GPS reports the time,
// and sim_render() once per animation frame, then reads the pixels back out of
// sim_frame(). Everything in between is the same code the firmware runs.
//
// Built freestanding (no libc); times cross the boundary as doubles because
// JavaScript numbers cannot carry a 64-bit integer.
#include <abimc_config.h>
#include <abimc_render.h>
#include <abimc_time.h>

using namespace abimc;

#define EXPORT(name) __attribute__((export_name(#name))) name

// The compiler may lower struct copies and clears to these.
extern "C" void* memset(void* destination, int value, unsigned long count) {
  unsigned char* d = (unsigned char*)destination;
  while (count--) {
    *d++ = (unsigned char)value;
  }
  return destination;
}

extern "C" void* memcpy(void* destination, const void* source, unsigned long count) {
  unsigned char* d = (unsigned char*)destination;
  const unsigned char* s = (const unsigned char*)source;
  while (count--) {
    *d++ = *s++;
  }
  return destination;
}

static Config config;
static TimeZone zone;
static Timekeeper keeper;
static Face face = Face(defaultFaceSpec());
static Rgb frame[1024];
static TimeSnapshot last;
static int lastOffset;

extern "C" {

// Power-on: forget the time and put the hands back at the top.
void EXPORT(sim_reset)(int secondsMode, int utcOffsetMinutes, int daylightRule, int noSignalHour) {
  config = defaultConfig();
  config.seconds = (uint8_t)secondsMode;
  config.utcOffsetMinutes = (int16_t)utcOffsetMinutes;
  config.daylight = (uint8_t)daylightRule;
  config.noSignalHour = (uint8_t)noSignalHour;
  zone = timeZoneFor(config);
  keeper = Timekeeper();
  FaceSpec spec = defaultFaceSpec();
  spec.seconds = (SecondsMode)secondsMode;
  face = Face(spec);
  last = TimeSnapshot();
  lastOffset = 0;
}

// Change settings without losing the time.
void EXPORT(sim_configure)(int secondsMode, int utcOffsetMinutes, int daylightRule, int noSignalHour) {
  config.seconds = (uint8_t)secondsMode;
  config.utcOffsetMinutes = (int16_t)utcOffsetMinutes;
  config.daylight = (uint8_t)daylightRule;
  config.noSignalHour = (uint8_t)noSignalHour;
  zone = timeZoneFor(config);
  face.setSecondsMode((SecondsMode)secondsMode);
}

void EXPORT(sim_pps)(uint32_t nowMillis) {
  keeper.onPps(nowMillis);
}

int EXPORT(sim_label)(double utcMinute, int second, uint32_t nowMillis) {
  return keeper.onTimeLabel((EpochSeconds)utcMinute, (uint8_t)second, nowMillis) ? 1 : 0;
}

void EXPORT(sim_set_leap)(double effectiveUtc, int delta) {
  keeper.setPendingLeap((EpochSeconds)effectiveUtc, (int8_t)delta);
}

void EXPORT(sim_set_holdover)(uint32_t holdoverMillis) {
  keeper.setHoldoverMillis(holdoverMillis);
}

void EXPORT(sim_snap)(void) {
  face.snap();
}

// Draw one frame. Returns 1 if the clock is showing the time, 0 if it is
// flashing "no signal".
int EXPORT(sim_render)(uint32_t nowMillis) {
  keeper.maintain(nowMillis);
  last = keeper.snapshot(nowMillis);
  if (last.valid) {
    lastOffset = offsetMinutesAt(zone, last.utcMinute);
    face.renderTime(pacedMillisOfDay(last, lastOffset), nowMillis, frame);
    return 1;
  }
  face.renderNoSignal(config.noSignalHour, nowMillis, frame);
  return 0;
}

const Rgb* EXPORT(sim_frame)(void) {
  return frame;
}

int EXPORT(sim_ring_pixels)(int ring) {
  return face.spec().rings[ring].pixels;
}

int EXPORT(sim_ring_start)(int ring) {
  return face.ringStart(ring);
}

// What the clock believed at the last sim_render(), for the read-out.
double EXPORT(sim_utc_minute)(void) {
  return (double)last.utcMinute;
}

uint32_t EXPORT(sim_millis_into_minute)(void) {
  return last.millisIntoMinute;
}

int EXPORT(sim_seconds_in_minute)(void) {
  return last.secondsInMinute;
}

int EXPORT(sim_offset_minutes)(void) {
  return lastOffset;
}

// The configured zone's UTC offset at any instant (for the "true time" read-out).
int EXPORT(sim_offset_at)(double utc) {
  return offsetMinutesAt(zone, (EpochSeconds)utc);
}

// Where each hand is drawn, as a fraction of a turn. kind: 0 hour, 1 minute,
// 2 second.
double EXPORT(sim_hand_phase)(int kind, int ring) {
  const Turn phase = kind == 0 ? face.hourPhase(ring) : kind == 1 ? face.minutePhase(ring) : face.secondPhase(ring);
  return (double)phase / 4294967296.0;
}

}  // extern "C"
