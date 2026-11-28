# Design

How the clock is meant to behave, and where in the code each behaviour lives.
[`ROADMAP.md`](../ROADMAP.md) says what is still to do; this says what has been
decided. To see any of it move, open the [simulator](simulator.html), which runs
this same code.

## Reading the clock

Six concentric LED rings sit between two mirrors. A lit LED repeats into the
mirror and draws a line toward the centre: a hand.

- Each ring stands for one binary digit. The outermost ring is worth 1, the next
  2, then 4, 8, 16, and the innermost 32.
- The face carries two marks: **0** at the top and **1** at the bottom. Hands
  turn clockwise, and a hand's bit is **the last mark it passed** — so a hand
  anywhere on the right-hand side reads 0 and anywhere on the left reads 1.
- **Minute hands** are narrow and appear on all six rings (0–59 needs six bits).
  **Hour hands** are three LEDs wide and appear on the outer five (0–23 needs
  five).
- Each hand goes round once per two units of its digit: the 1s minute hand once
  every 2 minutes, the 32s minute hand once every 64. That is the analog part —
  a hand's position within its half shows how soon its bit will flip.

So 12:30 is hours `01100` and minutes `011110`: the 4s and 8s hour hands and
the 2s–16s minute hands are on the left.

## Motion rules

All of this is `abimc_render`: `cyclePhase()`, `slewToward()` and `Face`.

### Every hand points up at the top of the cycle

Hands have power-of-two periods, but hours have 60 minutes and days 24 hours, so
the last revolution of each cycle is cut short. Left alone, the 64-minute hand
would be four minutes short of the top at `:00`.

The rule: a hand runs at normal speed until it passes the **bottom** of its final
revolution, then speeds up just enough to reach the top exactly as the cycle
ends. Speeding up only after the 1 mark means the hand's 0/1 reading is never
wrong.

| Hand | Final revolution | What happens |
| --- | --- | --- |
| 2 and 4 minute | whole | nothing to fix |
| 8 minute | `:56`–`:60` ends at the bottom | sweeps the remaining half turn after `:00` |
| 16 minute | `:48`–`:60` | 2× speed from `:56` |
| 32 minute | `:32`–`:60` | 1.33× speed from `:48` |
| 64 minute | `:00`–`:60` | 1.14× speed from `:32` |
| 2, 4 and 8 hour | whole | nothing to fix |
| 16 hour | `16:00`–`24:00` ends at the bottom | sweeps the remaining half turn after midnight |
| 32 hour | `00:00`–`24:00` | 2× speed from `16:00` |

Second hands (when enabled) follow the minute-hand rows, in seconds.

The two "ends at the bottom" hands cannot be sped up without reading as 1 while
their bit is 0, so they are left to the next rule.

### Hands never jump

Every hand is moved toward its target at no more than `maxHandSpeed` (one turn
in six seconds by default; the fastest hour or minute hand normally takes two
minutes). It goes clockwise, like a clock; it only steps back when the target
is less than a quarter turn behind, which is what a small time correction
looks like. In steady state the hand
is simply on its target. The cap only shows when the target itself jumps:

- the first time fix after power-on (hands sweep from the flashed 12:00),
- a time correction,
- a daylight-saving change,
- the two cut-short hands above (a three-second half turn).

Second hands get a cap of three times their own normal speed.

### Leap seconds

`Timekeeper` knows the length of the current minute (61 seconds when a leap
second is inserted). `pacedMillisOfDay()` stretches that minute onto the usual
60 000 units, so every hand runs 60/61 as fast for that one minute and still
lands on the boundary.

### Stacking

Hour hands are drawn first and minute hands painted over them, not added. The
hour hand is wider, so it stays visible either side of a minute hand lying on
top of it, and the colours do not mix into something that is neither.

### Seconds

Two displays are implemented; `Config::seconds` chooses.

- **Ripple** (default): at the start of each second, two wavefronts leave the
  minute hand on every ring whose bit is set in the seconds count, travel five
  LEDs each way over half a second, and fade. The pattern of rings that ripple
  is the seconds in binary.
- **Hands**: a third, pale, hand per ring with periods of 2–64 seconds.

### No signal

Until the clock has been told the time it flashes 12:00 like an unset VCR: each
hand straight up or straight down for its bit, lit for 512 ms of every 1024. The
hour is configurable (`Config::noSignalHour`) so a custom profile can flash 17
instead — it's five o'clock somewhere.

### Colour

One colour wheel turns every 8.192 s. Each ring is 32 hue steps from the next,
and on a ring the hour hand, seconds and minute hand sit at offsets 0, 96 and
160, so a ring's hands never share a colour.

## Timekeeping

`abimc_time::Timekeeper`.

