# abimc_config

The clock's user settings; pure and unit tested on a host.

- `Config`: UTC offset, daylight rule, seconds display, brightness, and the hour
  flashed while the time is unknown. `defaultConfig()` is US Eastern.
- `timeZoneFor()`: the `abimc_time` zone a configuration describes.
- `encodeConfig()` / `decodeConfig()`: a 10-byte stored form with a version and
  CRC. Where the bytes are kept is up to the firmware (not implemented yet).
- `applyMagnets()`: resolves the settings selected by the magnet recesses on the
  back panel. The bit layout is provisional (ROADMAP Track E).
