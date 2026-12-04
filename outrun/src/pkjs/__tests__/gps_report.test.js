/**
 * gps_report.test.js - What the phone tells the watch after each GPS fix.
 *
 * The watch auto-pauses a run after a few "not moving" reports, so the phone
 * must only say "not moving" when it actually measured the runner standing
 * still -- never for a fix it threw away or before it has a velocity at all.
 */

const PaceCalculator = require('../pace_calculator');
const GpsReport = require('../gps_report');

const THRESHOLD = 0.5;
const LAT = 37.7749;
const LNG = -122.4194;
const M_PER_DEG_LAT = 111000;

function fix(metersNorth, seconds, accuracy) {
  return {
    lat: LAT + metersNorth / M_PER_DEG_LAT,
    lng: LNG,
    accuracy: accuracy === undefined ? 5 : accuracy,
    timestamp: 1000000 + seconds * 1000
  };
}

describe('GpsReport.reportForFix', () => {
  let calc;

  beforeEach(() => {
    calc = new PaceCalculator();
  });

  it('says nothing about a fix it rejects as inaccurate', () => {
    // A phone still locking on: every fix is a 1 km blur.
    for (let s = 0; s < 10; s++) {
      expect(GpsReport.reportForFix(calc, fix(0, s, 1000), THRESHOLD)).toBeNull();
    }
  });

  // A run at 3 m/s with the chip's speed, then a downtown stretch where the
  // positions scatter beyond 30 m but the Doppler speed holds.
  function chipFix(metersNorth, seconds, accuracy, speed) {
    const f = fix(metersNorth, seconds, accuracy);
    f.speed = speed;
    return f;
  }

  it('keeps pace and movement live through scattered fixes with a chip speed', () => {
    const track = [];
    const onAccepted = (used) => track.push(used);
    for (let s = 0; s <= 10; s++) {
      GpsReport.reportForFix(calc, chipFix(3 * s, s, 5, 3.0), THRESHOLD, onAccepted);
    }
    const placed = track.length;
    const distance = calc.getTotalDistance();
    for (let s = 11; s <= 13; s++) {
      const report = GpsReport.reportForFix(calc, chipFix(3 * s + 40, s, 50, 2.5),
        THRESHOLD, onAccepted);
      expect(report).not.toBeNull();
      expect(report.moving).toBe(true);
    }
    expect(calc.getCurrentPace()).toBeGreaterThan(334); // slowed toward 400
    expect(track.length).toBe(placed); // nothing scattered joins the track
    expect(calc.getTotalDistance()).toBe(distance); // nor the distance yet
    // The next placed fix counts the interval.
    GpsReport.reportForFix(calc, chipFix(3 * 14, 14, 5, 2.5), THRESHOLD, onAccepted);
    expect(calc.getTotalDistance()).toBeGreaterThan(distance + 9);
  });

  it('a long scattered stretch counts the straight line once fixes place again', () => {
    for (let s = 0; s <= 10; s++) {
      GpsReport.reportForFix(calc, chipFix(3 * s, s, 5, 3.0), THRESHOLD);
    }
    const before = calc.getTotalDistance();
    for (let s = 11; s <= 30; s++) { // 20 s too scattered to place
      expect(GpsReport.reportForFix(calc, chipFix(3 * s + 45, s, 60, 3.0), THRESHOLD))
        .not.toBeNull();
    }
    expect(calc.getTotalDistance()).toBe(before);
    GpsReport.reportForFix(calc, chipFix(3 * 31, 31, 5, 3.0), THRESHOLD);
    // 21 s at 3 m/s down a straight road: 63 m, counted as the line.
    expect(calc.getTotalDistance() - before).toBeGreaterThan(60);
    expect(calc.getTotalDistance() - before).toBeLessThan(66);
  });

  it('still says nothing about a scattered fix without a chip speed', () => {
    for (let s = 0; s <= 5; s++) {
      GpsReport.reportForFix(calc, chipFix(3 * s, s, 5, 3.0), THRESHOLD);
    }
    expect(GpsReport.reportForFix(calc, fix(18, 6, 50), THRESHOLD)).toBeNull();
  });

  it('a scattered fix before any placed one says nothing', () => {
    expect(GpsReport.reportForFix(calc, chipFix(0, 0, 50, 3.0), THRESHOLD)).toBeNull();
  });

  it('says nothing on the first good fix (no velocity yet)', () => {
    expect(GpsReport.reportForFix(calc, fix(0, 0), THRESHOLD)).toBeNull();
  });

  it('reports a runner standing still as not moving', () => {
    GpsReport.reportForFix(calc, fix(0, 0), THRESHOLD);
    let report = null;
    for (let s = 1; s <= 5; s++) {
      report = GpsReport.reportForFix(calc, fix(0, s), THRESHOLD);
    }
    expect(report).not.toBeNull();
    expect(report.moving).toBe(false);
  });

  it('reports a runner at 3 m/s as moving, with a pace', () => {
    let report = null;
    for (let s = 0; s <= 10; s++) {
      report = GpsReport.reportForFix(calc, fix(3 * s, s), THRESHOLD);
    }
    expect(report.moving).toBe(true);
    expect(report.pace).toBeGreaterThan(250);
    expect(report.pace).toBeLessThan(420);
  });

  it('hands back only the fixes it used, for the saved track', () => {
    const used = [];
    const keep = (loc) => used.push(loc.timestamp);
    GpsReport.reportForFix(calc, fix(0, 0, 1000), THRESHOLD, keep);
    GpsReport.reportForFix(calc, fix(0, 1), THRESHOLD, keep);
    GpsReport.reportForFix(calc, fix(3, 2, 800), THRESHOLD, keep);
    GpsReport.reportForFix(calc, fix(6, 3), THRESHOLD, keep);
    expect(used).toEqual([fix(0, 1).timestamp, fix(6, 3).timestamp]);
  });

  it('keeps quiet when good GPS turns bad mid-run', () => {
    for (let s = 0; s <= 10; s++) {
      GpsReport.reportForFix(calc, fix(3 * s, s), THRESHOLD);
    }
    // Under a bridge: inaccurate fixes must not be read as "stopped".
    expect(GpsReport.reportForFix(calc, fix(33, 11, 500), THRESHOLD)).toBeNull();
    expect(GpsReport.reportForFix(calc, fix(36, 12, 500), THRESHOLD)).toBeNull();
  });
});

