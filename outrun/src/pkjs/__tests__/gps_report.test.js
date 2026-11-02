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
