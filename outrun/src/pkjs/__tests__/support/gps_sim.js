/**
 * gps_sim.js - Seeded GPS simulation harness for accuracy tests.
 *
 * NOT a test file: it lives under __tests__/support and is excluded from
 * jest's test run via testPathIgnorePatterns in package.json.
 *
 * Feeds app-shaped positions ({coords} only, NO timestamp -- exactly what the
 * Pebble phone app's geolocation shim delivers) through the REAL phone code:
 * GpsReport.fixFromPosition(position, t*1000) then
 * GpsReport.reportForFix(calc, fix, PaceCalculator.STILL_SPEED_MPS).
 *
 * Error model: per-axis Gauss-Markov (correlated) error + white jitter,
 * Doppler chip speed with gaussian noise (or null for positions-only runs).
 * Optional per-fix accuracy override (variable-accuracy scenarios) and GPS
 * dropouts ending in a displaced fix (dropout-recovery scenarios).
 * The runner laps a closed 1 km square loop (4 x 250 m, 90-degree corners),
 * so the track never teleports at a lap wrap.
 *
 * All randomness is seeded (mulberry32); no Math.random anywhere.
 */
'use strict';

const PaceCalculator = require('../../pace_calculator');
const GpsReport = require('../../gps_report');

/** Seeded PRNG (mulberry32). */
function mulberry32(seed) {
  let a = seed | 0;
  return function () {
    a |= 0;
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

/** Gaussian sample from a seeded uniform source (Box-Muller). */
function makeGauss(rand) {
  return function () {
    let u = 0;
    let v = 0;
    while (u === 0) u = rand();
    while (v === 0) v = rand();
    return Math.sqrt(-2 * Math.log(u)) * Math.cos(2 * Math.PI * v);
  };
}

// Closed 1 km loop: 4 x 250 m sides, 90-degree corners.
const LEGS = [[250, 0], [250, 90], [250, 180], [250, 270]];
const LOOP_M = LEGS.reduce((sum, leg) => sum + leg[0], 0);

function posAt(distanceM) {
  let d = ((distanceM % LOOP_M) + LOOP_M) % LOOP_M;
  let x = 0;
  let y = 0;
  for (const [len, hdg] of LEGS) {
    const r = (hdg * Math.PI) / 180;
    if (d <= len) return [x + Math.cos(r) * d, y + Math.sin(r) * d];
    x += Math.cos(r) * len;
    y += Math.sin(r) * len;
    d -= len;
  }
  return [x, y];
}

// Error presets: correlated error (sigmaC, tauC) + white jitter (sigmaW),
// the accuracy the phone reports, and Doppler speed noise (sigmaV).
const PRESETS = {
  openSky: { sigmaC: 3, tauC: 60, sigmaW: 1, accuracy: 5, sigmaV: 0.15 },
  city: { sigmaC: 8, tauC: 30, sigmaW: 3, accuracy: 16, sigmaV: 0.4 },
  clean: { sigmaC: 1.5, tauC: 60, sigmaW: 0.5, accuracy: 4, sigmaV: 0.05 }
};

const LAT0 = 40.0;
const LNG0 = -74.0;
const M_PER_DEG = 6371000 * Math.PI / 180;

// Speed profiles in m/s (0 = standing still).
const SPEEDS = {
  /** 5:00/km. */
  steady5: () => 1000 / 300,
  /** Steady 1.1 m/s walk. */
  walk: () => 1.1,
  /** 4:00/km and 6:00/km alternating every 60 s. */
  intervals: (t) => (Math.floor(t / 60) % 2 ? 1000 / 360 : 1000 / 240),
  /** 30 s stop every 5 min (stopped during [240,270) of each 300 s cycle). */
  stops: (t) => ((t % 300) >= 240 && (t % 300) < 270 ? 0 : 1000 / 300),
  /** Standing still the whole time. */
  still: () => 0
};

/**
 * Variable per-fix reported accuracy, drawn from the scenario's seeded rand:
 * mostly 4-10 m open sky, ~5% of fixes at 35-60 m (rejected: MAX 30 m),
 * ~3% missing/0 (falls back to PaceCalculator.DEFAULT_ACCURACY_M, 25 m).
 */
function variableAccuracy(rand) {
  const u = rand();
  if (u < 0.05) return 35 + 25 * rand();
  if (u < 0.08) return 0;
  return 4 + 6 * rand();
}

/**
 * Run a simulated run through the real phone code. Steady-state metrics
 * (paceStats) skip the first 20 s warm-up; the pace filter needs a few
 * fixes to settle, so t <= 20 never counts there.
 * @param {Object} opts
 * @param {number} opts.seed PRNG seed
 * @param {number} opts.duration seconds at 1 Hz
 * @param {function(number): number} opts.speedFn true speed in m/s at second t
 * @param {Object} opts.preset one of PRESETS
 * @param {boolean} opts.chip true: phone reports Doppler speed; false: null
 * @param {boolean} opts.timestamped true: position carries timestamp t*1000
 *   (for the equivalence check); false: coords only, like the real shim
 * @param {function} opts.accuracyFn(rand) per-fix reported accuracy override
 *   (variable-accuracy scenarios); default: the preset's fixed accuracy
 * @param {Array} opts.dropouts [{from, to, jumpM}]: seconds [from, to) have
 *   no fix at all (a GPS dropout; the phone reports nothing, moving -1),
 *   and the first fix at `to` is displaced jumpM meters along x (a bad fix
 *   after the gap). The runner's truth is continuous throughout.
 * @returns {{records, phoneDist, trueDist}} records: per-second
 *   {t, truePace, pace (0 = none), moving (1/0/-1 = none), phoneDist, trueDist}
 */
function runScenario(opts) {
  const seed = opts.seed || 1;
  const duration = opts.duration || 1800;
  const speedFn = opts.speedFn || SPEEDS.steady5;
  const preset = opts.preset || PRESETS.openSky;
  const chip = opts.chip !== undefined ? opts.chip : true;
  const timestamped = !!opts.timestamped;
  const accuracyFn = opts.accuracyFn || null;
  const dropouts = opts.dropouts || [];

  const rand = mulberry32(seed);
  const gauss = makeGauss(rand);
  const phi = Math.exp(-1 / preset.tauC);

  const calc = new PaceCalculator();
  calc.reset();

  const cosLat = Math.cos((LAT0 * Math.PI) / 180);
  const records = [];
  let trueDist = 0;
  let ex = 0;
  let ey = 0;

  for (let t = 0; t <= duration; t++) {
    const v = speedFn(t);
    if (t > 0) trueDist += speedFn(t - 1); // distance over the last second
    if (dropouts.some((d) => t >= d.from && t < d.to)) {
      records.push({
        t,
        truePace: v > 0 ? Math.round(1000 / v) : 0,
        pace: 0,
        moving: -1,
        phoneDist: calc.getTotalDistance(),
        trueDist: Math.round(trueDist)
      });
      continue;
    }
    let jump = 0;
    for (const d of dropouts) {
      if (t === d.to) jump = d.jumpM || 0;
    }
    ex = phi * ex + Math.sqrt(1 - phi * phi) * preset.sigmaC * gauss();
    ey = phi * ey + Math.sqrt(1 - phi * phi) * preset.sigmaC * gauss();
    const [x, y] = posAt(trueDist);
    const mx = x + jump + ex + preset.sigmaW * gauss();
    const my = y + ey + preset.sigmaW * gauss();

    const coords = {
      latitude: LAT0 + my / M_PER_DEG,
      longitude: LNG0 + mx / (M_PER_DEG * cosLat),
      accuracy: accuracyFn ? accuracyFn(rand) : preset.accuracy
    };
    if (chip) coords.speed = Math.max(0, v + preset.sigmaV * gauss());
    else coords.speed = null;

    const position = { coords };
    if (timestamped) position.timestamp = t * 1000;

    const fix = GpsReport.fixFromPosition(position, t * 1000);
    const rep = GpsReport.reportForFix(
      calc, fix, PaceCalculator.STILL_SPEED_MPS);

    const truePace = v > 0 ? Math.round(1000 / v) : 0;
    records.push({
      t,
      truePace,
      pace: rep ? rep.pace : 0,
      moving: rep ? (rep.moving ? 1 : 0) : -1,
      phoneDist: calc.getTotalDistance(),
      trueDist: Math.round(trueDist)
    });
  }
  return { records, phoneDist: calc.getTotalDistance(), trueDist };
}

/**
 * Distance error in percent (signed).
 */
function distanceErrorPct(phoneDist, trueDist) {
  if (trueDist < 1) return 0;
  return (100 * (phoneDist - trueDist)) / trueDist;
}

/**
 * Pace bias (mean signed error) and RMS error vs truth, in s/km.
 * Steady-state only: fresh paces past the filter's 20 s warm-up while truly
 * moving (t > 20).
 */
function paceStats(records) {
  let n = 0;
  let sum = 0;
  let sq = 0;
  for (const r of records) {
    if (r.t > 20 && r.truePace > 0 && r.pace > 0) {
      const e = r.pace - r.truePace;
      sum += e;
      sq += e * e;
      n++;
    }
  }
  if (n === 0) return { bias: 0, rms: 0, n: 0 };
  return { bias: sum / n, rms: Math.sqrt(sq / n), n };
}

/**
 * Fraction of seconds with a report (moving >= 0). Guards against gaming
 * still-scenario targets by rejecting everything: a quiet phone must still
 * report nearly every second.
 */
function reportCoverage(records) {
  let rep = 0;
  for (const r of records) {
    if (r.moving >= 0) rep++;
  }
  return records.length ? rep / records.length : 0;
}

/**
 * Fraction of reported seconds (moving >= 0) with moving true.
 */
function movingTrueRate(records) {
  let rep = 0;
  let mv = 0;
  for (const r of records) {
    if (r.moving >= 0) {
      rep++;
      if (r.moving === 1) mv++;
    }
  }
  return rep ? mv / rep : 0;
}

/**
 * Count moving-flag flips: transitions between successive reported
 * moving values (null reports -- no velocity yet or rejected fix --
 * are skipped, they say nothing about movement).
 */
function movingFlips(records) {
  let flips = 0;
  let prev = -1;
  for (const r of records) {
    if (r.moving < 0) continue;
    if (prev >= 0 && r.moving !== prev) flips++;
    prev = r.moving;
  }
  return flips;
}

/**
 * For each stop (true speed 0) in a stops-profile run, how long until the
 * phone reports not-moving; and for each restart, how long until moving.
 * @returns {{stopDelays: number[], restartDelays: number[]}} detection delays
 *   in seconds (Infinity when never detected within the phase)
 */
function stopRestartDelays(records, speedFn) {
  const stopDelays = [];
  const restartDelays = [];
  // True stop/restart boundaries from the profile.
  let prev = speedFn(0) > 0;
  for (let t = 1; t < records.length; t++) {
    const moving = speedFn(t) > 0;
    if (prev && !moving) {
      // Stop starts at t: first moving==0 at/after t.
      let delay = Infinity;
      for (let k = t; k < records.length && speedFn(k) <= 0; k++) {
        if (records[k].moving === 0) {
          delay = k - t;
          break;
        }
      }
      stopDelays.push(delay);
    } else if (!prev && moving) {
      // Restart at t: first moving==1 at/after t (before the next stop).
      let delay = Infinity;
      for (let k = t; k < records.length && speedFn(k) > 0; k++) {
        if (records[k].moving === 1) {
          delay = k - t;
          break;
        }
      }
      restartDelays.push(delay);
    }
    prev = moving;
  }
  return { stopDelays, restartDelays };
}

/**
 * Mean settle time after a true pace change: seconds until the reported
 * pace is within tolSecPerKm of the new true pace. Transitions are the
 * instants the profile's true pace changes while moving throughout.
 */
function meanSettleTime(records, speedFn, tolSecPerKm) {
  const tol = tolSecPerKm === undefined ? 10 : tolSecPerKm;
  const changes = [];
  for (let t = 1; t < records.length; t++) {
    if (speedFn(t) !== speedFn(t - 1) && speedFn(t) > 0 && speedFn(t - 1) > 0) {
      changes.push(t);
    }
  }
  const settles = [];
  for (const c of changes) {
    // No follow-up data after the final record: unmeasurable, not slow.
    if (c >= records[records.length - 1].t) continue;
    const want = Math.round(1000 / speedFn(c));
    let settle = Infinity;
    for (let k = c; k < records.length; k++) {
      if (speedFn(k) <= 0) break; // a stop ends the chase for this change
      if (k + 1 < records.length && speedFn(k + 1) !== speedFn(k)) break;
      const r = records[k];
      if (r.pace > 0 && Math.abs(r.pace - want) <= tol) {
        settle = k - c;
        break;
      }
    }
    settles.push(settle);
  }
  if (settles.length === 0) return { mean: 0, settles };
  return {
    mean: settles.reduce((a, b) => a + b, 0) / settles.length,
    settles
  };
}

module.exports = {
  mulberry32,
  makeGauss,
  posAt,
  LOOP_M,
  PRESETS,
  SPEEDS,
  variableAccuracy,
  runScenario,
  distanceErrorPct,
  paceStats,
  reportCoverage,
  movingTrueRate,
  movingFlips,
  stopRestartDelays,
  meanSettleTime
};
