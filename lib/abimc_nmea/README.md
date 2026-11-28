# abimc_nmea

Pure NMEA 0183 handling for the GPS time source; no Arduino dependency, unit
tested on a host.

- `NmeaReader`: feed it received characters; it hands back complete sentences
  whose checksum verified, split into fields.
- `parseZda()` / `parseRmc()`: a UTC time label from either sentence (any talker
  ID), rejecting malformed fields and implausible dates.
- `parseUtcCorrection()` / `pendingLeapSecond()`: decode the MediaTek
  `$PMTK001,667,...` reply and work out whether it announces a leap second
  still to come.
- `GpsLink`: decides when the module needs recovering (default-baud probe plus
  configuration), reconfiguring, or asking for leap-second data. The firmware
  performs the actions; this class only decides.
- `formatNmea()` / `nmeaChecksum()`: build commands.

The PMTK667 field layout comes from MediaTek documentation and has not been
checked against a real module; `pendingLeapSecond()` cross-checks the data
against the calendar and ignores anything inconsistent.