- The GPS **PPS edge** marks the start of each second. A **time label** (from an
  NMEA sentence a few hundred milliseconds later) says which second that was.
- Each PPS edge snaps the clock's second boundary to it, so drift in the MCU's
  oscillator never accumulates beyond one second's worth. Missed edges are
  stepped over; a glitch that rounds to zero seconds is ignored.
- A label that agrees with the clock changes nothing. One that disagrees resets
  it (and the hands slew).
- With no PPS, labels are pinned to their arrival time instead (so the clock
  runs a fraction of a second late); the first PPS edge to return is taken as
  the start of the next second. With nothing at all, the clock free-runs on the
  MCU's millisecond counter.
- A label is accepted whether or not the receiver has a fix, as long as its date
  is plausible: a module with a backup battery knows the time before it knows
  where it is.
- After six hours of hearing nothing from the time source, the clock declares
  itself unset and returns to the 12:00 flash.

### GPS

`abimc_nmea`.

- Time is taken from **ZDA** or **RMC** sentences, any talker ID. Dates before
  2025 or after 2079 are rejected: MediaTek modules report 1980 or 2080 until
  they know better.
- `GpsLink` supervises the module. When nothing intelligible has arrived it has
  the firmware send the baud-rate command at the module's power-on rate (9600),
  return to 115200 and send the configuration, every two seconds until the
  module answers, then send the configuration once more to be sure it landed. The MediaTek baud setting is not saved across a power cycle,
  and the module boots more slowly than the MCU; this is what used to require a
  manual reset after a cold start
  ([#3](https://github.com/bamapookie/analog-binary-infinity-mirror-clock/issues/3)).
- Every ten minutes the firmware asks for the GPS UTC parameters (`$PMTK667`).
  A pending leap second is scheduled only if the reply's day-of-week and week
  number both match the next 30 June or 31 December; anything inconsistent is
  ignored and the clock falls back to being corrected by the next label.

## Settings

`abimc_config`. A `Config` holds the standard-time UTC offset, a daylight rule
(none / US / EU / always +1 h), the seconds display, brightness and the
no-signal hour. It has a 10-byte stored form with a CRC.

The firmware currently uses `defaultConfig()` (US Eastern, ripple). Not yet
built: somewhere to store the blob, and a way to change it without reflashing.
`applyMagnets()` implements the Track E proposal for magnet recesses and is
provisional until the back panel exists.

## Open decisions

These are choices the code currently makes one way that deserve a look in the
simulator:

1. **Seconds display.** Ripple or hands as the default? Both are a setting, but
   the magnet layout has one "seconds on" recess.
2. **The two cut-short hands.** The 8-minute hand sweeps half a turn at every
   `:00`, the 16-hour hand at midnight. The alternative is to let them run fast
   through their last half turn and read wrong for a while before the boundary.
3. **Slew speed.** One turn in six seconds is a guess at "brisk but visible".
4. **Holdover.** Six hours of free-running before giving up. The MCU's
   oscillator is not a timekeeping reference, so expect seconds of drift per
   hour without GPS.
5. **Daylight magnet.** "Follow the stored rule" or "add an hour now"?

## Hardware notes for the desk-sized revision

Nothing here is built; it is arithmetic to size Track C/D.

**Ring diameters.** The six rings have 24·k LEDs (k = 6…1), so at one LED pitch
`p` on every ring the diameters are `24·k·p/π` and the rings sit `24·p/2π`
apart.

| LED pitch | Outer ring (144) | Inner ring (24) | Ring spacing | Notes |
| --- | --- | --- | --- | --- |
| 6.94 mm | 318 mm | 53 mm | 26.5 mm | 144 LED/m strip: the original build |
| 3.5 mm | 160 mm | 27 mm | 13.4 mm | APA102-2020, relaxed placement |
| 3.0 mm | 138 mm | 23 mm | 11.5 mm | APA102-2020 |
| 2.5 mm | 115 mm | 19 mm | 9.5 mm | APA102-2020, tight |

A 100–150 mm face therefore needs 2020-size LEDs at a 2.5–3.2 mm pitch with the
ring counts unchanged. `FaceSpec` takes the counts, the top LED and the direction
per ring, so a different layout is a data change.

**Power.** The display is sparse: at most 5 hour hands × 4 LEDs, 6 minute hands
× 2, and 6 ripples × 4 — about 56 LEDs lit, most of them at one or two colour
channels. Assuming 20 mA per channel that is roughly 1–2 A in normal use and
3.4 A if every lit LED were full white, plus about 1 mA standby for each of the
504 LEDs. A 5 V 4 A supply covers it; the theoretical 30 A for all LEDs at full
white never occurs. Check the standby figure against the chosen LED's datasheet.
