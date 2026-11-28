# Roadmap

This project is being resurrected. This document tracks the plan so the context
isn't lost again. Items are grouped into tracks; tracks can progress in parallel.

## Guiding principles

- **GPS-first, offline-first.** A big part of the appeal is that the clock needs
  no Wi-Fi and never needs to be set. It should work anywhere on Earth out of the
  box. Network time (NTP) may be added later as an *optional* convenience, never a
  requirement.
- **Losing power or signal is a feature.** With no valid time data, the clock
  should flash `12:00` like an old VCR until it reacquires a fix. (The firmware
  already approximates this in `set12oClock()`; finishing/polishing this is a
  firmware task.)
- **Unreadable on purpose.** The whole point is a clock that is hard to read but
  still gives an analog sense of time passing.
- **Outsource fabrication, minimize hand-assembly.** The maintainer is strong on
  software but not on hands-on building, so prefer designs that can be
  manufactured and assembled by a service (PCB assembly / printed enclosures)
  rather than hand-soldered or hand-fitted — as long as it stays reasonably
  inexpensive at hobby quantities. Concretely: favor turnkey **PCBA** (board +
  parts placed and reflowed by the fab), off-the-shelf modules over discrete
  bring-up, connectors/sockets over soldered-in wiring, and enclosure processes
  available from print/CNC service bureaus over methods needing a home shop. The
  CERN-OHL-S license already permits third parties (including fab houses) to make
  the hardware, so this is purely a design-choice principle. Avoid low-volume
  injection molding and anything that only pencils out at industrial quantities.

## Track A — Repository & firmware hygiene

- [x] Remove EAGLE autosave/backup cruft and IDE files from version control.
- [x] Fix the non-compiling `adafruit_strand_test` sketch and the duplicated
      block in `fastled_strand_test`.
- [x] Move dev sketches out of `test/` (reserved for unit tests) into `examples/`.
- [x] Add dual licensing (MIT firmware + CERN-OHL-S hardware).
- [x] Add continuous integration that builds the firmware with PlatformIO.
- [ ] Pin `lib_deps` and platform versions for reproducible builds.
- [ ] **Produce manufacturing outputs for the existing board** so it can be sent
      to a PCBA service without a home shop: export Gerbers + drill, an
      assembly-house BOM, and a centroid/pick-and-place (CPL) file from the EAGLE
      design, and check them into `pcb/`. (Needs EAGLE/CAD tooling; first step
      toward the outsource-fabrication principle.)
- [x] **Firmware correctness pass** (from the resurrection audit): ISR-shared
      state, the torn-read guard, out-of-bounds seconds rendering, the
      never-fed leap-second bookkeeping and the half-written seconds ripple
      are all resolved — the last two by the Track B rewrite.

## Track B — Library extraction (done, untested on hardware)

The monolithic `main.cpp` is now glue over four pure libraries, each unit tested
on a PC with `pio test -e native`. [`docs/DESIGN.md`](docs/DESIGN.md) describes
the behaviour they implement; the [simulator](docs/simulator.html) runs them in
a browser.

- [x] `abimc_time` — civil calendar, time zones with daylight-saving rules, and
      `Timekeeper`: a leap-second-aware, sub-second UTC clock disciplined by PPS
      and labelled by whatever source is available (GPS today; NTP/RTC later).
