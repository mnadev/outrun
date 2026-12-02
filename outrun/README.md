# Outrun — Horror Pacer for Pebble

![Outrun](../brand/png/outrun-banner-720x320.png)

A Pebble running pacer: your phone tracks GPS pace and distance, your watch
shows targets and buzzes when you drift off pace or heart rate.

## What it does

- **Phone → watch pace & distance** — PebbleKit JS uses the GPS chip's own
  speed reading when the phone provides it (steadier than speed worked out from
  positions), else a constant-velocity Kalman filter over the fixes. Distance is
  speed × time, so bends and GPS noise don't inflate it. Sent to the watch over
  Bluetooth. The watch shows "Acquiring GPS" until a real fix
  arrives instead of faking it, and **auto-pauses** when you stop.
- **On-watch HR** — Pebble Health (Pebble 2 / Time 2) samples heart rate during
  a run; zone shown on screen.
- **Vibration alerts** — Debounced buzzes when pace or HR leaves your target
  band (configurable in Settings).
- **The chase** — the stalker runs at your target pace from a 100 m head
  start; the chase meter shows the real gap in meters and the summary says
  whether you escaped. It only chases on steps with a pace target (not
  warmups, cooldowns or heart-rate steps). Theme voice and a chase heartbeat
  when you fall behind; inside 30 m the meter pulses. If it catches you the
  watch buzzes and the meter keeps flashing until you break free (run faster
  than target), and the summary counts the catches. A ghost rival races your
  last run (offline).
- **Structured plans** — Preset workouts (easy, tempo, zone 2) with segment
  targets; works offline with built-in defaults.

Works **standalone on the watch** without a server. Strava and cloud save are
optional extras that degrade gracefully when unavailable.

## Quick start

```bash
pebble build
pebble install --emulator basalt

cd test && make          # C unit tests
cd src/pkjs && npm test  # JS unit tests
```

Pair with the Pebble app on your phone. Pick **Quick Run** or a plan; the
ready screen shows your target and the stalker's head start, and SELECT
starts the run. The phone companion starts GPS when it receives the start
command. In the emulator the phone side simulates a run, since emulator GPS
never gets a usable fix.

## Controls

| Button | Action |
|--------|--------|
| **SELECT** | Start / pause / resume |
| **BACK** | Pause; press again while paused to finish (summary) |
| **SELECT (hold)** | Finish now (summary) |
| **UP / DOWN** | Faster / slower target pace (quick run; on the ready screen it's saved) |

The watch buzzes once when a run pauses (button or auto-pause), twice when it
resumes, and with a long pattern when a plan's last step is done.

Settings: stalker theme, units (km/mi), target pace and HR zone (both with
dial pickers), pace / HR alert toggles, accent color. Heart-rate rows only
appear on watches with Pebble Health; the accent only on color watches.

## Platforms

aplite, basalt, chalk, diorite, emery, flint — all build with `-Werror`.
Each layout (rect, round, large) is chosen at compile time, so every build
carries only its own.

aplite is tight on memory (24KB for code, data and heap together). The build
output's "Free RAM available (heap)" line says about 3.2KB today, but at run
time a list scrolling in Plans or Settings takes it down to about 0.5KB free,
its lowest point (measured in the emulator). Every byte of code comes off
that, so the touches that are only there to delight (the blinking eyes,
home-row icons, the pace stepper, drawn list rows with switches) compile out
on aplite (`UI_FRILLS` in `ui.h`): its lists are the system's. The home
wordmark is only in memory while home is on screen.

## Look

Everything sits on black, in the stalker's color: blood red for the Classic
Slasher, which is Outrun's own. The home screen carries the wordmark, whose
O hides the stalker's eyes (they open as home appears and blink now and
then), and the chase meter's stalker has the same eyes. Lists use the home
screen's rounded highlight, with switches for the alerts and the stalker
itself beside its name. The logo, launcher icon and app-store art come from
`brand/` (see `brand/README.md`).

## Architecture

Portable C core (`pace_engine`, `alert_engine`, `run_state`, `run_session`,
`plan`) behind `WatchInterface`; Pebble adapter in `pebble_watch.c`. Every
screen draws through `ui.c` (palette, fonts, bands, pickers, list rows, the
stalker glyph). Phone logic in `src/pkjs/` (`pace_calculator.js`, `gps_report.js`,
`index.js`). See `docs/PORTING.md`.

## License

MIT © 2026 Outrun