describe('GpsReport.fixFromPosition', () => {
  // Shaped like the Pebble phone app's geolocation fix: coords only, with an
  // optional timestamp and speed override.
  function position(lat, lng, timestamp, speed) {
    const pos = {
      coords: {
        latitude: lat === undefined ? LAT : lat,
        longitude: lng === undefined ? LNG : lng,
        accuracy: 5,
        altitude: 0,
        heading: 0,
        // NB: assigned verbatim, so passing undefined really tests undefined.
        speed: arguments.length >= 4 ? speed : 3.0
      }
    };
    if (timestamp !== undefined) {
      pos.timestamp = timestamp;
    }
    return pos;
  }

  it('uses nowMs when the position has no timestamp', () => {
    const fix = GpsReport.fixFromPosition(position(LAT, LNG), 1234567);
    expect(fix.timestamp).toBe(1234567);
    expect(fix.lat).toBe(LAT);
    expect(fix.lng).toBe(LNG);
    expect(fix.accuracy).toBe(5);
  });

  it('uses nowMs when the timestamp is not finite', () => {
    for (const bad of [NaN, undefined, null, Infinity]) {
      const pos = position(LAT, LNG, bad);
      expect(GpsReport.fixFromPosition(pos, 7654321).timestamp).toBe(7654321);
    }
  });

  it('keeps a finite timestamp', () => {
    const fix = GpsReport.fixFromPosition(position(LAT, LNG, 2000000), 9999999);
    expect(fix.timestamp).toBe(2000000);
  });

  it('maps invalid speeds to null (no chip speed)', () => {
    for (const bad of [-1, null, undefined, NaN]) {
      expect(GpsReport.fixFromPosition(position(LAT, LNG, 1000, bad), 1000).speed)
        .toBeNull();
    }
  });

  it('keeps real speed readings, including 0', () => {
    expect(GpsReport.fixFromPosition(position(LAT, LNG, 1000, 0), 1000).speed).toBe(0);
    expect(GpsReport.fixFromPosition(position(LAT, LNG, 1000, 3.2), 1000).speed)
      .toBeCloseTo(3.2);
  });
});
