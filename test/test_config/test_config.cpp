// Host-side unit tests for abimc_config. Run with: pio test -e native
#include <unity.h>

#include <string.h>

#include <abimc_config.h>

using namespace abimc;

void setUp(void) {}
void tearDown(void) {}

void test_default_config_is_valid_us_eastern(void) {
  const Config config = defaultConfig();
  TEST_ASSERT_TRUE(isValidConfig(config));
  const TimeZone zone = timeZoneFor(config);
  const EpochSeconds january = daysFromCivil(2026, 1, 15) * 86400;
  const EpochSeconds july = daysFromCivil(2026, 7, 15) * 86400;
  TEST_ASSERT_EQUAL_INT(-300, offsetMinutesAt(zone, january));
  TEST_ASSERT_EQUAL_INT(-240, offsetMinutesAt(zone, july));
  TEST_ASSERT_EQUAL_INT(12, config.noSignalHour);
}

void test_time_zone_for_each_daylight_rule(void) {
  const EpochSeconds january = daysFromCivil(2026, 1, 15) * 86400;
  const EpochSeconds july = daysFromCivil(2026, 7, 15) * 86400;
  Config config = defaultConfig();
  config.utcOffsetMinutes = 60;
  config.daylight = kDaylightNone;
  TEST_ASSERT_EQUAL_INT(60, offsetMinutesAt(timeZoneFor(config), july));
  config.daylight = kDaylightEu;
  TEST_ASSERT_EQUAL_INT(60, offsetMinutesAt(timeZoneFor(config), january));
  TEST_ASSERT_EQUAL_INT(120, offsetMinutesAt(timeZoneFor(config), july));
  config.daylight = kDaylightAlways;
  TEST_ASSERT_EQUAL_INT(120, offsetMinutesAt(timeZoneFor(config), january));
  TEST_ASSERT_EQUAL_INT(120, offsetMinutesAt(timeZoneFor(config), july));
}

void test_validation(void) {
  Config config = defaultConfig();
  config.utcOffsetMinutes = 841;
  TEST_ASSERT_FALSE(isValidConfig(config));
  config.utcOffsetMinutes = -721;
  TEST_ASSERT_FALSE(isValidConfig(config));
  config = defaultConfig();
  config.daylight = 4;
  TEST_ASSERT_FALSE(isValidConfig(config));
  config = defaultConfig();
  config.seconds = 3;
  TEST_ASSERT_FALSE(isValidConfig(config));
  config = defaultConfig();
  config.brightness = 0;
  TEST_ASSERT_FALSE(isValidConfig(config));
  config = defaultConfig();
  config.noSignalHour = 32;
  TEST_ASSERT_FALSE(isValidConfig(config));
  config.noSignalHour = 17;
  config.utcOffsetMinutes = 345;  // Nepal
  TEST_ASSERT_TRUE(isValidConfig(config));
}

void test_crc16_check_value(void) {
  TEST_ASSERT_EQUAL_INT(0x29B1, crc16((const uint8_t*)"123456789", 9));
}

void test_config_round_trip(void) {
  Config config;
  config.utcOffsetMinutes = -570;  // Marquesas: negative and not a whole hour
  config.daylight = kDaylightEu;
  config.seconds = kSecondsHands;
  config.brightness = 77;
  config.noSignalHour = 17;
  uint8_t blob[kConfigBlobSize];
  encodeConfig(config, blob);
  Config decoded = defaultConfig();
  TEST_ASSERT_TRUE(decodeConfig(blob, sizeof(blob), &decoded));
  TEST_ASSERT_EQUAL_INT(-570, decoded.utcOffsetMinutes);
  TEST_ASSERT_EQUAL_INT(kDaylightEu, decoded.daylight);
  TEST_ASSERT_EQUAL_INT(kSecondsHands, decoded.seconds);
  TEST_ASSERT_EQUAL_INT(77, decoded.brightness);
  TEST_ASSERT_EQUAL_INT(17, decoded.noSignalHour);
}

void test_decode_rejects_damage(void) {
  uint8_t blob[kConfigBlobSize];
  encodeConfig(defaultConfig(), blob);
  Config out = defaultConfig();
  out.noSignalHour = 3;  // sentinel: must survive every failed decode
  TEST_ASSERT_FALSE(decodeConfig(blob, kConfigBlobSize - 1, &out));
  // Any single flipped bit is caught.
  for (size_t byte = 0; byte < kConfigBlobSize; byte++) {
    for (int bit = 0; bit < 8; bit++) {
      uint8_t damaged[kConfigBlobSize];
      memcpy(damaged, blob, sizeof(damaged));
      damaged[byte] = (uint8_t)(damaged[byte] ^ (1 << bit));
      TEST_ASSERT_FALSE(decodeConfig(damaged, sizeof(damaged), &out));
    }
  }
  // Erased flash (all 0xFF) and zeroed storage are both "nothing stored".
  uint8_t erased[kConfigBlobSize];
  memset(erased, 0xFF, sizeof(erased));
  TEST_ASSERT_FALSE(decodeConfig(erased, sizeof(erased), &out));
  memset(erased, 0, sizeof(erased));
  TEST_ASSERT_FALSE(decodeConfig(erased, sizeof(erased), &out));
  // An intact blob holding an invalid configuration is rejected too.
  Config invalid = defaultConfig();
  invalid.seconds = 9;
  encodeConfig(invalid, blob);
  TEST_ASSERT_FALSE(decodeConfig(blob, sizeof(blob), &out));
  TEST_ASSERT_EQUAL_INT(3, out.noSignalHour);
}

