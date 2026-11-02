/**
 * pace_calculator.test.js - Tests for pace calculator
 * 
 * Run with: npm test
 */

// Mock module.exports for Node.js testing
const PaceCalculator = require('../pace_calculator');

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
});
