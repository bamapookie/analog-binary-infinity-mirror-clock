// Analog Binary Infinity Mirror Clock -- firmware.
//
// This file is only glue. Everything with behaviour worth testing lives in the
// host-tested libraries under lib/:
//
//   abimc_time    Timekeeper (PPS-disciplined, leap-second-aware UTC), zones
//   abimc_nmea    NMEA framing/parsing and GPS link supervision
//   abimc_render  hand geometry, motion rules, colours -> one frame of pixels
//   abimc_config  user settings
//
// What is left here: pins, the serial port, the PPS interrupt, FastLED, and the
// loop that ties them together.
#include <Arduino.h>
#include <FastLED.h>

#define ABIMC_V_1_3

#include <abimc_config.h>
#include <abimc_nmea.h>
#include <abimc_pcb.h>
#include <abimc_render.h>
#include <abimc_time.h>
#include <xa1110.h>

#define DEBUG

// Display
#define REFRESH_RATE_HZ 50
#define REFRESH_INTERVAL_MILLIS (1000 / REFRESH_RATE_HZ)

// GPS: one fix and one ZDA sentence every ten seconds is plenty -- the PPS edge
// marks the seconds, the sentence only has to say which second it was.
#define GPS_FIX_RATE PMTK_API_SET_FIX_CTL_100_MILLIHERTZ
#define GPS_OUTPUT_RATE PMTK_SET_NMEA_UPDATE_100_MILLIHERTZ
#define GPS_OUTPUT PMTK_SET_NMEA_OUTPUT_ZDA
#define GPS_SERIAL_BAUD_RATE 115200
#define GPS_SERIAL_BAUD_RATE_SENTENCE PMTK_SET_BAUD_115200
// What the module talks after a power cycle (the baud command is not saved).
#define GPS_SERIAL_DEFAULT_BAUD_RATE 9600
#define GPS_BAUD_SWITCH_MILLIS 100

static const abimc::Config config = abimc::defaultConfig();
static const abimc::TimeZone timeZone = abimc::timeZoneFor(config);

static abimc::FaceSpec makeFaceSpec() {
  abimc::FaceSpec spec = abimc::defaultFaceSpec();
  spec.seconds = (abimc::SecondsMode)config.seconds;
  return spec;
}

static abimc::Face face(makeFaceSpec());
static abimc::NmeaReader nmea;
static abimc::GpsLink gpsLink;

// Shared with the PPS interrupt: only touch it with interrupts masked.
static abimc::Timekeeper timekeeper;

// One frame as rendered, and the same pixels as FastLED sends them. Ring 0
// (strand 1, the outermost) comes first.
static const int TOTAL_PIXELS = 144 + 120 + 96 + 72 + 48 + 24;
static abimc::Rgb frame[TOTAL_PIXELS];
static CRGB leds[TOTAL_PIXELS];

#ifdef DEBUG
static unsigned long debugRenderMicros = 0;
static unsigned long debugRenderCount = 0;
#endif

static void pps() {
  timekeeper.onPps(millis());
}

static void sendGpsConfiguration() {
  GPS_SERIAL.println(GPS_FIX_RATE);
  GPS_SERIAL.println(GPS_OUTPUT_RATE);
  GPS_SERIAL.println(GPS_OUTPUT);
}

// The module may be listening at its power-on baud rate: ask it there to switch
// to ours, then carry on at ours. If it was already at our rate it just sees a
// burst of noise, which the NMEA checksum throws away.
static void recoverGps() {
  GPS_SERIAL.flush();
  GPS_SERIAL.end();
  GPS_SERIAL.begin(GPS_SERIAL_DEFAULT_BAUD_RATE);
  GPS_SERIAL.println(GPS_SERIAL_BAUD_RATE_SENTENCE);
  GPS_SERIAL.flush();
  GPS_SERIAL.end();
  GPS_SERIAL.begin(GPS_SERIAL_BAUD_RATE);
  // Give the module a moment to change speed before talking to it again. This
  // stalls the display briefly, but only while it is flashing "no signal".
  delay(GPS_BAUD_SWITCH_MILLIS);
  sendGpsConfiguration();
}

