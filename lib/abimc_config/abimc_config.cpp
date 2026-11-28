#include "abimc_config.h"

namespace abimc {

static const uint8_t kMagic = 0xAB;
static const uint8_t kVersion = 1;

Config defaultConfig() {
  Config config;
  config.utcOffsetMinutes = -300;
  config.daylight = kDaylightUs;
  config.seconds = kSecondsRipple;
  config.brightness = 255;
  config.noSignalHour = 12;
  return config;
}

bool isValidConfig(const Config& config) {
  return config.utcOffsetMinutes >= -720 && config.utcOffsetMinutes <= 840 && config.daylight <= kDaylightAlways &&
         config.seconds <= kSecondsHands && config.brightness >= 1 && config.noSignalHour <= 31;
}

TimeZone timeZoneFor(const Config& config) {
  switch (config.daylight) {
    case kDaylightUs:
      return usZone(config.utcOffsetMinutes);
    case kDaylightEu:
      return euZone(config.utcOffsetMinutes);
    case kDaylightAlways:
      return fixedZone(config.utcOffsetMinutes + 60);
    default:
      return fixedZone(config.utcOffsetMinutes);
  }
}

uint16_t crc16(const uint8_t* data, size_t size) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < size; i++) {
    crc = (uint16_t)(crc ^ ((uint16_t)data[i] << 8));
    for (int bit = 0; bit < 8; bit++) {
      crc = (uint16_t)((crc & 0x8000) ? ((crc << 1) ^ 0x1021) : (crc << 1));
    }
  }
  return crc;
}

void encodeConfig(const Config& config, uint8_t out[kConfigBlobSize]) {
  const uint16_t offset = (uint16_t)config.utcOffsetMinutes;
  out[0] = kMagic;
  out[1] = kVersion;
  out[2] = (uint8_t)(offset & 0xFF);
  out[3] = (uint8_t)(offset >> 8);
  out[4] = config.daylight;
  out[5] = config.seconds;
  out[6] = config.brightness;
  out[7] = config.noSignalHour;
  const uint16_t crc = crc16(out, kConfigBlobSize - 2);
  out[8] = (uint8_t)(crc & 0xFF);
  out[9] = (uint8_t)(crc >> 8);
}

bool decodeConfig(const uint8_t* blob, size_t size, Config* out) {
  if (size < kConfigBlobSize || blob[0] != kMagic || blob[1] != kVersion) {
    return false;
  }
  const uint16_t crc = (uint16_t)(blob[8] | (blob[9] << 8));
  if (crc != crc16(blob, kConfigBlobSize - 2)) {
    return false;
  }
  Config config;
  config.utcOffsetMinutes = (int16_t)(uint16_t)(blob[2] | (blob[3] << 8));
  config.daylight = blob[4];
  config.seconds = blob[5];
  config.brightness = blob[6];
  config.noSignalHour = blob[7];
  if (!isValidConfig(config)) {
    return false;
  }
  *out = config;
  return true;
}

Config applyMagnets(uint16_t magnets, const Config& base, const Config& custom) {
  if (magnets & kMagnetCustom) {
    return custom;
  }
  Config config = base;
  const int zone = (magnets & kMagnetZoneMask) >> kMagnetZoneShift;
  if (zone <= 26) {
    config.utcOffsetMinutes = (int16_t)((zone - 12) * 60);
  }
  if (magnets & kMagnetDaylight) {
    config.daylight = base.daylight != kDaylightNone ? base.daylight : (uint8_t)kDaylightAlways;
  } else {
    config.daylight = kDaylightNone;
  }
  if (magnets & kMagnetSeconds) {
    config.seconds = base.seconds != kSecondsOff ? base.seconds : (uint8_t)kSecondsRipple;
  } else {
    config.seconds = kSecondsOff;
  }
  return config;
}

}  // namespace abimc
