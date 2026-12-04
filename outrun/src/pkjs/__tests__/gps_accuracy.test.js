/**
 * gps_accuracy.test.js - End-to-end GPS/pace accuracy scenarios.
 *
 * A seeded simulator (support/gps_sim.js) walks a closed 1 km square loop
 * under open-sky / city error models, with or without the phone's Doppler
 * chip speed, and feeds app-shaped positions ({coords} only, NO timestamp --
 * exactly what the Pebble phone app delivers) through the REAL phone code:
 * GpsReport.fixFromPosition(position, t*1000) +
 * GpsReport.reportForFix(calc, fix, PaceCalculator.STILL_SPEED_MPS).
 *
 * Steady-state metrics (paceStats) exclude the first 20 s warm-up; the pace
 * filter needs a few fixes to settle, so t <= 20 never counts. Coverage
 * (fraction of seconds with a report) guards the still-scenario targets
 * against gaming them by rejecting everything.
 *
 * Baselines must pass today. The Phase 3 targets below used test.failing
 * while Phase 3 was in progress; they now pass as plain tests.
 *
 * Run: cd outrun/src/pkjs && npm test
 */
'use strict';

const sim = require('./support/gps_sim');

const SEEDS = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10];
const DURATION = 1800; // 30 min at 1 Hz
const { PRESETS, SPEEDS } = sim;

// The calculator logs every rejected fix; silence it for the whole file.
beforeAll(() => {
  jest.spyOn(console, 'log').mockImplementation(() => {});
});
afterAll(() => {
  console.log.mockRestore();
});

function run(opts) {
  return sim.runScenario({ duration: DURATION, ...opts });
}

/**
 * Moving share and not-moving streaks past a warm-up time. A not-moving
 * streak of >= 5 s auto-pauses the watch, so runs must not have any while
 * walks may have at most a few (the 120 s walk-entry window fills first).
 * @param {Array} records scenario records
 * @param {number} fromT ignore seconds at/below this (warm-up)
 * @returns {{rate: number, streaks: number, longest: number}} share of
 *   reported seconds past fromT reading moving, count of not-moving
 *   streaks >= 5 s, and the longest not-moving streak in seconds
 */
function notMovingStreaks(records, fromT) {
  let total = 0;
  let moving = 0;
  let streak = 0;
  let streaks = 0;
  let longest = 0;
  for (const r of records) {
    if (r.t <= fromT || r.moving < 0) continue;
    total++;
    if (r.moving === 1) {
      moving++;
      if (streak >= 5) streaks++;
      if (streak > longest) longest = streak;
      streak = 0;
    } else {
      streak++;
    }
  }
  if (streak >= 5) streaks++;
  if (streak > longest) longest = streak;
  return { rate: total ? moving / total : 0, streaks, longest };
}

