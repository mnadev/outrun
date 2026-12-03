/**
 * pace_calculator.js - Pace calculation from GPS data
 *
 * Speed comes from the phone's GPS chip when it measures it (coords.speed, from
 * the Doppler shift -- far steadier than speed derived from positions), lightly
 * smoothed. Otherwise it comes from a constant-velocity Kalman filter over the
 * positions (gps_kalman.js). Pace is 1000 / speed.
 *
 * Distance is speed x time between fixes. Summing the length of the smoothed
 * path instead ran long: the filter overshoots every bend and noise adds
 * zig-zags. Across a gap in the fixes the straight line is counted, since the
 * runner may have stopped meanwhile.
 *
 * Gross outliers, out-of-order samples and inaccurate fixes are rejected before
 * any of this sees them.
 */

var GpsKalman = require('./gps_kalman');

/**
 * Calculate distance between two GPS coordinates (Haversine formula)
 * @param {number} lat1 
 * @param {number} lng1 
 * @param {number} lat2 
 * @param {number} lng2 
 * @returns {number} Distance in meters
 */
function haversineDistance(lat1, lng1, lat2, lng2) {
  var R = 6371000; // Earth radius in meters
  var dLat = toRad(lat2 - lat1);
  var dLng = toRad(lng2 - lng1);

  var a = Math.sin(dLat / 2) * Math.sin(dLat / 2) +
    Math.cos(toRad(lat1)) * Math.cos(toRad(lat2)) *
    Math.sin(dLng / 2) * Math.sin(dLng / 2);

  var c = 2 * Math.atan2(Math.sqrt(a), Math.sqrt(1 - a));
  return R * c;
}

function toRad(deg) {
  return deg * (Math.PI / 180);
}

// GPS filtering thresholds.
var MAX_ACCURACY_M = 30;   // drop fixes worse than this
var DEFAULT_ACCURACY_M = 25; // no usable accuracy (missing/null/NaN/Infinity/0):
                             // trust it less instead of rejecting it, or a phone
                             // that never reports accuracy could never track
var MAX_SPEED_MPS = 12.5;  // ~45 km/h; faster between two fixes is a GPS glitch
var STILL_SPEED_MPS = 0.5; // slower than this is standing still
var GAP_SEC = 5;           // fixes further apart than this: count the straight line
var CHIP_SMOOTHING = 0.3;  // weight of each new chip speed reading (~3 s average)
var CHIP_GLITCH_MPS = 1.5; // a bare 0 straight after this speed is "unknown"

/**
 * PaceCalculator - Tracks GPS positions and calculates pace
 */
function PaceCalculator() {
  this.locations = [];
  this.targetPace = 300; // Default 5:00/km
  this.windowSize = 5;   // Recent smoothed points kept for the track/elapsed
  this.totalDistance = 0;
  this.startTime = null;
  this.lastTimestamp = null; // latest accepted fix, for elapsed time
  this.currentSpeed = 0; // m/s: smoothed chip speed, or the filter's estimate
  this.fixSpeed = 0;     // m/s at the latest fix, for distance
  this.chipTrusted = false; // the phone has shown its GPS chip measures speed
  this.chipSpeed = null; // smoothed chip speed, m/s
  this.lastChip = null;  // the chip's previous raw reading, m/s
  this.kalman = new GpsKalman();
}

/**
 * Reset the calculator for a new run
 */
PaceCalculator.prototype.reset = function () {
  this.locations = [];
  this.totalDistance = 0;
  this.startTime = null;
  this.lastTimestamp = null;
  this.currentSpeed = 0;
  this.fixSpeed = 0;
  this.chipTrusted = false;
  this.chipSpeed = null;
  this.lastChip = null;
  this.kalman.reset();
};

/**
 * The phone's own speed reading for a fix, if it can be believed: a number,
 * not negative (iOS uses -1 for "invalid"), from a phone that has shown it
 * really measures speed (some report 0 when they don't know), and not a lone
 * 0 straight after running speed -- that's a glitch, while 0 after 0 (or after
 * slowing down) is a real stop.
 * @returns {number|null} m/s, or null to use the filter's speed instead
 */
PaceCalculator.prototype.chipReading = function (speed) {
  if (typeof speed !== 'number' || !isFinite(speed) || speed < 0) {
    return null;
  }
  var last = this.lastChip;
  this.lastChip = speed;
  if (speed >= STILL_SPEED_MPS) {
    this.chipTrusted = true;
  }
  if (!this.chipTrusted || (speed === 0 && last !== null && last >= CHIP_GLITCH_MPS)) {
    return null;
  }
  return speed;
};

