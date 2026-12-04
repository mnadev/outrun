/**
 * run_record.js - What the phone saves for a finished run.
 *
 * The watch's record (sent with STOP, see watch_commands.parseRunSummary) is
 * the authority: it is what the runner saw on the wrist, with every pause
 * taken out, plus heart rate and the chase. Without one (an older watch build,
 * a lost message, the Pebble Classic) the phone's own numbers stand in.
 */

// The saved track: every accepted fix, but at least this far apart and at
// most this many points (thinned evenly beyond), first and last always kept.
var GPX_MIN_GAP_MS = 2000;
var GPX_MAX_POINTS = 5000;

/**
 * Thin a track to at least minGapMs between points, then evenly to at most
 * maxPoints. The first and last points always stay.
 * @param {Array<{lat:number, lng:number, timestamp:number}>} track
 * @returns {Array} a new array (points are shared, not copied)
 */
function thinTrack(track, minGapMs, maxPoints) {
  if (!track || track.length === 0) {
    return [];
  }
  var spaced = [track[0]];
  for (var i = 1; i < track.length - 1; i++) {
    if (track[i].timestamp - spaced[spaced.length - 1].timestamp >= minGapMs) {
      spaced.push(track[i]);
    }
  }
  if (track.length > 1) {
    spaced.push(track[track.length - 1]);
  }
  if (spaced.length <= maxPoints) {
    return spaced;
  }
  var even = [];
  var step = (spaced.length - 1) / (maxPoints - 1);
  for (var k = 0; k < maxPoints; k++) {
    even.push(spaced[Math.round(k * step)]);
  }
  return even;
}

/**
 * The saved track, thinned, with timestamps relative to its first point.
 */
function gpxFromTrack(track) {
  var thin = thinTrack(track, GPX_MIN_GAP_MS, GPX_MAX_POINTS);
  if (thin.length === 0) {
    return [];
  }
  var t0 = thin[0].timestamp;
  return thin.map(function (p) {
    return { lat: p.lat, lng: p.lng, timestamp: p.timestamp - t0 };
  });
}

function composureFor(avgPace, targetPace) {
  // How close to the target the run averaged: 100 = on it.
  if (avgPace > 0 && targetPace > 0) {
    return Math.max(0, Math.min(100, 100 - Math.abs(1 - avgPace / targetPace) * 100));
  }
  return 100;
}

/**
 * The run to save.
 * @param {Object|null} summary the watch's record, or null
 * @param {{elapsed:number, distance:number, avgPace:number, targetPace:number}} phone
 *   the phone's own numbers (seconds, meters, sec/km)
 * @param {Array<{lat:number, lng:number, timestamp:number}>} track every
 *   accepted fix of the run (absolute ms)
 * @returns {Object} for ServerClient.saveRun
 */
function buildRunRecord(summary, phone, track) {
  if (!summary) {
    var composure = composureFor(phone.avgPace, phone.targetPace);
    return {
      distance: phone.distance,
      elapsed: phone.elapsed,
      avgPace: phone.avgPace,
      composure: composure,
      escaped: composure >= 50,
      gpxData: gpxFromTrack(track)
    };
  }
  var distance = summary.distanceM;
  var elapsed = summary.elapsedSec;
  var avgPace = distance >= 10 ? Math.round(elapsed * 1000 / distance) : 0;
  return {
    distance: distance,
    elapsed: elapsed,
    avgPace: avgPace,
    composure: composureFor(avgPace, summary.targetPace),
    // The wrist's verdict: still ahead at the end (a run without a chase
    // was never caught).
    escaped: !summary.chased || summary.finalLeadM > 0,
    gpxData: gpxFromTrack(track),
    avgHr: summary.avgHr > 0 ? summary.avgHr : null,
    catches: summary.catches,
    closestCallM: summary.closestCallM,
    targetPace: summary.targetPace > 0 ? summary.targetPace : null,
    // Seconds in heart-rate zones Z1..Z5 (a watch with heart rate, v2 record).
    hrZonesSec: summary.zoneSec || null,
    // Steps a minute from the watch's pedometer (v3 record).
    avgCadence: summary.avgCadence || null
  };
}

module.exports = {
  GPX_MIN_GAP_MS: GPX_MIN_GAP_MS,
  GPX_MAX_POINTS: GPX_MAX_POINTS,
  thinTrack: thinTrack,
  gpxFromTrack: gpxFromTrack,
  buildRunRecord: buildRunRecord
};
