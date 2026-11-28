# Simulator

A browser simulation of the clock face that runs the **real firmware libraries**
(`lib/abimc_time`, `lib/abimc_render`, `lib/abimc_config`) compiled to
WebAssembly. Nothing about the hands is reimplemented in JavaScript: the page
only plays the hardware around the libraries — it delivers a PPS edge every
simulated second, a time report every ten, and draws the pixels the renderer
returns, with their mirror reflections.

Open [`docs/simulator.html`](../../docs/simulator.html) in any browser. It is a
single self-contained file.

Useful things to try:

- **10 s before the hour / midnight** — watch the hands that were sped up arrive
  at the top together, and the one that was cut off at the bottom sweep round.
- **Leap second** — the minute lasts 61 seconds and the hands still land.
- **Power cycle** — the 12:00 flash, then the sweep to the real time.
- **Signal off at 3600×** — free-running, then giving up after six hours.
- **Seconds: Off / Ripple / Hands** — the two candidate seconds displays.

## Rebuilding

After changing the libraries, `sim.cpp` or `page.html`:

```sh
python3 tools/simulator/build.py
```

This needs `clang++` with the `wasm32` target and `wasm-ld` (the `clang` and
`lld` packages on most Linux distributions). It regenerates
`docs/simulator.html`; commit the result.

| File | Purpose |
| --- | --- |
| `sim.cpp` | Exports a small C interface over `Timekeeper` and `Face`. |
| `page.html` | The page: canvas drawing, read-out, simulated GPS. |
| `build.py` | Compiles, embeds the WebAssembly, writes `docs/simulator.html`. |
