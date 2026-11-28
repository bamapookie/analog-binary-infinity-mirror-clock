// abimc_config -- the clock's user settings: what they are, how they map onto
// a time zone and a face, how they are stored, and how the magnet recesses on
// the back panel select them.
//
// Pure and host-tested like the other abimc_* libraries. Where the bytes are
// kept (flash, EEPROM, ...) is the firmware's business; this library only
// produces and checks the blob.
#ifndef ABIMC_CONFIG_H
#define ABIMC_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#include <abimc_render.h>
#include <abimc_time.h>

namespace abimc {

enum DaylightRule {
  kDaylightNone = 0,    // standard time all year
  kDaylightUs = 1,      // second Sunday of March to first Sunday of November
  kDaylightEu = 2,      // last Sunday of March to last Sunday of October
  kDaylightAlways = 3   // one hour ahead all year (a manual "summer" switch)
};

struct Config {
  int16_t utcOffsetMinutes;  // local standard time minus UTC, -720 .. +840
  uint8_t daylight;          // a DaylightRule
  uint8_t seconds;           // a SecondsMode
  uint8_t brightness;        // global LED brightness, 1-255
  uint8_t noSignalHour;      // hour flashed while there is no time, 0-31
};

// US Eastern time, seconds ripple on, full brightness, flashing 12:00.
Config defaultConfig();

bool isValidConfig(const Config& config);

// The time zone a configuration describes.
TimeZone timeZoneFor(const Config& config);

// --- storage ----------------------------------------------------------------

// Stored form: magic, format version, the fields, CRC-16.
const size_t kConfigBlobSize = 10;

void encodeConfig(const Config& config, uint8_t out[kConfigBlobSize]);
// Returns false (leaving *out untouched) unless the blob is intact, of a known
// version, and holds a valid configuration.
bool decodeConfig(const uint8_t* blob, size_t size, Config* out);

// CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF).
uint16_t crc16(const uint8_t* data, size_t size);

// --- magnet recesses --------------------------------------------------------

// One bit per recess, set when a magnet is present. PROVISIONAL: this layout
// is the working proposal from ROADMAP.md Track E and will be fixed when the
// back panel is designed.
const uint16_t kMagnetSeconds = 0x0001;   // show seconds
const uint16_t kMagnetDaylight = 0x0002;  // observe daylight saving time
const uint16_t kMagnetZoneMask = 0x007C;  // five recesses: time zone, binary
const uint8_t kMagnetZoneShift = 2;
const uint16_t kMagnetCustom = 0x0080;    // use the stored custom profile

// Resolve the configuration selected by the magnets.
//
//   * Custom magnet present: `custom` is used as stored; the others are ignored.
//   * Otherwise the zone recesses give the UTC offset in whole hours as
//     (value - 12), i.e. 0 = UTC-12 ... 12 = UTC ... 26 = UTC+14; the unused
//     values 27-31 keep the base offset.
//   * Daylight magnet: follow base's daylight rule, or one hour ahead all year
//     if base has none. No magnet: standard time all year.
//   * Seconds magnet: base's seconds mode, or the ripple if base has it off.
//     No magnet: seconds off.
//
// Brightness and the no-signal hour always come from `base`.
Config applyMagnets(uint16_t magnets, const Config& base, const Config& custom);

}  // namespace abimc

#endif  // ABIMC_CONFIG_H
