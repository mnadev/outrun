/**
 * pace_calculator.test.js - Tests for pace calculator
 * 
 * Run with: npm test
 */

// Mock module.exports for Node.js testing
const PaceCalculator = require('../pace_calculator');
const GpsReport = require('../gps_report');

describe('PaceCalculator', () => {
  let calculator;

  beforeEach(() => {
    calculator = new PaceCalculator();
  });

  describe('initialization', () => {
    test('starts with default target pace of 5:00/km', () => {
      expect(calculator.getTargetPace()).toBe(300);
    });

    test('starts with zero distance', () => {
      expect(calculator.getTotalDistance()).toBe(0);
    });

    test('starts with zero elapsed time', () => {
      expect(calculator.getElapsedTime()).toBe(0);
    });
  });

  describe('addLocation', () => {
    test('ignores inaccurate readings over 30m', () => {
      calculator.addLocation({
        lat: 40.7128,
        lng: -74.0060,
        accuracy: 50,
        timestamp: Date.now()
      });
      expect(calculator.getTotalDistance()).toBe(0);
    });

    test('accepts accurate readings', () => {
      calculator.addLocation({
        lat: 40.7128,
        lng: -74.0060,
        accuracy: 10,
        timestamp: Date.now()
      });
      // First location, no distance yet
      expect(calculator.getTotalDistance()).toBe(0);
    });

    test('calculates distance between two points', () => {
      const now = Date.now();

      // Times Square, NYC
      calculator.addLocation({
        lat: 40.7580,
        lng: -73.9855,
        accuracy: 5,
        timestamp: now
      });

      // ~50m north (0.00045 lat = ~50m)
      calculator.addLocation({
        lat: 40.75845,
        lng: -73.9855,
        accuracy: 5,
        timestamp: now + 15000
      });

      const distance = calculator.getTotalDistance();
      expect(distance).toBeGreaterThan(30);
      expect(distance).toBeLessThan(70);
    });
  });

  describe('GPS outlier and jitter handling', () => {
    test('rejects an implausibly fast jump (GPS teleport)', () => {
      const now = Date.now();
      calculator.addLocation({ lat: 40.7580, lng: -73.9855, accuracy: 5, timestamp: now });
      // ~1.5km away only 2s later (~750 m/s) -- impossible, must be dropped.
      calculator.addLocation({ lat: 40.7715, lng: -73.9855, accuracy: 5, timestamp: now + 2000 });
      expect(calculator.getTotalDistance()).toBe(0);
    });

    test('keeps a plausible move across a sparse GPS gap', () => {
      const now = Date.now();
      calculator.addLocation({ lat: 40.7580, lng: -73.9855, accuracy: 5, timestamp: now });
      // ~200m over 60s (~3.3 m/s) is normal running; a flat 100m cap would have
      // wrongly discarded it.
      calculator.addLocation({ lat: 40.75980, lng: -73.9855, accuracy: 5, timestamp: now + 60000 });
      const d = calculator.getTotalDistance();
      expect(d).toBeGreaterThan(150);
      expect(d).toBeLessThan(250);
    });

    test('ignores sub-threshold jitter while stationary', () => {
      const now = Date.now();
      calculator.addLocation({ lat: 40.7580, lng: -73.9855, accuracy: 5, timestamp: now });
      // ~1m jitter back and forth around one spot -- should not accumulate.
      for (let i = 1; i <= 5; i++) {
        calculator.addLocation({
          lat: 40.7580 + (i % 2 === 0 ? 0.000005 : -0.000005), // ~0.5m offsets
          lng: -73.9855,
          accuracy: 5,
          timestamp: now + i * 5000
        });
      }
      expect(calculator.getTotalDistance()).toBe(0);
    });

    test('rejects out-of-order timestamps', () => {
      const now = Date.now();
      calculator.addLocation({ lat: 40.7580, lng: -73.9855, accuracy: 5, timestamp: now });
      calculator.addLocation({ lat: 40.75845, lng: -73.9855, accuracy: 5, timestamp: now - 5000 });
      expect(calculator.getTotalDistance()).toBe(0);
    });
  });

  describe('Kalman-smoothed distance and pace', () => {
    const M_PER_DEG = 6371000 * Math.PI / 180;

    // Deterministic PRNG so the noise test is reproducible.
    function makeRng(seed) {
      return function () {
        seed |= 0;
        seed = (seed + 0x6D2B79F5) | 0;
        let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
        t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
        return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
      };
    }

    test('accurate distance and pace on a clean constant-speed track', () => {
      const base = 1000000;
      const dLat = 3 / M_PER_DEG; // 3 m/s -> 5:33/km
      let lat = 40.0;
      calculator.addLocation({ lat, lng: -73.0, accuracy: 5, timestamp: base });
      for (let i = 1; i <= 60; i++) {
        lat += dLat;
        calculator.addLocation({ lat, lng: -73.0, accuracy: 5, timestamp: base + i * 1000 });
      }
      // True distance = 3 m/s * 60s = 180m; smoothing must not bias it much, and
      // crucially must NOT under-count (the constant-velocity model's whole point).
      const dist = calculator.getTotalDistance();
      expect(dist).toBeGreaterThan(170);
      expect(dist).toBeLessThan(190);
      // True pace = 1000/3 = 333 s/km.
      const pace = calculator.getCurrentPace();
      expect(pace).toBeGreaterThan(310);
      expect(pace).toBeLessThan(355);
    });

    test('reports ground speed for movement detection', () => {
      const base = 1000000;
      const dLat = 3 / M_PER_DEG; // 3 m/s
      let lat = 40.0;
      calculator.addLocation({ lat, lng: -73.0, accuracy: 5, timestamp: base });
      expect(calculator.getCurrentSpeed()).toBe(0); // no velocity from one fix
      for (let i = 1; i <= 30; i++) {
        lat += dLat;
        calculator.addLocation({ lat, lng: -73.0, accuracy: 5, timestamp: base + i * 1000 });
      }
      // Converges near the true 3 m/s -> clearly "moving".
      const speed = calculator.getCurrentSpeed();
      expect(speed).toBeGreaterThan(2.5);
      expect(speed).toBeLessThan(3.5);
    });

    // A clean straight track at `mps` with one fix per second for `seconds`.
    function runAt(mps, seconds) {
      const base = 1000000;
      let lat = 40.0;
      calculator.addLocation({ lat, lng: -73.0, accuracy: 5, timestamp: base });
      for (let i = 1; i <= seconds; i++) {
        lat += mps / M_PER_DEG;
        calculator.addLocation({ lat, lng: -73.0, accuracy: 5, timestamp: base + i * 1000 });
      }
    }

    test('counts a slow jog (12:00/km) with one fix per second', () => {
      // 1.4 m/s moves less than the 2 m jitter floor between fixes, which
      // used to zero every step: slow runners recorded no distance at all.
      runAt(1.4, 60);
      const dist = calculator.getTotalDistance();
      expect(dist).toBeGreaterThan(70); // true 84 m
      expect(dist).toBeLessThan(95);
    });

    test('counts a walk with one fix per second', () => {
      runAt(1.0, 120);
      const dist = calculator.getTotalDistance();
      expect(dist).toBeGreaterThan(100); // true 120 m
      expect(dist).toBeLessThan(130);
    });

    test('a noisy fix standing still does not walk off', () => {
      const base = 1000000;
      const rng = makeRng(11);
      const noiseDeg = 3 / M_PER_DEG; // ~3 m position noise each fix
      calculator.addLocation({ lat: 40.0, lng: -73.0, accuracy: 8, timestamp: base });
      for (let i = 1; i <= 120; i++) {
        calculator.addLocation({
          lat: 40.0 + (rng() - 0.5) * 2 * noiseDeg,
          lng: -73.0 + (rng() - 0.5) * 2 * noiseDeg,
          accuracy: 8,
          timestamp: base + i * 1000
        });
      }
      // Two minutes on the spot: a few meters of drift at most.
      expect(calculator.getTotalDistance()).toBeLessThan(15);
    });

    test('a poor fix at a traffic light adds little', () => {
      // Two minutes stopped with ~5 m of GPS noise: the smoothed position
      // wanders, but the filter's speed says you're standing still.
      const base = 1000000;
      const rng = makeRng(3);
      const noiseDeg = 5 / M_PER_DEG;
      calculator.addLocation({ lat: 40.0, lng: -73.0, accuracy: 8, timestamp: base });
      for (let i = 1; i <= 120; i++) {
        calculator.addLocation({
          lat: 40.0 + (rng() - 0.5) * 2 * noiseDeg,
          lng: -73.0 + (rng() - 0.5) * 2 * noiseDeg,
          accuracy: 8,
          timestamp: base + i * 1000
        });
      }
      expect(calculator.getTotalDistance()).toBeLessThan(25);
    });

    test('noise does not massively inflate distance', () => {
      const base = 1000000;
      const rng = makeRng(7);
      const dLat = 3 / M_PER_DEG;
      const noiseDeg = 6 / M_PER_DEG; // ~6m position noise each fix
      const lat0 = 40.0;
      calculator.addLocation({ lat: lat0, lng: -73.0, accuracy: 8, timestamp: base });
      for (let i = 1; i <= 60; i++) {
        const measLat = lat0 + i * dLat + (rng() - 0.5) * 2 * noiseDeg;
        calculator.addLocation({ lat: measLat, lng: -73.0, accuracy: 8, timestamp: base + i * 1000 });
      }
      // True ~180m. Summing raw noisy fixes would inflate well past 200m; the
      // filter keeps the accumulated distance close to truth.
      const dist = calculator.getTotalDistance();
      expect(dist).toBeGreaterThan(150);
      expect(dist).toBeLessThan(210);
    });
  });

  describe('speed sources and distance', () => {
    const M_PER_DEG = 6371000 * Math.PI / 180;
    const COS = Math.cos(40 * Math.PI / 180);

    function makeRng(seed) {
      return function () {
        seed |= 0;
        seed = (seed + 0x6D2B79F5) | 0;
        let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
        t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
        return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
      };
    }
    function gauss(r) {
      const u = Math.max(r(), 1e-12);
      return Math.sqrt(-2 * Math.log(u)) * Math.cos(2 * Math.PI * r());
    }

    // Feed a run given as truth samples {x, y, speed} (meters, m/s) at 1 Hz.
    // sigma: GPS position noise (m); doppler: also report the chip's speed
    // (with ~0.2 m/s noise), or a function(i, truth) giving the reported value.
    function feed(samples, { sigma = 0, seed = 1, doppler = false, start = 0 } = {}) {
      const r = makeRng(seed);
      samples.forEach((p, i) => {
        const fix = {
          lat: 40 + (p.y + (sigma ? gauss(r) * sigma : 0)) / M_PER_DEG,
          lng: -73 + (p.x + (sigma ? gauss(r) * sigma : 0)) / (M_PER_DEG * COS),
          accuracy: sigma ? 2 * sigma : 5,
          timestamp: 1000000 + (start + (p.t === undefined ? i : p.t)) * 1000,
        };
        if (typeof doppler === 'function') {
          fix.speed = doppler(i, p);
        } else if (doppler) {
          fix.speed = Math.max(0, p.speed + gauss(r) * 0.2);
        }
        calculator.addLocation(fix);
      });
    }
    function straight(v, secs) {
      const s = [];
      for (let t = 0; t <= secs; t++) s.push({ x: 0, y: v * t, speed: t ? v : 0 });
      return s;
    }
    function track(laps, v) {
      const st = 84.39, rad = 36.5, half = Math.PI * rad, lap = 2 * st + 2 * half;
      const at = (d) => {
        d %= lap;
        if (d < st) return [d, 0];
        d -= st;
        if (d < half) { const a = d / rad; return [st + rad * Math.sin(a), rad - rad * Math.cos(a)]; }
        d -= half;
        if (d < st) return [st - d, 2 * rad];
        d -= st;
        const a = d / rad; return [-rad * Math.sin(a), rad + rad * Math.cos(a)];
      };
      const s = [];
      for (let t = 0; t * v <= 400 * laps; t++) {
        const [x, y] = at(v * t);
        s.push({ x, y, speed: t ? v : 0 });
      }
      return s;
    }
    const near = (d, truth, pct) => Math.abs(d - truth) / truth * 100 <= pct;

    test('a 400 m track measures true even though it curves', () => {
      // Summing the smoothed path overshot every bend: +5% with perfect GPS.
      feed(track(5, 4));
      expect(near(calculator.getTotalDistance(), 2000, 2)).toBe(true);
    });

    test('a walk with noisy GPS is not inflated', () => {
      feed(straight(1.2, 300), { sigma: 3, seed: 4 });
      expect(near(calculator.getTotalDistance(), 360, 6)).toBe(true);
    });

    test("uses the GPS chip's speed for a steady pace", () => {
      // 5 m of position noise makes position-derived pace swing ~±50 s/km.
      const paces = [];
      const r = makeRng(5);
      straight(3, 300).forEach((p, i) => {
        calculator.addLocation({
          lat: 40 + (p.y + gauss(r) * 5) / M_PER_DEG,
          lng: -73 + gauss(r) * 5 / (M_PER_DEG * COS),
          accuracy: 10,
          speed: Math.max(0, p.speed + gauss(r) * 0.2),
          timestamp: 1000000 + i * 1000,
        });
        if (i >= 30) paces.push(calculator.getCurrentPace());
      });
      const steady = paces.filter((p) => Math.abs(p - 333) <= 15).length / paces.length;
      expect(steady).toBeGreaterThan(0.8);
    });

    test("measures distance from the GPS chip's speed", () => {
      feed(track(5, 4), { sigma: 3, seed: 9, doppler: true });
      expect(near(calculator.getTotalDistance(), 2000, 1.5)).toBe(true);
    });

    test('falls back to the GPS positions when the phone reports no speed', () => {
      for (const missing of [null, undefined, -1, NaN]) {
        calculator.reset();
        feed(straight(3, 60), { doppler: () => missing });
        expect(near(calculator.getTotalDistance(), 180, 2)).toBe(true);
        expect(Math.abs(calculator.getCurrentPace() - 333)).toBeLessThan(15);
      }
    });

    test('a phone that reports 0 for "unknown speed" still measures the run', () => {
      feed(straight(3, 60), { doppler: () => 0 });
      expect(near(calculator.getTotalDistance(), 180, 2)).toBe(true);
      expect(Math.abs(calculator.getCurrentPace() - 333)).toBeLessThan(15);
    });

    test('a lone 0 from the chip mid-run is treated as unknown', () => {
      feed(straight(3, 120), { doppler: (i, p) => (i % 5 === 0 ? 0 : p.speed) });
      expect(near(calculator.getTotalDistance(), 360, 2)).toBe(true);
      expect(Math.abs(calculator.getCurrentPace() - 333)).toBeLessThan(15);
    });

    test('notices a stop quickly when the chip reads 0 standing still', () => {
      // Running 3 m/s, then a dead stop; many chips report exactly 0 at rest.
      let noticed = null;
      for (let t = 0; t <= 90; t++) {
        const stopped = t > 60;
        calculator.addLocation({
          lat: 40 + Math.min(t, 60) * 3 / M_PER_DEG,
          lng: -73,
          accuracy: 5,
          speed: stopped ? 0 : 3,
          timestamp: 1000000 + t * 1000,
        });
        if (stopped && noticed === null && calculator.getCurrentSpeed() < 0.5) {
          noticed = t - 60;
        }
      }
      expect(noticed).not.toBeNull();
      expect(noticed).toBeLessThanOrEqual(8);
    });

    test('a GPS gap while you stood still adds nothing', () => {
      // Run 60 s, lose GPS for 30 s standing at a light, then run 30 s more.
      const run = straight(3, 60).map((p, t) => ({ ...p, t }));
      const after = straight(3, 30).slice(1).map((p, i) => ({ ...p, y: 180 + p.y, t: 91 + i }));
      for (const doppler of [false, true]) {
        calculator.reset();
        feed(run.concat(after), { doppler });
        expect(near(calculator.getTotalDistance(), 270, 3)).toBe(true);
      }
    });

    test('a GPS gap while running still counts the ground covered', () => {
      // 20 s without a fix under a bridge, still running at 3 m/s.
      const before = straight(3, 60).map((p, t) => ({ ...p, t }));
      const after = straight(3, 40).slice(21).map((p, i) => ({ ...p, y: 180 + p.y, t: 81 + i }));
      for (const doppler of [false, true]) {
        calculator.reset();
        feed(before.concat(after), { doppler });
        expect(near(calculator.getTotalDistance(), 300, 3)).toBe(true);
      }
    });
  });

  describe('pausing', () => {
    const north = (m) => 40.7580 + m / 111000;

    test('ground covered while paused is not added on resume', () => {
      const t0 = 1000000;
      for (let s = 0; s <= 10; s++) {
        calculator.addLocation({ lat: north(3 * s), lng: -73.9855, accuracy: 5,
                                 timestamp: t0 + s * 1000 });
      }
      const before = calculator.getTotalDistance();

      // Paused, the runner walks 300 m back home over two minutes...
      calculator.resumeAfterPause();
      // ...and resumes running from there.
      for (let s = 0; s <= 5; s++) {
        calculator.addLocation({ lat: north(330 + 3 * s), lng: -73.9855, accuracy: 5,
                                 timestamp: t0 + 130000 + s * 1000 });
      }

      const after = calculator.getTotalDistance();
      expect(after - before).toBeLessThan(25); // ~15 m run after resuming
      expect(calculator.getElapsedTime()).toBeGreaterThan(130); // clock kept
    });

    test('reports whether a fix was used', () => {
      expect(calculator.addLocation({ lat: 40.7, lng: -73.9, accuracy: 500,
                                      timestamp: 1000 })).toBe(false);
      expect(calculator.addLocation({ lat: 40.7, lng: -73.9, accuracy: 5,
                                      timestamp: 2000 })).toBe(true);
      expect(calculator.hasSpeed()).toBe(false);
      expect(calculator.addLocation({ lat: 40.70003, lng: -73.9, accuracy: 5,
                                      timestamp: 3000 })).toBe(true);
      expect(calculator.hasSpeed()).toBe(true);
    });
  });

  describe('getCurrentPace', () => {
    test('returns 0 with insufficient data', () => {
      expect(calculator.getCurrentPace()).toBe(0);
    });

    test('calculates reasonable pace with valid data', () => {
      const now = Date.now();

      // Simulate running ~50m in 15 seconds (5:00/km pace)
      calculator.addLocation({
        lat: 40.7580,
        lng: -73.9855,
        accuracy: 5,
        timestamp: now
      });

      calculator.addLocation({
        lat: 40.75845,
        lng: -73.9855,
        accuracy: 5,
        timestamp: now + 15000
      });

      const pace = calculator.getCurrentPace();
      expect(pace).toBeGreaterThan(120);  // Faster than 2:00/km
      expect(pace).toBeLessThan(1200);    // Slower than 20:00/km
    });
  });

  describe('targetPace', () => {
    test('can set and get target pace', () => {
      calculator.setTargetPace(360);
      expect(calculator.getTargetPace()).toBe(360);
    });
  });

  describe('reset', () => {
    test('resets all state', () => {
      const now = Date.now();
      calculator.addLocation({
        lat: 40.7580,
        lng: -73.9855,
        accuracy: 5,
        timestamp: now
      });

      calculator.reset();

      expect(calculator.getTotalDistance()).toBe(0);
      expect(calculator.getElapsedTime()).toBe(0);
      expect(calculator.getCurrentPace()).toBe(0);
    });
  });

  describe('getGpsTrack', () => {
    test('returns empty array when no locations', () => {
      expect(calculator.getGpsTrack()).toEqual([]);
    });

    test('emits real lat/lng with timestamps relative to start', () => {
      const base = 1000000;
      // addLocation stores lat/lng (NOT coords.latitude/longitude), so the
      // track must read those same fields. Regression: it used to map
      // loc.latitude/loc.longitude and produced undefined coordinates.
      // Samples are ~56m / 20s apart (~2.8 m/s) so they pass the speed filter.
      calculator.addLocation({
        lat: 40.7128,
        lng: -74.0060,
        accuracy: 5,
        timestamp: base
      });
      calculator.addLocation({
        lat: 40.7133,
        lng: -74.0060,
        accuracy: 5,
        timestamp: base + 20000
      });
      calculator.addLocation({
        lat: 40.7138,
        lng: -74.0060,
        accuracy: 5,
        timestamp: base + 40000
      });

      const track = calculator.getGpsTrack();
      expect(track).toHaveLength(3);
      expect(track[0].lat).toBeCloseTo(40.7128);
      expect(track[0].lng).toBeCloseTo(-74.0060);
      expect(track[0].timestamp).toBe(0);
      expect(track[1].timestamp).toBe(20000);
      expect(track[2].lat).toBeCloseTo(40.7138);
      // Guard the original bug: coordinates must never be undefined.
      track.forEach((pt) => {
        expect(pt.lat).not.toBeUndefined();
        expect(pt.lng).not.toBeUndefined();
      });
    });
  });

  describe('invalid-fix validation', () => {
    const M_PER_DEG = 6371000 * Math.PI / 180;

    // A fix shaped like the phone really delivers it: built with
    // fixFromPosition from a coords-only position (no timestamp of its own,
    // like the Pebble app's shim), falling back to the fix time -- or with an
    // explicit timestamp when given.
    function phoneFix(metersNorth, seconds, timestamp, accuracy, speed) {
      const pos = {
        coords: {
          latitude: 40.0 + metersNorth / M_PER_DEG,
          longitude: -73.0,
          accuracy: accuracy === undefined ? 5 : accuracy,
          altitude: 0,
          heading: 0,
          speed: speed === undefined ? null : speed
        }
      };
      if (timestamp !== undefined) {
        pos.timestamp = timestamp;
      }
      // The real path: missing timestamps fall back to the fix time.
      return GpsReport.fixFromPosition(pos, 1000000 + seconds * 1000);
    }

    test('fixes with explicit timestamps accrue distance; a NaN timestamp is rejected', () => {
      for (let s = 0; s <= 10; s++) {
        expect(calculator.addLocation(phoneFix(3 * s, s, 1000000 + s * 1000)))
          .toBe(true);
      }
      // 3 m/s for 10 s: true 30 m.
      expect(calculator.getTotalDistance()).toBeGreaterThan(20);
      expect(calculator.getTotalDistance()).toBeLessThan(40);
      expect(calculator.getElapsedTime()).toBe(10);
      // A fix with no usable time is dropped and poisons nothing.
      expect(calculator.addLocation({
        lat: 40.001, lng: -73.0, accuracy: 5, timestamp: NaN
      })).toBe(false);
      expect(isFinite(calculator.getTotalDistance())).toBe(true);
      expect(isFinite(calculator.getElapsedTime())).toBe(true);
      expect(isFinite(calculator.getCurrentPace())).toBe(true);
      expect(isFinite(calculator.getAveragePace())).toBe(true);
    });

    test('a burst of bad fixes leaves every getter finite', () => {
      const bad = [
        { lat: NaN, lng: -73.0, accuracy: 5, timestamp: 1000 },
        { lat: 40.0, lng: NaN, accuracy: 5, timestamp: 2000 },
        { lat: Infinity, lng: -73.0, accuracy: 5, timestamp: 3000 },
        { lat: 40.0, lng: -Infinity, accuracy: 5, timestamp: 4000 },
        { lat: 95, lng: -73.0, accuracy: 5, timestamp: 5000 },
        { lat: -91, lng: -73.0, accuracy: 5, timestamp: 5000 },
        { lat: 40.0, lng: 181, accuracy: 5, timestamp: 6000 },
        { lat: 40.0, lng: -181, accuracy: 5, timestamp: 6000 },
        { lat: 40.0, lng: -73.0, accuracy: 5, timestamp: NaN },
        { lat: 40.0, lng: -73.0, accuracy: 5, timestamp: undefined },
        { lat: 40.0, lng: -73.0, accuracy: -1, timestamp: 7000 },
        { lat: 40.0, lng: -73.0, accuracy: -5, timestamp: 7000 },
      ];
      bad.forEach((f) => expect(calculator.addLocation(f)).toBe(false));
      expect(calculator.getTotalDistance()).toBe(0);
      expect(calculator.getElapsedTime()).toBe(0);
      expect(calculator.getCurrentPace()).toBe(0);
      expect(calculator.getAveragePace()).toBe(0);
    });

    test('NaN and out-of-range coordinates are rejected and the run continues', () => {
      const t0 = 3000000;
      expect(calculator.addLocation({ lat: 40.0, lng: -73.0, accuracy: 5,
                                      timestamp: t0 })).toBe(true);
      expect(calculator.addLocation({ lat: NaN, lng: -73.0, accuracy: 5,
                                      timestamp: t0 + 1000 })).toBe(false);
      expect(calculator.addLocation({ lat: 40.0, lng: NaN, accuracy: 5,
                                      timestamp: t0 + 1000 })).toBe(false);
      expect(calculator.addLocation({ lat: 91, lng: -73.0, accuracy: 5,
                                      timestamp: t0 + 1000 })).toBe(false);
      expect(calculator.addLocation({ lat: 40.0, lng: 181, accuracy: 5,
                                      timestamp: t0 + 1000 })).toBe(false);
      // Later good fixes at 3 m/s: distance and pace finite and sensible.
      for (let s = 1; s <= 10; s++) {
        calculator.addLocation({ lat: 40.0 + (3 * s) / M_PER_DEG, lng: -73.0,
                                 accuracy: 5, timestamp: t0 + s * 1000 });
      }
      const dist = calculator.getTotalDistance();
      expect(isFinite(dist)).toBe(true);
      expect(dist).toBeGreaterThan(20);
      expect(dist).toBeLessThan(40);
      const pace = calculator.getCurrentPace();
      expect(isFinite(pace)).toBe(true);
      expect(pace).toBeGreaterThan(250);
      expect(pace).toBeLessThan(420);
      expect(isFinite(calculator.getElapsedTime())).toBe(true);
      expect(isFinite(calculator.getAveragePace())).toBe(true);
      expect(calculator.getAveragePace()).toBeGreaterThan(0);
    });

    test('accuracy -1 is rejected; accuracy 0/undefined is accepted as 25 m', () => {
      expect(calculator.addLocation({ lat: 40.0, lng: -73.0, accuracy: -1,
                                      timestamp: 1000 })).toBe(false);
      expect(calculator.getTotalDistance()).toBe(0);

      // A phone that never reports accuracy still tracks (trusted less).
      calculator.reset();
      const t0 = 4000000;
      for (let s = 0; s <= 10; s++) {
        calculator.addLocation({ lat: 40.0 + (3 * s) / M_PER_DEG, lng: -73.0,
                                 accuracy: s === 0 ? undefined : 0,
                                 timestamp: t0 + s * 1000 });
      }
      const dist = calculator.getTotalDistance();
      expect(isFinite(dist)).toBe(true);
      expect(dist).toBeGreaterThan(15);
      expect(dist).toBeLessThan(45);
      expect(isFinite(calculator.getCurrentPace())).toBe(true);
    });

    test('speed -1 behaves as no chip speed', () => {
      // A 3 m/s run whose chip always reports -1 (iOS "invalid") measures
      // like a run with no chip speed at all.
      const t0 = 5000000;
      for (let s = 0; s <= 60; s++) {
        calculator.addLocation({ lat: 40.0 + (3 * s) / M_PER_DEG, lng: -73.0,
                                 accuracy: 5, speed: -1,
                                 timestamp: t0 + s * 1000 });
      }
      const dist = calculator.getTotalDistance();
      expect(dist).toBeGreaterThan(170); // true 180 m
      expect(dist).toBeLessThan(190);
      expect(Math.abs(calculator.getCurrentPace() - 333)).toBeLessThan(25);
    });
  });

  describe('Phase 3: movement hysteresis and outlier handling', () => {
    const M_PER_DEG = 6371000 * Math.PI / 180;

    // A fix `metersNorth` m north of 40.0, -73.0 at second `s`.
    function fix(metersNorth, s, speed) {
      const loc = { lat: 40.0 + metersNorth / M_PER_DEG, lng: -73.0,
                    accuracy: 5, timestamp: 1000000 + s * 1000 };
      if (speed !== undefined) loc.speed = speed;
      return loc;
    }

    describe('chip hysteresis', () => {
      test('moving on the first running chip reading', () => {
        calculator.addLocation(fix(0, 0, 3));
        expect(calculator.isMoving()).toBe(false); // no window/velocity yet
        calculator.addLocation(fix(3, 1, 3));
        expect(calculator.isMoving()).toBe(true);
      });

      test('a single sub-still reading holds moving, two stop it', () => {
        for (let s = 0; s <= 5; s++) calculator.addLocation(fix(3 * s, s, 3));
        expect(calculator.isMoving()).toBe(true);
        // A bare 0 straight after speed reads as "unknown", not stopped...
        calculator.addLocation(fix(18, 6, 0));
        expect(calculator.isMoving()).toBe(true);
        // ...then two genuine 0s in a row stop the run.
        calculator.addLocation(fix(18, 7, 0));
        calculator.addLocation(fix(18, 8, 0));
        expect(calculator.isMoving()).toBe(false);
      });

      test('the mid band (0.5-0.8) holds the state either way', () => {
        for (let s = 0; s <= 3; s++) calculator.addLocation(fix(3 * s, s, 3));
        expect(calculator.isMoving()).toBe(true);
        calculator.addLocation(fix(12.6, 4, 0.6));
        expect(calculator.isMoving()).toBe(true);
        // ...and from still it does not start moving either.
        calculator.reset();
        for (let s = 0; s <= 3; s++) calculator.addLocation(fix(0, 600 + s, 0));
        expect(calculator.isMoving()).toBe(false);
        calculator.addLocation(fix(0.6, 604, 0.6));
        expect(calculator.isMoving()).toBe(false);
      });
    });

    describe('positions-only window', () => {
      test('a steady walk reads moving and counts distance', () => {
        for (let s = 0; s <= 60; s++) calculator.addLocation(fix(1.1 * s, s));
        expect(calculator.isMoving()).toBe(true);
        // True 66 m; the first few seconds fill the window.
        expect(calculator.getTotalDistance()).toBeGreaterThan(50);
      });

      test('standing still reads still quickly and counts nothing', () => {
        for (let s = 0; s <= 10; s++) calculator.addLocation(fix(0, s));
        expect(calculator.isMoving()).toBe(false);
        expect(calculator.getTotalDistance()).toBe(0);
      });

      test('no distance accrues while the window says still', () => {
        // Walk 20 s, then stand 40 s: the ledger must freeze on the stop
        // (a few meters accrue while the window drains, then nothing).
        for (let s = 0; s <= 20; s++) calculator.addLocation(fix(3 * s, s));
        const moving = calculator.getTotalDistance();
        expect(moving).toBeGreaterThan(40);
        for (let s = 21; s <= 60; s++) calculator.addLocation(fix(60, s));
        expect(calculator.isMoving()).toBe(false);
        expect(calculator.getTotalDistance() - moving).toBeLessThan(10);
      });
    });

    describe('outlier gate and re-anchor', () => {
      test('a teleport past the speed cap is rejected and counts nothing', () => {
        for (let s = 0; s <= 9; s++) calculator.addLocation(fix(3 * s, s));
        const before = calculator.getTotalDistance();
        expect(calculator.addLocation(fix(30 + 80, 10))).toBe(false);
        expect(calculator.getTotalDistance()).toBe(before);
        // The run continues where it really is.
        expect(calculator.addLocation(fix(33, 11))).toBe(true);
        expect(calculator.getTotalDistance()).toBeGreaterThan(before);
      });

      test('a multipath jump inside the speed cap is gated vs prediction', () => {
        for (let s = 0; s <= 9; s++) calculator.addLocation(fix(3 * s, s));
        const before = calculator.getTotalDistance();
        // +45 m over a 5 s gap reads as 12 m/s (under the cap) but lands
        // ~45 m off the coasted prediction: rejected.
        expect(calculator.addLocation(fix(27 + 15 + 45, 14))).toBe(false);
        expect(calculator.getTotalDistance()).toBe(before);
        // The true fix right behind it is accepted.
        expect(calculator.addLocation(fix(45, 15))).toBe(true);
      });

      test('a stationary dropout + re-anchor counts no gap line', () => {
        // Standing still 30 s (moving stays false), a 10 s dropout, then 6
        // fixes agreeing 80 m away: multipath while stationary, not travel.
        for (let s = 0; s <= 30; s++) calculator.addLocation(fix(0, s));
        expect(calculator.isMoving()).toBe(false);
        const before = calculator.getTotalDistance();
        expect(calculator.addLocation(fix(80, 41))).toBe(false);
        expect(calculator.addLocation(fix(80, 42))).toBe(false);
        expect(calculator.addLocation(fix(80, 43))).toBe(true); // re-anchor
        expect(calculator.addLocation(fix(80, 44))).toBe(true);
        expect(calculator.addLocation(fix(80, 45))).toBe(true);
        expect(calculator.addLocation(fix(80, 46))).toBe(true);
        expect(calculator.isMoving()).toBe(false);
        expect(calculator.getTotalDistance() - before).toBeLessThan(10);
      });

      test('a dropout + re-anchor while moving still counts the gap line', () => {
        // Running 3 m/s, a 10 s dropout, then fixes agreeing 80 m ahead: the
        // reachable gap line counts like any gap crossing.
        for (let s = 0; s <= 30; s++) calculator.addLocation(fix(3 * s, s));
        expect(calculator.isMoving()).toBe(true);
        const before = calculator.getTotalDistance();
        for (let s = 0; s < 6; s++) {
          calculator.addLocation(fix(170, 41 + s));
        }
        // The straight line across the dropout counts; the stationary tail
        // adds ~nothing.
        const gained = calculator.getTotalDistance() - before;
        expect(gained).toBeGreaterThan(70);
        expect(gained).toBeLessThan(95);
      });
      test('three agreeing rejects re-anchor without counting the jump', () => {
        for (let s = 0; s <= 9; s++) calculator.addLocation(fix(3 * s, s));
        const before = calculator.getTotalDistance();
        // Multipath shoves every fix 80 m north; the runner keeps going.
        expect(calculator.addLocation(fix(30 + 80, 10))).toBe(false);
        expect(calculator.addLocation(fix(33 + 80, 11))).toBe(false);
        expect(calculator.addLocation(fix(36 + 80, 12))).toBe(true); // re-anchor
        // The jump itself was never counted...
        expect(calculator.getTotalDistance() - before).toBeLessThan(20);
        // ...and the run continues from the new spot at full rate.
        expect(calculator.addLocation(fix(39 + 80, 13))).toBe(true);
        expect(calculator.addLocation(fix(42 + 80, 14))).toBe(true);
        const d = calculator.getTotalDistance() - before;
        expect(d).toBeGreaterThan(0);
        expect(d).toBeLessThan(25);
      });
    });
  });
});