static void handleSentence(const abimc::NmeaSentence& sentence) {
  const uint32_t now = millis();
  gpsLink.onSentence(now);

  abimc::NmeaTime label;
  const bool isTimeSentence = sentence.isType("ZDA") || sentence.isType("RMC");
  if (isTimeSentence) {
    gpsLink.onTimeSentence(now);
  }
  if (isTimeSentence && (abimc::parseZda(sentence, &label) || abimc::parseRmc(sentence, &label))) {
    noInterrupts();
    const bool reset = timekeeper.onTimeLabel(label.utcMinute, label.second, millis(), label.millis);
    interrupts();
#ifdef DEBUG
    if (reset) {
      Serial.println("Clock set from GPS");
    }
    if (debugRenderCount > 0) {
      Serial.print("Average render+show time (us): ");
      Serial.println(debugRenderMicros / debugRenderCount);
      debugRenderMicros = 0;
      debugRenderCount = 0;
    }
#else
    (void)reset;
#endif
    return;
  }

  abimc::UtcCorrection correction;
  if (abimc::parseUtcCorrection(sentence, &correction)) {
    noInterrupts();
    const abimc::TimeSnapshot snapshot = timekeeper.snapshot(millis());
    interrupts();
    abimc::EpochSeconds effective;
    int8_t delta;
    if (snapshot.valid && abimc::pendingLeapSecond(correction, snapshot.utcMinute, &effective, &delta)) {
      noInterrupts();
      timekeeper.setPendingLeap(effective, delta);
      interrupts();
#ifdef DEBUG
      Serial.println("Leap second scheduled");
#endif
    }
  }
}

static void serviceGps() {
  while (GPS_SERIAL.available()) {
    if (nmea.feed((char)GPS_SERIAL.read())) {
      handleSentence(nmea.sentence());
    }
  }
  switch (gpsLink.poll(millis())) {
    case abimc::GpsLink::kRecover:
      recoverGps();
      break;
    case abimc::GpsLink::kConfigure:
      sendGpsConfiguration();
      break;
    case abimc::GpsLink::kQueryLeap:
      GPS_SERIAL.println(PMTK_GET_UTC_CORRECTION_DATA);
      break;
    case abimc::GpsLink::kNone:
      break;
  }
}

// UTC offset for the current minute. Evaluating the daylight-saving rules means
// a little calendar arithmetic, so do it once a minute rather than every frame.
static int localOffsetMinutes(abimc::EpochSeconds utcMinute) {
  static abimc::EpochSeconds cachedMinute = -1;
  static int cachedOffset = 0;
  if (utcMinute != cachedMinute) {
    cachedMinute = utcMinute;
    cachedOffset = abimc::offsetMinutesAt(timeZone, utcMinute);
  }
  return cachedOffset;
}

static void refreshDisplay() {
  // Take a consistent look at the clock: the PPS interrupt updates it, and the
  // millisecond counter must be read in the same breath.
  noInterrupts();
  const uint32_t now = millis();
  timekeeper.maintain(now);
  const abimc::TimeSnapshot snapshot = timekeeper.snapshot(now);
  interrupts();

  if (snapshot.valid) {
    const int offset = localOffsetMinutes(snapshot.utcMinute);
    face.renderTime(abimc::pacedMillisOfDay(snapshot, offset), now, frame);
  } else {
    // No time yet (or lost for too long): flash 12:00 like an unset VCR.
    face.renderNoSignal(config.noSignalHour, now, frame);
  }

  for (int i = 0; i < TOTAL_PIXELS; i++) {
    leds[i] = CRGB(frame[i].r, frame[i].g, frame[i].b);
  }
  FastLED.show();
}

void setup() {
  // Each strand is its own FastLED controller over one slice of the frame.
  FastLED.addLeds<APA102, STRAND_1_DATA_PIN, STRAND_1_CLOCK_PIN, BGR>(leds + face.ringStart(0), 144);
  FastLED.addLeds<APA102, STRAND_2_DATA_PIN, STRAND_2_CLOCK_PIN, BGR>(leds + face.ringStart(1), 120);
  FastLED.addLeds<APA102, STRAND_3_DATA_PIN, STRAND_3_CLOCK_PIN, BGR>(leds + face.ringStart(2), 96);
  FastLED.addLeds<APA102, STRAND_4_DATA_PIN, STRAND_4_CLOCK_PIN, BGR>(leds + face.ringStart(3), 72);
  FastLED.addLeds<APA102, STRAND_5_DATA_PIN, STRAND_5_CLOCK_PIN, BGR>(leds + face.ringStart(4), 48);
  FastLED.addLeds<APA102, STRAND_6_DATA_PIN, STRAND_6_CLOCK_PIN, BGR>(leds + face.ringStart(5), 24);
  FastLED.setBrightness(config.brightness);

  // The GPS is brought up by serviceGps(): GpsLink notices the silence and
  // asks for recoverGps(), and keeps asking until the module answers -- so it
  // does not matter that the module boots more slowly than we do.
  GPS_SERIAL.begin(GPS_SERIAL_BAUD_RATE);
  attachInterrupt(digitalPinToInterrupt(GPS_PPS_PIN), pps, RISING);
#ifdef DEBUG
  Serial.begin(9600);
#endif
}

void loop() {
  static uint32_t lastRefreshMillis = 0;
  const uint32_t now = millis();
  if (now - lastRefreshMillis >= REFRESH_INTERVAL_MILLIS) {
    lastRefreshMillis = now;
#ifdef DEBUG
    const unsigned long started = micros();
#endif
    refreshDisplay();
#ifdef DEBUG
    debugRenderMicros += micros() - started;
    debugRenderCount++;
#endif
  }
  serviceGps();
}