/**
 * Add a new GPS location
 * @param {Object} location - {lat, lng, accuracy, timestamp, speed?} where
 *     speed is the phone's own reading in m/s, if it has one
 * @returns {boolean} whether the fix was used (false: rejected as noise)
 */
PaceCalculator.prototype.addLocation = function (location) {
  if (!location) {
    return false;
  }

  // Validate before anything else: a single non-finite fix must never reach
  // the filter -- it would poison the smoothing (and every getter) for the
  // rest of the run. Out-of-range coordinates are GPS garbage, and without a
  // finite timestamp no speed or elapsed time can be derived.
  if (typeof location.lat !== 'number' || !isFinite(location.lat) ||
      Math.abs(location.lat) > 90 ||
      typeof location.lng !== 'number' || !isFinite(location.lng) ||
      Math.abs(location.lng) > 180 ||
      typeof location.timestamp !== 'number' || !isFinite(location.timestamp)) {
    return false;
  }

  // A negative accuracy is how iOS marks the coordinates themselves invalid
  // (CLLocation.horizontalAccuracy < 0), not just a missing accuracy: reject.
  if (typeof location.accuracy === 'number' && isFinite(location.accuracy) &&
      location.accuracy < 0) {
    console.log('Skipping GPS reading with invalid accuracy: ' + location.accuracy + 'm');
    return false;
  }

  // No usable accuracy (missing, null, NaN, Infinity, 0): trust it less
  // instead of rejecting it, or a phone that never reports accuracy could
  // never track at all.
  if (typeof location.accuracy !== 'number' || !isFinite(location.accuracy) ||
      location.accuracy <= 0) {
    location.accuracy = DEFAULT_ACCURACY_M;
  }

  // Not a real chip speed reading (missing, NaN, negative): no chip speed.
  if (typeof location.speed !== 'number' || !isFinite(location.speed) ||
      location.speed < 0) {
    location.speed = null;
  }

  // Skip inaccurate readings
  if (location.accuracy > MAX_ACCURACY_M) {
    console.log('Skipping inaccurate GPS reading: ' + location.accuracy + 'm');
    return false;
  }

  // Set start time on first accepted location
  if (this.startTime === null) {
    this.startTime = location.timestamp;
  }

  var rawLat = location.lat;
  var rawLng = location.lng;

  if (this.locations.length > 0) {
    var prev = this.locations[this.locations.length - 1];
    var dt = (location.timestamp - prev.timestamp) / 1000; // seconds

    // Reject out-of-order / duplicate timestamps: we can't derive a speed, and
    // it would otherwise divide by zero or spike the pace -- and would corrupt
    // the filter's dt.
    if (dt <= 0) {
      console.log('Skipping out-of-order GPS sample');
      return false;
    }

    // Reject implausibly fast jumps (GPS glitch / teleport) against the RAW
    // previous fix, before the filter sees them, so one teleport can't yank the
    // estimate. Speed-based (not a flat cap) keeps genuine movement across a
    // sparse GPS gap (e.g. 200m over 60s).
    var rawDist = haversineDistance(prev.rawLat, prev.rawLng, rawLat, rawLng);
    if (rawDist > MAX_SPEED_MPS * dt) {
      console.log('Skipping GPS jump: ' + rawDist.toFixed(0) + 'm in ' + dt.toFixed(0) + 's');
      return false;
    }

    var gap = dt > GAP_SEC;
    if (gap) {
      // The filter's old velocity says nothing about a gap (you may have
      // stopped), and coasting on it drags its speed down for a while after.
      // Restart it from the previous fix instead: its speed becomes the
      // average over the gap, and it re-learns from the fixes that follow.
      this.kalman.reset();
      this.kalman.update(prev.rawLat, prev.rawLng, prev.accuracy, 0);
    }
    var est = this.kalman.update(rawLat, rawLng, location.accuracy, dt);

    var chip = this.chipReading(location.speed);
    var speed = chip === null ? est.speed : chip;
    if (chip === null) {
      this.currentSpeed = est.speed;
    } else {
      this.chipSpeed = this.chipSpeed === null
        ? chip : this.chipSpeed + CHIP_SMOOTHING * (chip - this.chipSpeed);
      this.currentSpeed = this.chipSpeed;
    }

    // Distance: average speed over the interval x its length -- or, across a
    // gap, the straight line, since the runner may have stopped meanwhile.
    var step = 0;
    var avgSpeed = (this.fixSpeed + speed) / 2;
    if (gap) {
      step = rawDist;
    } else if (avgSpeed >= STILL_SPEED_MPS) {
      step = avgSpeed * dt;
    }
    this.totalDistance += step;
    this.fixSpeed = speed;

    location.lat = est.lat; // store smoothed position for the track
    location.lng = est.lng;
    location.distance = step;
  } else {
    this.startStretch(location, 0);
  }
  return this.keep(location, rawLat, rawLng);
};

