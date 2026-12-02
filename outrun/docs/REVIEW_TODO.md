# Outrun — Adversarial Review: TODO

Remaining findings from the adversarial review, prioritized.

## Logo and look (2026-12-02)

New logo, launcher icon and app-store art (`brand/`), and every screen
restyled around it. Checked in the emulator on aplite, basalt, chalk,
diorite and emery (aplite's emulator booted this time).

- **aplite's real heap floor.** A throwaway probe logging `heap_bytes_free()`
  twice a second, run through every screen, found aplite's lowest point is a
  list scrolling in Plans or Settings: 740 bytes free before this round
  (1.9KB at home, 1.7KB during a run). The first version of the new look
  added ~640 bytes of code there and the Plans list crashed the app on its
  first scroll. With the drawn list rows, row icons, pace stepper and blinking
  eyes compiled out on aplite (`UI_FRILLS`), the same route, scrolling both
  lists back and forth, now bottoms out at 512 bytes free with no fault (home
  1.2KB with the wordmark loaded, a run 1.5KB). Anything new on aplite comes
  straight off that 512.
- Launcher icon checked in the basalt and diorite launchers. aplite's
  emulator has no launcher to look at (its SDK watchface opens the app), so
  aplite's 1-bit icon is unverified there; it's the same file diorite shows.

## Pace and distance accuracy (2026-11-02)

Measured on simulated runs through the real code (1 fix/s, ~3 m GPS noise):

- **Distance ran long** (+5% on a noise-free 400 m track, +6-16% with noise;
  the filter overshoots every bend). It's now speed x time between fixes,
  and the straight line across a gap (where you may have stopped). After a
  gap the filter restarts from the previous fix, so it doesn't coast on a
  stale speed. Positions only: within ~1-4%.
- **Pace jittered ±27-49 s/km** against the app's ±10 s/km bands. The phone's
  GPS chip speed (coords.speed, Doppler) is now used when the phone provides
  it: ±11 s/km, surges in 3 s, distance within 0.5%, stops noticed in 7 s.
  A phone has to report a real speed once before its readings are trusted
  (some report 0 for "unknown"), and a lone 0 straight after running speed
  is treated as a glitch.
- **Unverified on hardware:** whether the Pebble phone apps pass
  coords.speed through to PebbleKit JS. If they don't, the app falls back to
  positions (distance fixed, pace still jittery). Check by logging
  `position.coords.speed` on a short walk.

Getting caught now buzzes (once per catch; you must get 10 m clear before
another counts), the meter keeps flashing while caught, and an escaped
summary says how many times you were caught.

## Fixed in the bugs + redesign round (2026-11-01)

- **P0: build broken.** `package.json` version `1.0.1`: Pebble needs a patch
  of 0. Now `1.1.0`.
- **P1: runs auto-paused while acquiring GPS** (and whenever GPS degraded).
  The phone reported "not moving" for every rejected fix. `gps_report.js` now
  reports only fixes it used, and only once there's a velocity.
- **P1: BACK ended a live run on one press.** BACK now pauses (or holds an
  auto-pause); a second press while paused finishes. Hold SELECT still ends.
- **P1: the chase depended on GPS message rate** and was absurdly fast (30
  s/km slow closed the whole head start in ~17 s). The stalker now runs at
  your target pace, the gap changes by the real speed difference each second,
  and the summary verdict comes from the final gap (it used to be an
  average-pace threshold that could contradict the meter).
- **P1: stale pace kept buzzing.** After GPS dropped, the last pace kept
  firing pace alerts and the chase heartbeat. Both now need a live pace.
- **P1: warmups, cooldowns and heart-rate steps were chased** at the previous
  target. The stalker now only runs on steps with a pace target.
- **P1: UP/DOWN before starting was thrown away** on start. The ready screen
  now saves the chosen target.
- **P1: distance covered while paused was added on resume** (phone). The next
  fix after a resume now starts a fresh stretch.
- **P2:** no buzz when a plan finished, or on pause/resume; summary average
  pace showed `0:00` with no GPS; plan steps showed raw seconds/meters; ghost
  track saved rejected fixes; ghost kept running while you were paused;
  corrupted ghost storage could stop GPS from starting; the emulator's debug
  GPS simulator never ran (and its pace drifted without bound).
- **Redesign:** new home, ready, run, summary, plans, settings and picker
  screens drawn through `ui.c`; HR zone gets a dial picker instead of
  SELECT/long-press stepping; plans open on a ready screen instead of starting
  at once; heart-rate UI is compiled out on aplite (no Pebble Health).

Emulator pass (2026-11-02) on basalt, chalk, diorite, emery and flint: every
screen (home, ready, live, paused, summary, plans, plan steps, settings, both
pickers, ghost race). It found and fixed:

- **Finishing a run crashed the emulator's phone side** once a run had enough
  GPS points to save as a ghost: the ghost was named with
  `toLocaleDateString()`, which kills the emulator's JS engine (no locale
  data). Now an ISO date.