describe('GPS accuracy baselines (must pass)', () => {
  test('1: open sky + chip speed, on pace: tight distance and pace', () => {
    for (const seed of SEEDS) {
      const { records, phoneDist, trueDist } = run({
        seed, speedFn: SPEEDS.steady5, preset: PRESETS.openSky, chip: true
      });
      const distErr = sim.distanceErrorPct(phoneDist, trueDist);
      const pace = sim.paceStats(records);
      expect(Math.abs(distErr)).toBeLessThan(1);
      expect(pace.rms).toBeLessThan(10);
      expect(Math.abs(pace.bias)).toBeLessThan(3);
    }
  });

  test('2: city + chip speed: usable distance and pace', () => {
    for (const seed of SEEDS) {
      const { records, phoneDist, trueDist } = run({
        seed, speedFn: SPEEDS.steady5, preset: PRESETS.city, chip: true
      });
      const distErr = sim.distanceErrorPct(phoneDist, trueDist);
      const pace = sim.paceStats(records);
      expect(Math.abs(distErr)).toBeLessThan(1);
      expect(pace.rms).toBeLessThan(25);
    }
  });

  test('3: open sky positions-only: bounded drift', () => {
    for (const seed of SEEDS) {
      const { records, phoneDist, trueDist } = run({
        seed, speedFn: SPEEDS.steady5, preset: PRESETS.openSky, chip: false
      });
      const distErr = sim.distanceErrorPct(phoneDist, trueDist);
      const pace = sim.paceStats(records);
      expect(Math.abs(distErr)).toBeLessThan(5);
      expect(pace.rms).toBeLessThan(50);
    }
  });

  test('4: city positions-only: bounded drift', () => {
    for (const seed of SEEDS) {
      const { records, phoneDist, trueDist } = run({
        seed, speedFn: SPEEDS.steady5, preset: PRESETS.city, chip: false
      });
      const distErr = sim.distanceErrorPct(phoneDist, trueDist);
      const pace = sim.paceStats(records);
      expect(Math.abs(distErr)).toBeLessThan(8);
      expect(pace.rms).toBeLessThan(80);
    }
  });

  test('5: stops (30 s every 5 min) + speed: prompt auto-pause signals', () => {
    // The moving decision uses the RAW chip readings (moving at >= 0.8 m/s,
    // still after 2 consecutive < 0.5 m/s), so a stop reads still within two
    // fixes and a restart reads moving on the first one.
    for (const seed of SEEDS) {
      const { records, phoneDist, trueDist } = run({
        seed, speedFn: SPEEDS.stops, preset: PRESETS.openSky, chip: true
      });
      const delays = sim.stopRestartDelays(records, SPEEDS.stops);
      expect(delays.stopDelays.length).toBeGreaterThan(0);
      for (const d of delays.stopDelays) expect(d).toBeLessThanOrEqual(3);
      for (const d of delays.restartDelays) expect(d).toBeLessThanOrEqual(3);
      const distErr = sim.distanceErrorPct(phoneDist, trueDist);
      expect(Math.abs(distErr)).toBeLessThan(1);
    }
  });

  test('6: intervals 4:00/6:00 every 60 s: pace settles quickly', () => {
    for (const seed of SEEDS) {
      const { records } = run({
        seed, speedFn: SPEEDS.intervals, preset: PRESETS.openSky, chip: true
      });
      const settle = sim.meanSettleTime(records, SPEEDS.intervals, 10);
      expect(settle.mean).toBeLessThanOrEqual(9);
    }
    for (const seed of SEEDS) {
      const { records } = run({
        seed, speedFn: SPEEDS.intervals, preset: PRESETS.openSky, chip: false
      });
      const settle = sim.meanSettleTime(records, SPEEDS.intervals, 10);
      expect(settle.mean).toBeLessThanOrEqual(13);
    }
  });

  test('7: no-timestamp positions match timestamped ones exactly', () => {
    for (const seed of SEEDS) {
      const base = { speedFn: SPEEDS.steady5, preset: PRESETS.city, chip: true };
      const plain = run({ seed, ...base, timestamped: false });
      const stamped = run({ seed, ...base, timestamped: true });
      expect(plain.records).toEqual(stamped.records);
    }
  });

  test('8 (B-walk): steady 1.1 m/s walk, positions-only: mostly moving, tight distance', () => {
    // Guards against widening the still band: a real walk must read moving.
    for (const seed of SEEDS) {
      const { records, phoneDist, trueDist } = run({
        seed, speedFn: SPEEDS.walk, preset: PRESETS.openSky, chip: false,
        duration: 600
      });
      expect(sim.movingTrueRate(records)).toBeGreaterThanOrEqual(0.9);
      const distErr = sim.distanceErrorPct(phoneDist, trueDist);
      expect(Math.abs(distErr)).toBeLessThan(5);
    }
  });

  test('9: variable per-fix accuracy, open sky + chip speed: distance holds', () => {
    // Mostly 4-10 m, ~5% of fixes at 35-60 m (rejected), ~3% missing/0
    // (default 25 m): the odd rejected fix must not move the total.
    for (const seed of SEEDS) {
      const { phoneDist, trueDist } = run({
        seed, speedFn: SPEEDS.steady5, preset: PRESETS.openSky, chip: true,
        accuracyFn: sim.variableAccuracy
      });
      const distErr = sim.distanceErrorPct(phoneDist, trueDist);
      expect(Math.abs(distErr)).toBeLessThan(2);
    }
  });

  test('10: stops (30 s every 5 min), positions-only: prompt stop/restart, tight distance', () => {
    // A 30 s traffic-light stop must reach the watch's auto-pause fast, and
    // the restart must not drop distance. The 30 s window needs ~25 s to
    // purge running history, so the short-window fast paths react in
    // seconds; probation + confirm/revert keeps city wander from costing
    // distance. Open sky: every stop within 12 s, every restart within 4 s.
    for (const seed of SEEDS) {
      const { records, phoneDist, trueDist } = run({
        seed, speedFn: SPEEDS.stops, preset: PRESETS.openSky, chip: false
      });
      const delays = sim.stopRestartDelays(records, SPEEDS.stops);
      expect(delays.stopDelays.length).toBeGreaterThan(0);
      expect(delays.restartDelays.length).toBeGreaterThan(0);
      for (const d of delays.stopDelays) expect(d).toBeLessThanOrEqual(12);
      for (const d of delays.restartDelays) expect(d).toBeLessThanOrEqual(4);
      expect(Math.abs(sim.distanceErrorPct(phoneDist, trueDist))).toBeLessThan(2.5);
    }
    // City wander is heavier: restarts still within 8 s, at least 80% of
    // stops within 25 s, distance still within 2.5%.
    for (const seed of SEEDS) {
      const { records, phoneDist, trueDist } = run({
        seed, speedFn: SPEEDS.stops, preset: PRESETS.city, chip: false
      });
      const delays = sim.stopRestartDelays(records, SPEEDS.stops);
      expect(delays.stopDelays.length).toBeGreaterThan(0);
      expect(delays.restartDelays.length).toBeGreaterThan(0);
      for (const d of delays.restartDelays) expect(d).toBeLessThanOrEqual(8);
      const prompt = delays.stopDelays.filter((d) => d <= 25).length;
      expect(prompt / delays.stopDelays.length).toBeGreaterThanOrEqual(0.8);
      expect(Math.abs(sim.distanceErrorPct(phoneDist, trueDist))).toBeLessThan(2.5);
    }
  });

  test('11: city walk, positions-only: stays moving, tight distance', () => {
    // A 1.1 m/s walk in city noise must read moving: the 120 s
    // displacement window separates sustained travel from bounded still
    // drift without a path/net ratio test (jitter inflates a walk's path).
    // The window fills first, so the moving share counts past 60 s only.
    for (const seed of SEEDS) {
      const { records, phoneDist, trueDist } = run({
        seed, speedFn: SPEEDS.walk, preset: PRESETS.city, chip: false
      });
      expect(Math.abs(sim.distanceErrorPct(phoneDist, trueDist))).toBeLessThan(10);
      const after = notMovingStreaks(records, 60);
      expect(after.rate).toBeGreaterThanOrEqual(0.85);
      expect(after.streaks).toBeLessThanOrEqual(3);
    }
  });

  test('12: city running, positions-only: no auto-pause-length still streaks', () => {
    // A false not-moving streak of >= 5 s auto-pauses the watch mid-run.
    for (const speedFn of [SPEEDS.steady5, SPEEDS.intervals]) {
      for (const seed of SEEDS) {
        const { records } = run({
          seed, speedFn, preset: PRESETS.city, chip: false
        });
        expect(notMovingStreaks(records, 20).longest).toBeLessThan(5);
      }
    }
  });
});

