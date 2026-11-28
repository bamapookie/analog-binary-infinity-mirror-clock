# abimc_render

Pure, framework-agnostic rendering for the clock. No Arduino or FastLED
dependency, so it builds and unit-tests on a host (`pio test -e native`) and
compiles to WebAssembly for the simulator.

It turns a time of day into the colour of every LED:

- `computeHandAt()` / `computeHand()` — which LEDs a hand lights and how much to
  fade its two edge LEDs, for smooth sub-pixel motion.
- `cyclePhase()` — where a hand with a power-of-two period points within a
  60-minute / 24-hour / 60-second cycle, including the catch-up that lands it on
  the top of the ring as the cycle ends.
- `slewToward()` — capped-speed motion, so a hand never jumps.
- `hueToRgb()` / `blendOver()` — the colour wheel and hand stacking.
- `Face` — all the hands on all six rings: `renderTime()` for the time,
  `renderNoSignal()` for the unset flash. A `FaceSpec` describes the rings (LED
  count, which LED is at the top, direction), hand widths, slew speed and
  seconds display.

The firmware copies the resulting `Rgb` buffer to its FastLED strands and does
nothing else. See [`docs/DESIGN.md`](../../docs/DESIGN.md) for the rules these
functions implement.