void test_magnets_select_zone_daylight_and_seconds(void) {
  const Config base = defaultConfig();  // US rules, ripple
  Config custom = defaultConfig();
  custom.noSignalHour = 17;
  // No magnets: zone value 0 = UTC-12, standard time, no seconds.
  Config c = applyMagnets(0, base, custom);
  TEST_ASSERT_EQUAL_INT(-720, c.utcOffsetMinutes);
  TEST_ASSERT_EQUAL_INT(kDaylightNone, c.daylight);
  TEST_ASSERT_EQUAL_INT(kSecondsOff, c.seconds);
  TEST_ASSERT_TRUE(isValidConfig(c));
  // Zone 7 = UTC-5, with daylight and seconds magnets.
  c = applyMagnets((uint16_t)((7 << kMagnetZoneShift) | kMagnetDaylight | kMagnetSeconds), base, custom);
  TEST_ASSERT_EQUAL_INT(-300, c.utcOffsetMinutes);
  TEST_ASSERT_EQUAL_INT(kDaylightUs, c.daylight);
  TEST_ASSERT_EQUAL_INT(kSecondsRipple, c.seconds);
  // Extremes of the range, and every value in between is valid.
  TEST_ASSERT_EQUAL_INT(0, applyMagnets(12 << kMagnetZoneShift, base, custom).utcOffsetMinutes);
  TEST_ASSERT_EQUAL_INT(840, applyMagnets(26 << kMagnetZoneShift, base, custom).utcOffsetMinutes);
  for (uint16_t magnets = 0; magnets < 0x80; magnets++) {
    TEST_ASSERT_TRUE(isValidConfig(applyMagnets(magnets, base, custom)));
  }
  // Unused zone values keep the base offset.
  TEST_ASSERT_EQUAL_INT(-300, applyMagnets(27 << kMagnetZoneShift, base, custom).utcOffsetMinutes);
  TEST_ASSERT_EQUAL_INT(-300, applyMagnets(31 << kMagnetZoneShift, base, custom).utcOffsetMinutes);
  // Brightness and the flash hour always come from base.
  TEST_ASSERT_EQUAL_INT(12, c.noSignalHour);
  TEST_ASSERT_EQUAL_INT(255, c.brightness);
}

void test_magnets_fall_back_when_base_has_feature_off(void) {
  Config base = defaultConfig();
  base.daylight = kDaylightNone;
  base.seconds = kSecondsOff;
  const Config c = applyMagnets(kMagnetDaylight | kMagnetSeconds, base, base);
  TEST_ASSERT_EQUAL_INT(kDaylightAlways, c.daylight);
  TEST_ASSERT_EQUAL_INT(kSecondsRipple, c.seconds);
  base.seconds = kSecondsHands;
  TEST_ASSERT_EQUAL_INT(kSecondsHands, applyMagnets(kMagnetSeconds, base, base).seconds);
}

void test_custom_magnet_overrides_everything(void) {
  const Config base = defaultConfig();
  Config custom;
  custom.utcOffsetMinutes = -210;
  custom.daylight = kDaylightNone;
  custom.seconds = kSecondsHands;
  custom.brightness = 40;
  custom.noSignalHour = 17;
  const Config c =
      applyMagnets((uint16_t)(kMagnetCustom | (20 << kMagnetZoneShift) | kMagnetDaylight), base, custom);
  TEST_ASSERT_EQUAL_INT(-210, c.utcOffsetMinutes);
  TEST_ASSERT_EQUAL_INT(kDaylightNone, c.daylight);
  TEST_ASSERT_EQUAL_INT(kSecondsHands, c.seconds);
  TEST_ASSERT_EQUAL_INT(40, c.brightness);
  TEST_ASSERT_EQUAL_INT(17, c.noSignalHour);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_default_config_is_valid_us_eastern);
  RUN_TEST(test_time_zone_for_each_daylight_rule);
  RUN_TEST(test_validation);
  RUN_TEST(test_crc16_check_value);
  RUN_TEST(test_config_round_trip);
  RUN_TEST(test_decode_rejects_damage);
  RUN_TEST(test_magnets_select_zone_daylight_and_seconds);
  RUN_TEST(test_magnets_fall_back_when_base_has_feature_off);
  RUN_TEST(test_custom_magnet_overrides_everything);
  return UNITY_END();
}