describe('Phase 3 accuracy targets (flipped: passing)', () => {
  test('T1: open sky positions-only pace is unbiased and tight', () => {
    // Any single seed under 6 s/km; the mean under 4.
    const biases = [];
    for (const seed of SEEDS) {
      const { records, phoneDist, trueDist } = run({
        seed, speedFn: SPEEDS.steady5, preset: PRESETS.openSky, chip: false
      });
      const distErr = sim.distanceErrorPct(phoneDist, trueDist);
      const pace = sim.paceStats(records);
      expect(Math.abs(pace.bias)).toBeLessThan(6);
      expect(Math.abs(distErr)).toBeLessThan(2);
      biases.push(Math.abs(pace.bias));
    }
    const mean = biases.reduce((a, b) => a + b, 0) / biases.length;
    expect(mean).toBeLessThan(4);
  });

  test('T2: standing still 30 min, positions-only: quiet and no phantom miles', () => {
    for (const seed of SEEDS) {
      const { records, phoneDist } = run({
        seed, speedFn: SPEEDS.still, preset: PRESETS.openSky, chip: false
      });
      // Coverage first: rejecting everything is not being quiet.
      expect(sim.reportCoverage(records)).toBeGreaterThan(0.9);
      // Phase 3 goal: hold still (<= 2 flag flips) and add < 10 m.
      expect(sim.movingFlips(records)).toBeLessThanOrEqual(2);
      expect(phoneDist).toBeLessThan(10);
    }
  });

  test('T3: standing still 30 min, city positions-only: no phantom miles', () => {
    for (const seed of SEEDS) {
      const { records, phoneDist } = run({
        seed, speedFn: SPEEDS.still, preset: PRESETS.city, chip: false
      });
      // Coverage first: rejecting everything is not holding still.
      expect(sim.reportCoverage(records)).toBeGreaterThan(0.9);
      // Phase 3 goal: phantom distance under 30 m.
      expect(phoneDist).toBeLessThan(30);
    }
  });

  test('T4: positions-only, 10 s dropout ending in an 80 m-displaced fix: small contribution, fast recovery', () => {
    for (const seed of SEEDS) {
      const base = {
        seed, speedFn: SPEEDS.steady5, preset: PRESETS.openSky, chip: false,
        duration: 300
      };
      const gap = run({ ...base, dropouts: [{ from: 150, to: 160, jumpM: 80 }] });
      const ctrl = run({ ...base });
      // Phase 3 goal: the dropout + bad fix moves the total by < 20 m vs
      // the same run without it (same seed: identical noise elsewhere).
      const contrib = Math.abs(
        (gap.phoneDist - gap.trueDist) - (ctrl.phoneDist - ctrl.trueDist));
      expect(contrib).toBeLessThan(20);
      // ... and the reported pace is back within 10 s/km of truth within
      // 10 s of the first post-gap fix.
      let recoveredIn = Infinity;
      for (let k = 160; k <= 170 && k < gap.records.length; k++) {
        const r = gap.records[k];
        if (r.pace > 0 && Math.abs(r.pace - r.truePace) <= 10) {
          recoveredIn = k - 160;
          break;
        }
      }
      expect(recoveredIn).toBeLessThanOrEqual(10);
    }
  });
});
