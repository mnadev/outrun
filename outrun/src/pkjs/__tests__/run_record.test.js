var RunRecord = require('../run_record');

// One fix a second for `n` seconds from t0 (absolute ms).
function track(n, t0) {
  var points = [];
  for (var i = 0; i < n; i++) {
    points.push({ lat: 40 + i * 1e-5, lng: -74, timestamp: t0 + i * 1000 });
  }
  return points;
}

var PHONE = { elapsed: 4000, distance: 10400, avgPace: 385, targetPace: 300 };

var SUMMARY = {
  version: 1,
  elapsedSec: 3725,
  distanceM: 10250,
  targetPace: 300,
  avgHr: 151,
  catches: 2,
  closestCallM: 3,
  chased: true,
  planned: true,
  planCompleted: true,
  planIndex: 2,
  finalLeadM: 42,
  zoneSec: [60, 300, 1800, 900, 65],
  avgCadence: 172
};

describe('run_record', function () {
  test('the watch record is the authority', function () {
    var r = RunRecord.buildRunRecord(SUMMARY, PHONE, track(10, 1000));
    expect(r.elapsed).toBe(3725);
    expect(r.distance).toBe(10250);
    expect(r.avgPace).toBe(363); // 3725 s over 10.25 km
    expect(r.avgHr).toBe(151);
    expect(r.catches).toBe(2);
    expect(r.closestCallM).toBe(3);
    expect(r.targetPace).toBe(300);
    expect(r.escaped).toBe(true); // 42 m clear at the end
    expect(r.hrZonesSec).toEqual([60, 300, 1800, 900, 65]);
    expect(r.avgCadence).toBe(172);
    expect(Math.round(r.composure)).toBe(79);
  });

  test('caught at the end is not escaped, whatever the pace', function () {
    var caught = Object.assign({}, SUMMARY, { finalLeadM: 0 });
    expect(RunRecord.buildRunRecord(caught, PHONE, []).escaped).toBe(false);
  });

  test('a run without a chase is never caught and has no target', function () {
    var free = Object.assign({}, SUMMARY, { chased: false, targetPace: 0, finalLeadM: 0, avgHr: 0 });
    var r = RunRecord.buildRunRecord(free, PHONE, []);
    expect(r.escaped).toBe(true);
    expect(r.targetPace).toBeNull();
    expect(r.avgHr).toBeNull();
    expect(r.composure).toBe(100);
  });

  test('a run too short to have a pace saves pace 0', function () {
    var tiny = Object.assign({}, SUMMARY, { distanceM: 5 });
    expect(RunRecord.buildRunRecord(tiny, PHONE, []).avgPace).toBe(0);
  });

  test('without a watch record the phone numbers stand in', function () {
    var r = RunRecord.buildRunRecord(null, PHONE, track(3, 0));
    expect(r.elapsed).toBe(4000);
    expect(r.distance).toBe(10400);
    expect(r.avgPace).toBe(385);
    expect(r.escaped).toBe(r.composure >= 50);
    expect(r.avgHr).toBeUndefined();
  });

  test('the saved track is the whole run, thinned, from 0', function () {
    var r = RunRecord.buildRunRecord(SUMMARY, PHONE, track(601, 5000));
    // 601 fixes a second apart -> every 2 s: 301 points, first and last kept.
    expect(r.gpxData.length).toBe(301);
    expect(r.gpxData[0].timestamp).toBe(0);
    expect(r.gpxData[r.gpxData.length - 1].timestamp).toBe(600000);
  });

  test('a very long run is thinned evenly to the cap', function () {
    var long = RunRecord.thinTrack(track(30001, 0), 2000, 5000);
    expect(long.length).toBe(5000);
    expect(long[0].timestamp).toBe(0);
    expect(long[4999].timestamp).toBe(30000000);
  });

  test('thinning keeps a lone or empty track', function () {
    expect(RunRecord.thinTrack([], 2000, 5000)).toEqual([]);
    expect(RunRecord.gpxFromTrack(track(1, 7)).length).toBe(1);
  });
});
