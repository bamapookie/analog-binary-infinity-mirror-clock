# abimc_time

Pure timekeeping for the clock; no Arduino dependency, unit tested on a host.

- Civil-calendar helpers: `toEpoch()`, `fromEpoch()`, `daysFromCivil()`.
- `TimeZone` and `offsetMinutesAt()`: a UTC offset with optional
  daylight-saving change rules (`usZone()`, `euZone()`, `fixedZone()`).
- `Timekeeper`: a sub-second UTC clock. Feed it PPS edges (`onPps()`, safe to
  call from an interrupt) and time labels (`onTimeLabel()`); read it with
  `snapshot()`. It free-runs when the source goes quiet, steps over missed
  edges, stretches or shortens a leap-second minute (`setPendingLeap()`), and
  declares itself unset after a holdover period.
- `pacedMillisOfDay()`: local time of day for the renderer, with leap-second
  minutes scaled to the usual length.

When `onPps()` is called from an interrupt, call every other `Timekeeper`
member with that interrupt masked.