/**
 * Begin a fresh stretch of fixes at this one: the start, or after a pause.
 * The filter restarts here; speed is unknown until the next fix unless the
 * phone measured it.
 */
PaceCalculator.prototype.startStretch = function (location, distance) {
  this.kalman.reset();
  var first = this.kalman.update(location.lat, location.lng, location.accuracy, 0);
  var chip = this.chipReading(location.speed);
  location.lat = first.lat; // equals raw on the first fix
  location.lng = first.lng;
  location.distance = distance;
  this.currentSpeed = 0;
  this.chipSpeed = null;
  this.fixSpeed = chip === null ? 0 : chip;
};

// Record an accepted fix (location.lat/lng are smoothed by now; the raw fix
// is kept for the next outlier check).
PaceCalculator.prototype.keep = function (location, rawLat, rawLng) {
  location.rawLat = rawLat;
  location.rawLng = rawLng;
  this.locations.push(location);
  this.lastTimestamp = location.timestamp;
  if (this.locations.length > this.windowSize) {
    this.locations.shift();
  }
  return true;
};

/**
 * Whether there is a velocity estimate yet (needs two accepted fixes since
 * the start or the last resume).
 */
PaceCalculator.prototype.hasSpeed = function () {
  return this.locations.length >= 2;
};

/**
 * Pick up after a pause: the next fix starts a fresh stretch, so ground
 * covered while paused isn't counted. Distance and the run clock are kept.
 */
PaceCalculator.prototype.resumeAfterPause = function () {
  this.locations = []; // the next fix starts a fresh stretch
  this.currentSpeed = 0;
};

/**
 * Calculate current pace (seconds per kilometer) from the Kalman velocity
 * estimate. Smoother and lower-lag than dividing distance over a fixed window.
 * @returns {number} Pace in seconds/km, or 0 if insufficient data / stopped
 */
PaceCalculator.prototype.getCurrentPace = function () {
  // Need at least one post-init fix for a velocity estimate.
  if (this.locations.length < 2 || this.currentSpeed <= 0) {
    return 0;
  }

  // Pace = seconds per kilometer = 1000 / (meters per second).
  var pace = 1000 / this.currentSpeed;

  // Clamp to reasonable values
  if (pace < 120) pace = 120;  // Faster than 2:00/km is probably GPS error
  if (pace > 1200) pace = 1200; // Slower than 20:00/km is walking/stopped

  return Math.round(pace);
};

/**
 * Get total distance in meters
 */
PaceCalculator.prototype.getTotalDistance = function () {
  return Math.round(this.totalDistance);
};

/**
 * Current ground speed in m/s from the Kalman estimate (0 before the first
 * post-init fix). Used to decide movement for auto-pause.
 */
PaceCalculator.prototype.getCurrentSpeed = function () {
  return this.currentSpeed;
};

/**
 * Get elapsed time in seconds
 */
PaceCalculator.prototype.getElapsedTime = function () {
  if (this.startTime === null || this.lastTimestamp === null) {
    return 0;
  }
  return Math.round((this.lastTimestamp - this.startTime) / 1000);
};

/**
 * Get target pace
 */
PaceCalculator.prototype.getTargetPace = function () {
  return this.targetPace;
};

/**
 * Set target pace
 */
PaceCalculator.prototype.setTargetPace = function (pace) {
  this.targetPace = pace;
};

/**
 * Get average pace for entire run
 */
PaceCalculator.prototype.getAveragePace = function () {
  var distance = this.getTotalDistance();
  var time = this.getElapsedTime();

  if (distance < 1 || time < 1) {
    return 0;
  }

  return Math.round((time / distance) * 1000);
};

/**
 * Get GPS track for server sync
 * Returns array of {lat, lng, timestamp} with timestamps relative to start.
 * Reads the lat/lng fields that addLocation() actually stores (the geolocation
 * API uses coords.latitude/longitude, but addLocation normalizes to lat/lng).
 */
PaceCalculator.prototype.getGpsTrack = function () {
  if (!this.startTime || this.locations.length === 0) {
    return [];
  }

  var startTime = this.startTime;
  return this.locations.map(function (loc) {
    return {
      lat: loc.lat,
      lng: loc.lng,
      timestamp: loc.timestamp - startTime
    };
  });
};

// Shared with the auto-pause decision, so "standing still" means one thing.
PaceCalculator.STILL_SPEED_MPS = STILL_SPEED_MPS;
// Accuracy assumed when a fix reports none usable (missing/null/NaN/0).
PaceCalculator.DEFAULT_ACCURACY_M = DEFAULT_ACCURACY_M;

module.exports = PaceCalculator;