- [x] `abimc_nmea` — NMEA framing, ZDA/RMC time, PMTK667 leap-second data, and
      `GpsLink`, which re-probes and reconfigures the module until it answers
      (fixes the cold-start reset, issue #3).
- [x] `abimc_render` — hand geometry, the catch-up rule, capped-speed slewing,
      leap-second pacing, stacked hands, both seconds displays, the
      configurable no-signal flash.
- [x] `abimc_config` — settings model, stored form, provisional magnet mapping.
- [x] `abimc_pcb` — unchanged; versioned per board revision.

Still open:

- [ ] **Run it on the real clock.** Nothing in this track has been on hardware.
      Things only hardware can answer: whether the GPS recovery sequence works
      on the XA1110 as documented, the PMTK667 reply's exact scaling, how the
      ripple and the stacked hands look through the mirror, and frame time at
      50 Hz.
- [ ] **Settle the open decisions** listed at the end of `docs/DESIGN.md`
      (seconds display, the two hands that sweep at the hour, slew speed,
      holdover, daylight magnet).
- [ ] **Persist settings.** `abimc_config` produces a checked 10-byte blob;
      choose where it lives (the ItsyBitsy's SPI flash, or FlashStorage) and add
      a serial command to change it without reflashing.
- [ ] **Custom profile.** The `North_America/Margaritaville` profile (flashing
      17 instead of 12) is expressible as a `Config` but not yet defined.

## Track C — Hardware v2 (deferred; no hardware change yet)

Captured for when we're ready. Current decision is to **keep the existing
ItsyBitsy M4 hardware** and do the software work first. Design this revision for
**turnkey manufacturing** per the outsourcing principle: one assembled PCB from a
PCBA service rather than a dev board plus hand-wiring.

- **MCU candidates if/when we revise:** ESP32-S3 (Wi-Fi/BLE, NTP, OTA, BLE config)
  or RP2350/Pico 2 W (PIO-driven LEDs, deterministic timing). Either would keep
  GPS as the primary, offline time source per the guiding principles. **Prefer a
  bare module the fab can place** (e.g. ESP32-S3-WROOM, RP2350 + flash) so there
  is no separate dev board to hand-solder; pick parts from the assembler's
  standard library (e.g. JLCPCB basic/extended) to keep PCBA cheap.
- **LEDs:** stay with APA102-class (separate clock line = high PWM refresh and
  global brightness, which makes smooth moving hands look good). Move to the
  smaller APA102-2020 / SK9822 package to enable the desk-size shrink; custom
  flex-PCB rings at small diameters — and have the **LEDs placed by the fab**
  (hand-placing hundreds of 2020 parts is exactly what we're trying to avoid).
- **GPS:** upgrade the 6-year-old MTK3339/XA1110 to a u-blox MAX-M10S — better
  sensitivity, lower power, still has PPS, and reports current + pending leap
  seconds directly (UBX-NAV-TIMELS), which would greatly simplify the leap-second
  code. A drop-in **castellated GPS module** the assembler can reflow is ideal.
- **RTC:** add a battery-backed DS3231 so time survives power loss without
  reacquiring a fix. Use a battery **holder/socket**, not a soldered-in cell.
- **Power:** budget carefully — 504 APA102 at full white is a theoretical ~30 A;
  rely on brightness limiting and the sparse hands-only display. Use a standard
  barrel-jack/USB-C input module so power is plug-in, not wired.
- **Assembly aim:** the only manual steps should be plugging the ring PCBs into
  the main board via connectors and closing the enclosure — no soldering.

## Track D — Desk-sized enclosure (future)

The original clock was too big. Shrink it to a desk-sized unit, using enclosure
processes available from **online print/CNC service bureaus** (FDM/SLA 3D
printing, laser-cut acrylic) rather than anything needing a home workshop.

- Recompute ring radii for a ~100-150 mm diameter target.
- Smaller infinity-mirror stack and a 3D-printed housing — order prints from a
  service (e.g. JLCPCB/PCBWay 3D printing, Craftcloud, SendCutSend for acrylic)
  and design for that process (tolerances, no support-heavy geometry, snap-fits
  or screw bosses instead of glue where possible).
- Let this constrain the Track B/C PCB so the electronics are designed for
  desk-scale ring counts up front, even if the first v2 build is larger.
- Keep the parts count low and the assembly tool-free so a non-handy builder can
  finish it from manufactured parts.

## Track E — Magnet-based configuration (future)

Configure the clock by dropping small magnets into recesses molded into the 3D
printed back panel. Magnets are non-volatile with no battery, so configuration
survives power loss inherently. The recesses are printed into the housing (a
service print), and the Hall sensors are placed by the PCBA, so this needs no
hand-assembly.

- **Sensing:** digital Hall-effect sensors (e.g., DRV5032), one per recess; use
  *omnipolar* parts so magnet orientation doesn't matter. Route many sensors
  through an I2C I/O expander (MCP23017) or analog mux to save GPIO.
- **Dial option:** a single 3D Hall sensor (TLV493D / MLX90393) under a rotatable
  magnet senses angle — e.g., rotate to dial in a UTC offset.
- **Proposed config bits:**
  - 1 recess = seconds hand on/off.
  - 1 recess = DST on/off.
  - A small group of recesses (binary) or a Hall dial = timezone / UTC offset.
  - 1 recess = "use custom profile", loading a personal timezone
    (e.g. `North_America/Margaritaville`) defined once over BLE/serial and saved.