- The heart-rate picker's three-digit dials ran off a 144px screen.
- Plan step text was cut off by the heart rate (now left out on plan runs),
  and "WARMUP" appeared three times; the band now says "STEP 1 OF 12".
- The ghost label lost its tail to a "vs " prefix; the phone now sends
  display-ready rival text.
- The paused screen showed a stale heart rate.

Still unverified: aplite. Its emulator doesn't boot on this machine, so its
runtime heap is estimated from diorite (about 4KB free at build time).
(Since measured in its emulator: see "Logo and look" above.)

Emulator tip: other sessions may run the same Pebble emulators. Running with
a private `HOME` (and `TMPDIR`) gives this session its own emulator storage
and registry, so instances can't overwrite each other's flash. With `--vnc`
every emulator takes VNC display :1, so run one platform at a time.

## Fixed in the previous review round

- **P0: watch→phone AppMessage keys never matched.** The C app sends raw integer
  keys (`comm.c` `KEY_COMMAND = 3`, `KEY_TARGET_PACE = 1`), but the SDK assigns
  named keys at base 10000 (`build/appinfo.json`: `COMMAND = 10003`). PebbleKit
  JS surfaces an unmapped inbound key as the integer string (`e.payload["3"]`),
  so `watch_commands.js` reading `payload.COMMAND` was always `undefined` — every
  Start/Stop/Pause/Resume and target-pace message from the watch was dropped, so
  a paired phone never started GPS. Now reads the raw integer key (name accepted
  too); test covers the real on-device numeric payload.
- **P1: phone clobbered the watch's target pace.** `sendPaceUpdate` echoed the
  phone's `targetPace` back every GPS update and `comm.c` applied it. The watch
  owns target pace; the phone no longer sends it, and the now-dead inbound
  `TARGET_PACE` handler on the watch was removed.
- **P2: summary average pace was always labelled "/km".** Now suffixed `/mi` or
  `/km` per unit (`run_window.c`).
- **GPS distance/pace robustness** (`pace_calculator.js`): replaced the flat
  100 m jump cap (which dropped legitimate movement across a sparse GPS gap) with
  a speed-based reject (>12.5 m/s between fixes); added a 2 m stationary-jitter
  floor; and reject out-of-order/duplicate timestamps (no more div-by-zero / pace
  spikes). New jest coverage.
- **GPS Kalman smoothing** (`gps_kalman.js`): a constant-velocity Kalman filter
  now smooths fixes; distance accumulates between smoothed positions and pace
  comes from the velocity estimate. Smoother pace = fewer false band buzzes, and
  noisy-track distance error drops from naive's ~+43% to ~-11% with no bias on a
  clean track. Tuned (accelNoise 0.4) and tested (filter + integration suites).
- **Honest GPS state** (`run_window.c`): before a real fix arrives the watch no
  longer shows the target as if it were live pace; it shows `--:--` with
  "Acquiring GPS" -> "No GPS signal" (>30s) -> "GPS lost" (feed stale >10s).
  Verified on the emulator.
