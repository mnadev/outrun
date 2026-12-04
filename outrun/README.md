# Outrun — Horror Pacer for Pebble

![Outrun](../brand/png/outrun-banner-720x320.png)

A Pebble running pacer: your phone tracks GPS pace and distance, your watch
shows targets and buzzes when you drift off pace or heart rate.

## What it does

- **Phone → watch pace & distance** — PebbleKit JS uses the GPS chip's own
  speed when the phone provides it, else a Kalman filter over the fixes, with
  their accuracy as the noise. Whether you're moving has hysteresis: with the
  chip's speed, moving at 0.8 m/s and still after two readings under 0.5;
  without it, net displacement over a trailing window, so a walk, a stop at a
  light and standing still are told apart. No distance is counted while still.
  Fixes far from the filter's prediction are rejected; three that agree
  restart the stretch there without counting the jump. A manual pause turns
  the phone's GPS off; auto-pause keeps it on to see you start again.
- **The chase** — the stalker runs at your target pace from a 100 m head
  start. The gap is your meters minus its meters (the phone's distance against
  the target over running time), counted as each pace arrives: it holds
  through GPS and Bluetooth gaps (up to 30 s is charged when data returns,
  longer is forgiven), and a late GPS lock or a resume costs nothing. It only
  chases on steps with a pace target. Theme voice and a heartbeat when you fall
  behind; inside 30 m the meter pulses. If it catches you the watch buzzes and
  the summary counts the catches. A ghost rival races your last run (offline).
- **Calm alerts** — pace alerts follow a smoothed pace and only clear once
  you're back inside the band by a margin, so noise doesn't nag; a real
  slowdown still buzzes within 25 s.
- **Heart rate** (Pebble Health) — the bpm with its zone (Z1-Z5 from your max
  heart rate), time in zone on the summary, and alerts when you leave your HR
  band. On a Pebble Time 2 or Pebble 2 Duo the ready screen also checks your
  heart-rate variability (about a minute of beats, as RMSSD) against your
  usual: a low reading is a hint to take it easy.
- **The watch's pedometer** — learns your stride from good GPS, keeps the
  distance moving through GPS gaps (the longer of the steps' distance and the
  phone's straight line stands), and a running cadence keeps auto-pause from
  stopping a runner the phone thinks has stopped.
- **One run record** — when you stop, the phone saves what the watch showed:
  moving time, distance, average heart rate and time in zone, cadence,
  catches, and the whole GPS track.
- **Phone status** — when pace stops, the run screen says whether it's the
  phone: "NO PHONE" (out of reach), "PHONE GPS OFF", or "CHECK PHONE" (a locked
  iPhone stops the Pebble app's GPS). An app restarted mid-run is told to
  resume.
- **Structured plans** — preset workouts (easy, tempo, intervals, zone 2),
  sent with retries; the watch asks again for any that didn't arrive.

Works **standalone on the watch** without a server. Strava and cloud save are
optional extras that degrade gracefully when unavailable.

## Quick start

Needs Pebble SDK 4.44 or later (`pebble sdk install 4.44`, with pebble-tool
5.1 or later) for the heart-rate-variability API.

```bash
pebble build
pebble install --emulator basalt

cd test && make          # C unit tests, incl. comm.c over an AppMessage fake
cd src/pkjs && npm test  # JS unit tests and seeded GPS accuracy scenarios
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

Settings: stalker theme, units (km/mi), target pace, HR zone and max heart
rate (dial pickers), pace / HR alert toggles, accent color. Heart-rate rows
only appear on watches with Pebble Health; the accent only on color watches.

## Platforms

aplite, basalt, chalk, diorite, emery, flint — all build with `-Werror`.
Each layout (rect, round, large) is chosen at compile time, so every build
carries only its own.

aplite is tight on memory (24KB for code, data and heap together). The build
output's "Free RAM available (heap)" line says about 3.5KB today; at run time
a list scrolling in Plans or Settings is its lowest point, about 1KB free
(measured in the emulator). Every byte of code comes off that, so on aplite
the touches that are only there to delight (the blinking eyes, home-row
icons, the pace stepper, drawn list rows with switches) compile out
(`UI_FRILLS` in `ui.h`), and so does everything that needs Pebble Health or
memory it hasn't got: heart rate, zones, HRV, the pedometer, the run record,
the plan-menu requests and the phone-GPS bands. The home wordmark is only in
memory while home is on screen.

## Look

Everything sits on black, in the stalker's color: blood red for the Classic
Slasher, which is Outrun's own. The home screen carries the wordmark, whose
O hides the stalker's eyes (they open as home appears and blink now and
then), and the chase meter's stalker has the same eyes. Lists use the home
screen's rounded highlight, with switches for the alerts and the stalker
itself beside its name. The logo, launcher icon and app-store art come from
`brand/` (see `brand/README.md`).

## Architecture

Portable C core behind `WatchInterface` (`pace_engine` for the chase,
`alert_engine`, `auto_pause`, `run_state`, `run_session`, `plan`, `hr_stats`
for zones, `readiness` for HRV, `steps` for the pedometer, `run_summary` for
the record sent to the phone), host-tested with Unity; the Pebble adapter is
`pebble_watch.c` and `hr_monitor.c`, and `comm.c` is tested on the host over
a fake of the SDK's AppMessage. Every screen draws through `ui.c` (palette,
fonts, bands, pickers, list rows, the stalker glyph). Phone logic is in
`src/pkjs/` (`pace_calculator.js`, `gps_report.js`, `run_record.js`,
`plan_sync.js`, `index.js`), with seeded GPS scenarios in
`__tests__/gps_accuracy.test.js`. See `docs/PORTING.md`.

## License

MIT © 2026 Outrun