- **GPS auto-pause** (`auto_pause.c` + phone `MOVING` key): paired runs auto-
  pause after a 5s stop and resume on movement; the phone keeps GPS on while
  auto-paused so it can drive the resume. Watch stays run-state authoritative
  (manual pause/resume overrides; shows "Auto-paused" vs "Paused"). Pure
  decision module host-tested (9 Unity tests) + a pace_calculator speed test.
- **P2: phone-HR override was sticky** (`hr_monitor.c`): a once-received phone HR
  shadowed the on-watch sensor forever. Cleared on `hr_monitor_stop()`; renamed
  the misleading `debug` naming to phone-HR terms.
- **P2: inbound HR gating** now matches pace/distance (`RUN_ACTIVE` only).
- **P3: dead keys** `IS_RUNNING` / `RIVAL_TIME` are no longer sent (watch never
  read them); keys stay declared for index alignment.
- **P3: long-run time** now shows `H:MM:SS` past an hour (`run_window.c`).
- **P3: HR-zone stepping** preserves band width at the 60/220 clamps
  (`settings.c`, with Unity coverage).

## Fixed in earlier rounds

- GPS-track coords, ghost-race ahead/behind + units, danger heartbeat
  (`ea83561`, `da732e7`, `7df6204`).
- HR-on-pause + rival jump-scare gating (`f6dfb52`).
- Round menu clipping and gating phone pace/distance/HR to active runs
  (`33e1c4e`).
- `AppSettings` versioned persist blob and unit-aware target-pace stepping
  (`459ae21`).
- Outbound AppMessage reliability: command FIFO + coalesced pace + retry
  (`9abce76`). Killer-lead deadband (`a77d2c5`). Alarm-style pace picker.
- wscript globs exclude node_modules/__tests__ (`7f74e2d`); dead haptic/ghost
  code removed (`fda0ea6`, `986d8e7`).

## Remaining — intentionally deferred

1. **P3: hand-numbered `KEY_*` duplicates `messageKeys`/`Keys`/`MessageKeys`.**
   `comm.c`, `index.js`, and `watch_commands.js` each hardcode `0..15`. It now
   works in both directions and is documented, but three copies can still drift.
   The clean fix is to drive everything from the SDK's generated `MESSAGE_KEY_*`
   (named keys, base 10000) end to end. Deferred deliberately: it rewrites the
   working comm protocol on both sides and the round-trip can't be verified in
   the emulator (no phone), so it's higher-risk than its payoff right now. Do it
   as a dedicated change with on-device testing.
2. ~~**P3: GPS jitter floor vs. very slow movement.**~~ Fixed 2026-11-02 and
   it was worse than noted: with ~1 fix per second the per-step 2 m floor
   zeroed every step below 2 m/s, so anyone slower than ~8:20/km (joggers,
   walkers) recorded no distance at all. Distance now accrues from the last
   counted point, and only while the filter's speed says you're moving, so
   slow movement adds up and a wandering fix at a standstill doesn't.

## Candidate further improvements (not yet done)

- **Auto-pause toggle in Settings.** Auto-pause is on by default (only active
  when paired and the phone reports a sustained stop). A Settings switch would
  let runners who prefer raw elapsed time turn it off. Needs a settings field
  (bump the persist version) + a settings-menu row.
- **Full-run GPX.** `getGpsTrack()` only returns the last `windowSize` smoothed
  points, so server-synced GPX is truncated. Out of scope (cloud) but worth
  fixing if/when cloud save matters; the offline ghost already uses the full
  track kept in `index.js`.
3. **P3: Offline plan defaults omit "Intervals".** Its distance-based segments
   can't progress without GPS distance, so it would stall offline; it still works
   when paired (the phone supplies it). Leave omitted from offline defaults.
4. **P3: unused JS not in the shipped bundle.** `analytics.js` (+ its test) and
   `ghost_racing.createMockGhosts` aren't in index.js's require graph, so webpack
   never bundles them. Harmless; prune only during a repo tidy.
