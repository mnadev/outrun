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

var M_PER_DEG = 6371000 * Math.PI / 180; // meters per degree of latitude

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
// Process-noise policy for the Kalman filter: white GPS jitter dominates at
// walking pace (heavy smoothing avoids rectifying noise into distance) but
// the filter must stay responsive at running pace (corners, pace changes).
// Linear in speed: a walk gets ~0.45, a 3:20/km run ~0.9.
var KALMAN_ACCEL_BASE = 0.22;
var KALMAN_ACCEL_PER_MPS = 0.28; // + per m/s of current speed, capped at 5
// Moving/still hysteresis. With a Doppler chip speed the raw readings are
// steadier than any position-derived speed, so the decision uses them
// directly: moving the moment one reads running, still only after two
// consecutive below-still ones (one noisy sample can't auto-pause the run).
var CHIP_MOVE_MPS = 0.8;
var CHIP_STILL_COUNT = 2;
// Positions-only: net displacement over a trailing window of accepted fixes.
// A per-fix speed threshold can't separate a 1.1 m/s walk from standing
// still (both read ~0.4-0.5 +/- 0.35 m/s), but over 30 s a walk nets ~33 m
// while open-sky still nets ~4 m -- and city still meanders (path >> net).
// Exit (moving -> still): the window went quiet (net rate < 0.4 m/s), the
// short-window net is sub-meter, or the filter reads still twice running on
// an 8+ s window (a walk never reads that slow twice; stillness does).
// Enter (still -> moving): short window moved 5+ m at 0.6+ m/s, or a full
// window nets 15+ m going somewhere (ratio < 3). The floors keep a real
// walk moving and real stillness still; the ratio blocks city drift.
// Fast transitions at running pace, on short trailing sub-windows. The
// 30 s window above is too slow once the runner was moving at running
// pace: its running history keeps the net high for ~25 s after a stop (a
// 30 s traffic-light stop stays invisible to the watch's auto-pause) and
// keeps it low for ~6-9 s after a restart (city restarts lose ~4% of the
// distance). The short window reacts in seconds; the 30 s window still
// decides everything at walk pace and below, where short scales cannot
// separate a walk from standing still.
// Walk-speed entry on a LONG (120 s) trailing window, with NO path/net
// ratio test. Over 30 s a 1.1 m/s walk (33 m) and city still drift (~10 m
// per axis, mean-reverting) overlap, and jitter inflates the walk's path
// (ratio ~5+) so the ratio test rejects real walks -- once a city walk
// drops to still it can never re-enter. The drift is bounded while a walk
// grows linearly, so over 120 s they separate: a walk nets ~125 m (min
// ~65 m) while city still nets ~14 m (max ~51 m). Entering at 58 m net
// with no ratio test keeps a city walk moving (a dip below the bar heals
// on the next fix: the window still holds the walk) while city still
// never trips it. No entry credit: the walk-start drop (~100 m, ~5%) fits
// the distance budget, while crediting net displacement would hand every
// false still entry up to the cap in phantom meters.
// Running contexts never reach this rule (see recentRun below), so stops
// and run restarts behave exactly as before.
var WIN_LONG_SEC = 120;         // walk/still separation window (raw fixes kept this long)
var WIN_LONG_MIN_SPAN_SEC = 100; // ...must span this much (a few missing fixes OK)
var WIN_LONG_ENTRY_NET_M = 58;  // ...with at least this net displacement
// Spurious-latch release: the 15 s ledger latch above can trip on a walk
// (a start-up filter spike reads 2.6-2.8 m/s for a few seconds in city
// jitter). Sustained walk-band ledger over the full 120 s proves walking,
// so it clears the latch; a real stop reads ~0 and running reads 2.5+,
// neither of which clears it.
var UNLATCH_SPAN_SEC = 120;
var UNLATCH_MIN_SPAN_SEC = 100;
var UNLATCH_LO_MPS = 0.4;
var UNLATCH_HI_MPS = 1.8;
// Walk-band speed-bias correction: the filter's speed magnitude rectifies
// velocity noise, so in city jitter it reads ~+13% high at walking pace
// (1.1 reads ~1.24) while open sky stays unbiased -- a fully-moving city
// walk would over-count ~+12% with no moving-decision fix available (the
// decision is already correct there). Subtracting a fraction of the
// filter's own velocity variance debiases slow positions-only fixes:
// E|v_hat|^2 = |v|^2 + Pvv, so sqrt(max(0, s^2 - k*Pvv)) with small k.
// Gated to walk/still contexts (never latched running pace) and below
// 2 m/s: running pace and chip speeds are untouched, so run pace/distance
// baselines cannot shift; still phantoms shrink as a bonus.
var WALK_BIAS_MAX_MPS = 2.0;
var WALK_BIAS_K = 0.04;
// Fast exit needs the runner to have been RUNNING: the distance ledger
// rate over the trailing 30 s above ARM_LEDGER_RATE_MPS (a 1.1 m/s walk
// reads ~1.1, running ~3.3, so a walk never fast-exits). Then the trailing
// 8 s looking stopped -- a small net, or city-style meander (path >> net
// while genuine running reads ~1-2) -- ends the run within seconds.
// Fast entry needs the runner to have been RUNNING recently (recentRun: the
// ledger rate over the trailing 15 s exceeded LATCH_LEDGER_RATE_MPS -- a walk
// reads ~1.1, running ~3.3 -- so walks and pure stillness never fast-enter).
// Then the trailing 6 s netting 8+ m going somewhere straight enters within
// a couple of fixes of a restart.
// A fast entry is PROVISIONAL (probation): city wander goes straight for a
// few seconds often enough that the trigger false-fires during a stop. Ten
// seconds later the 15 s window re-checks: still 15+ m out and going straight
// confirms it (plus a credit for the ground covered during the entry delay,
// which restarts otherwise lose), otherwise the run reverts to still and the
// meanwhile-accrued meters are clawed back (ledger samples included), so a
// false entry costs no distance. The still/city targets count distance, not
// flips, which is what makes this safe.
var FAST_EXIT_SPAN_SEC = 6;
var FAST_EXIT_NET_M = 8;
var FAST_EXIT_RATIO = 4.5;
var ARM_SPAN_SEC = 30;
var ARM_MIN_SPAN_SEC = 15;
var ARM_LEDGER_RATE_MPS = 1.8;
var LATCH_SPAN_SEC = 15;
var LATCH_MIN_SPAN_SEC = 10;
var LATCH_LEDGER_RATE_MPS = 2.5;
var FAST_ENTRY_SPAN_SEC = 4;
var FAST_ENTRY_NET_M = 8;
var FAST_ENTRY_RATIO = 2.5;
var PROBATION_SEC = 10;
var PROBATION_EXTEND_SEC = 5;
var CONFIRM_SPAN_SEC = 10;
var CONFIRM_NET_M = 15;
var CONFIRM_RATIO = 3;
var CREDIT_STILL_SEC = 15; // credit only when still this long before entry
var CREDIT_CAP_M = 15;
var WIN_SEC = 30;          // trailing window of accepted fixes
var WIN_EXIT_SPAN_SEC = 15; // rate exit needs this much window
var WIN_EXIT_RATE_MPS = 0.4;
var WIN_EXIT_ASSIST_SEC = 8; // ...or this much with the filter still twice
var WIN_EXIT_ASSIST_MPS = 0.3;
var WIN_STILL_NET_M = 1.0; // sub-meter net on a short window is standing still
var WIN_ENTRY_SPAN_SEC = 2;
var WIN_ENTRY_NET_M = 5;
var WIN_ENTRY_RATE_MPS = 0.6;
var WIN_RATIO_ENTRY = 3.5; // partial-window entry needs fairly straight travel
var WIN_FULL_SPAN_SEC = 25;
var WIN_FULL_ENTRY_NET_M = 15;
var WIN_RATIO_MOVE = 3;    // full-window entry needs purposeful travel: city
                           // drift wanders at path/net 4+, a walk reads ~2
// Positions-only pace comes from distance over a short window, not the
// filter's speed: the filter lags 90-degree corners (pace is 1/speed, so
// every corner dip biases the mean), while the distance ledger stays nearly
// unbiased. The window keeps pace responsive (a step change sweeps through
// in ~WIN seconds); chip phones keep the smoothed chip pace.
var PACE_WIN_SEC = 7;
// After a re-anchor the fresh GPS is chaos for a few seconds (and the pace
// window is empty), so the reported pace holds the pre-teleport cruising
// pace -- measured over the minute before the last good fix -- until the
// window refills. The runner's pace likely didn't change in the gap.
var HOLD_AFTER_ANCHOR_SEC = 8;
var HOLD_BASELINE_SEC = 120;
var HOLD_MIN_SPAN_SEC = 30;
// Outlier gate vs the filter's coasted prediction: reject when the
// innovation (measurement vs prediction) exceeds
// max(25 m, 3*sqrt(predicted position variance + measurement variance)).
// The predicted variance grows across a gap (coasting with uncertain
// velocity), so a long gap forgives more -- but it excludes the
// white-acceleration process noise, which would explode as dt^4 and forgive
// any teleport. In addition to the raw-speed check, for multipath jumps
// that stay under the speed cap.
// Re-anchor: after this many consecutive rejected fixes that agree with each
// other (each within 20 m + 12.5 m/s*dt of the previous rejected one), the
// runner is really at the new spot (multipath ended, GPS re-acquired), so
// restart the stretch at the latest rejected fix. The jump itself is never
// counted: when the anchor is reachable from the last accepted fix it is
// treated like any gap crossing (the straight line is counted), otherwise
// the stretch restarts at 0 for the gap.
var OUTLIER_FLOOR_M = 25;
var OUTLIER_SIGMA_K = 3;
var REANCHOR_COUNT = 3;
var REANCHOR_AGREE_M = 20;
var REANCHOR_AGREE_RATE_MPS = 12.5; // == MAX_SPEED_MPS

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
  this.chipActive = false; // the latest fix carried a usable chip reading
  this.lastChip = null;  // the chip's previous raw reading, m/s
  this.moving = false;   // hysteresis state: reports and distance use this
  this.stillCount = 0;   // consecutive below-still raw chip readings
  this.quietCount = 0;   // consecutive fast-exit-quiet fixes (see updateMoving)
  this.prevSpeed = null; // currentSpeed at the previous fix (exit confirmation)
  this.recentRun = false; // the ledger has shown running pace (see updateMoving):
                         // only then may the fast entry fire (walks never do)
  this.stillSince = 0;   // timestamp the run last went still (for the credit
                         // gate: only a restart after real stillness credits)
  this.justReverted = false; // the last transition was a revert (see above)
  this.probation = 0;    // fixes left of provisional moving (fast entry): the
                         // 15 s window confirms or reverts at the end of it
  this.entryDist = 0;    // totalDistance when the provisional entry happened
  this.entryTime = 0;    // timestamp of the entry fix, for the clawback
  this.win = [];         // trailing raw accepted fixes {t, lat, lng}, for moving
  this.paceHist = [];    // trailing {t, d} ledger samples, for positions-only pace
  this.rejected = [];    // consecutive rejected fixes (for the re-anchor)
  this.goodState = null; // last accepted NON-GAP fix {lat,lng,speed,t,d}: the
                         // speed/heading a re-anchor seeds from (a gap fix's
                         // own speed may be yanked by the jump) and the
                         // ledger point the hold pace is measured from
  this.holdPace = 0;     // post-re-anchor held cruising pace (s/km), 0: none
  this.holdUntil = 0;    // ledger timestamp the hold expires at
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
  this.chipActive = false;
  this.lastChip = null;
  this.moving = false;
  this.stillCount = 0;
  this.quietCount = 0;
  this.prevSpeed = null;
  this.recentRun = false;
  this.stillSince = 0;
  this.justReverted = false;
  this.probation = 0;
  this.entryDist = 0;
  this.entryTime = 0;
  this.win = [];
  this.paceHist = [];
  this.rejected = [];
  this.goodState = null;
  this.holdPace = 0;
  this.holdUntil = 0;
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
      return this.noteRejected(location);
    }

    // Outlier gate against the filter's coasted prediction: multipath can
    // displace a fix by tens of meters while staying under the speed cap
    // (e.g. an 80 m jump over an 11 s gap reads as ~4-10 m/s). The
    // prediction coasts with the estimated velocity, so a runner who held
    // course lands near it; a teleported fix lands far. Across a gap the
    // coasted variance grows (uncertain velocity x dt), so a long gap
    // forgives more. An accepted fix clears the rejection streak.
    var predicted = this.kalman.coast(dt);
    var innov = haversineDistance(predicted.lat, predicted.lng, rawLat, rawLng);
    var spread = OUTLIER_SIGMA_K * Math.sqrt(predicted.varE + predicted.varN +
      2 * this.kalman.measurementVariance(location.accuracy));
    var gate = spread > OUTLIER_FLOOR_M ? spread : OUTLIER_FLOOR_M;
    if (innov > gate) {
      console.log('Skipping GPS outlier: ' + innov.toFixed(0) + 'm off prediction');
      return this.noteRejected(location);
    }
    this.rejected = [];

    var gap = dt > GAP_SEC;
    if (gap) {
      // The filter's old velocity says nothing about a gap (you may have
      // stopped), and coasting on it drags its speed down for a while after.
      // Restart it from the previous fix instead: its speed becomes the
      // average over the gap, and it re-learns from the fixes that follow.
      this.kalman.reset();
      this.kalman.update(prev.rawLat, prev.rawLng, prev.accuracy, 0);
    }
    // White noise dominates at walking pace but the filter must stay
    // responsive at running pace: scale the process noise with speed.
    this.kalman.accelNoise = KALMAN_ACCEL_BASE +
      KALMAN_ACCEL_PER_MPS * Math.min(this.currentSpeed, 5);
    var est = this.kalman.update(rawLat, rawLng, location.accuracy, dt);

    var chip = this.chipReading(location.speed);
    this.chipActive = chip !== null;
    var speed = chip === null ? est.speed : chip;
    if (chip === null && !this.recentRun && speed < WALK_BIAS_MAX_MPS) {
      // Walk-band debias (see WALK_BIAS_*). Running contexts keep the raw
      // estimate: their ledger latched recentRun, so only walks and
      // stillness ever correct. (recentRun here is last fix's; the latch
      // for this fix resolves in updateMoving below -- a one-fix lag on a
      // minutes-scale latch, and run speeds skip the correction anyway.)
      speed = this.unbiasWalkSpeed(speed);
    }
    if (chip === null) {
      this.currentSpeed = est.speed;
    } else {
      this.chipSpeed = this.chipSpeed === null
        ? chip : this.chipSpeed + CHIP_SMOOTHING * (chip - this.chipSpeed);
      this.currentSpeed = this.chipSpeed;
    }
    this.pushWindow(location.timestamp, rawLat, rawLng);
    this.updateMoving(chip);

    // Distance: average speed over the interval x its length -- or, across a
    // gap, the straight line, since the runner may have stopped meanwhile.
    // While still the runner covers nothing, so a still fix adds nothing:
    // GPS wander around a stopped runner must not become phantom miles. A
    // first fast-exit-quiet fix is provisional stillness (the exit needs two
    // in a row): it adds nothing, and neither does a run of them, so a stop
    // onset stops accruing well before the exit lands.
    var step = 0;
    var avgSpeed = (this.fixSpeed + speed) / 2;
    if (gap) {
      step = rawDist;
    } else if (this.moving && this.quietCount === 0) {
      step = avgSpeed * dt;
      if (!this.chipActive && this.probation === 0 && this.armedForFastExit()) {
        var w6 = this.subWindow(6);
        if (w6 !== null && w6.span >= 2 && w6.net < FAST_EXIT_NET_M &&
            avgSpeed * w6.span > w6.net) {
          step = w6.net / w6.span * dt;
        }
      }
    }
    this.totalDistance += step;
    this.fixSpeed = speed;
    this.pushPaceSample(location.timestamp);
    this.prevSpeed = this.currentSpeed;
    if (!gap) {
      // A clean fix: the speed and heading a later re-anchor seeds from.
      // (A gap fix's own speed may be yanked by the jump it just counted.)
      this.goodState = { lat: rawLat, lng: rawLng, speed: speed, t: location.timestamp, d: this.totalDistance };
    }

    location.lat = est.lat; // store smoothed position for the track
    location.lng = est.lng;
    location.distance = step;
  } else {
    this.startStretch(location, 0);
    this.pushWindow(location.timestamp, rawLat, rawLng);
    this.pushPaceSample(location.timestamp);
    this.goodState = { lat: rawLat, lng: rawLng, speed: this.fixSpeed, t: location.timestamp, d: this.totalDistance };
  }
  return this.keep(location, rawLat, rawLng);
};

/**
 * Begin a fresh stretch of fixes at this one: the start, or after a pause.
 * The filter restarts here; speed is unknown until the next fix unless the
 * phone measured it. Movement starts undecided (still): the window or the
 * chip's first readings decide within a couple of fixes.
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
  this.chipActive = chip !== null;
  this.fixSpeed = chip === null ? 0 : chip;
  this.moving = false;
  this.stillCount = 0;
  this.quietCount = 0;
  this.prevSpeed = null;
  this.probation = 0;
  this.entryDist = 0;
  this.entryTime = 0;
  this.win = [];
  this.paceHist = [];
  this.goodState = null;
  this.holdPace = 0;
  this.holdUntil = 0;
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
 * Join the moving window with an accepted raw fix (pruned to WIN_LONG_SEC:
 * the 30 s rules read the trailing 30 s via subWindow, the walk/still
 * separation reads the trailing 120 s).
 * Called before the moving decision so the current fix counts.
 */
PaceCalculator.prototype.pushWindow = function (timestamp, rawLat, rawLng) {
  this.win.push({ t: timestamp, lat: rawLat, lng: rawLng });
  var cutoff = timestamp - WIN_LONG_SEC * 1000;
  while (this.win.length > 2 && this.win[0].t < cutoff) {
    this.win.shift();
  }
};

/**
 * Sample the distance ledger for the positions-only pace window.
 * Called after the ledger advanced for this fix.
 */
PaceCalculator.prototype.pushPaceSample = function (timestamp) {
  this.paceHist.push({ t: timestamp, d: this.totalDistance });
  // Retained ~75 s: the short pace window reads the trailing seconds, the
  // post-re-anchor hold reads the minute before the last good fix.
  var cutoff = timestamp - (HOLD_BASELINE_SEC + 15) * 1000;
  while (this.paceHist.length > 2 && this.paceHist[0].t < cutoff) {
    this.paceHist.shift();
  }
};

/**
 * Whether there is a velocity estimate yet (needs two accepted fixes since
 * the start or the last resume).
 */
/**
 * A fix too scattered to place (accuracy beyond MAX_ACCURACY_M) still carries
 * the chip's Doppler speed, which is measured independently of the position:
 * downtown, positions scatter while the speed stays good. Use it for speed and
 * movement only, so the watch's pace stays live; the position, the track and
 * the distance wait for the next fix that can be placed. After a short burst
 * its average speed spans the interval, so nothing is lost; after one longer
 * than GAP_SEC the straight line is counted, exact on a straight road and
 * short of the true path around corners.
 * Call only after addLocation() rejected the fix.
 * @returns {boolean} the speed was used
 */
PaceCalculator.prototype.useSpeedOnly = function (location) {
  if (!location || !(location.accuracy > MAX_ACCURACY_M) ||
      this.locations.length === 0 || !(location.timestamp > this.lastTimestamp)) {
    return false;
  }
  var chip = this.chipReading(location.speed);
  if (chip === null) {
    return false;
  }
  this.chipActive = true;
  this.chipSpeed = this.chipSpeed === null
    ? chip : this.chipSpeed + CHIP_SMOOTHING * (chip - this.chipSpeed);
  this.currentSpeed = this.chipSpeed;
  this.updateMoving(chip);
  return true;
};

PaceCalculator.prototype.hasSpeed = function () {
  return this.locations.length >= 2;
};

/**
 * Debias a slow positions-only filter speed (see WALK_BIAS_*). Callers gate
 * this to walk/still contexts (see addLocation); running pace and chip
 * speeds pass through untouched.
 * @param {number} s the filter's speed magnitude in m/s (< WALK_BIAS_MAX_MPS)
 * @returns {number} the debiased speed in m/s
 */
PaceCalculator.prototype.unbiasWalkSpeed = function (s) {
  var corr = s * s - WALK_BIAS_K * this.kalman.speedVariance();
  return corr > 0 ? Math.sqrt(corr) : 0;
};

/**
 * Update the moving/still hysteresis state from this fix. The MOVING report
 * and the distance gate both read this, so "standing still" means one thing.
 * @param {number|null} chipSpeed the validated raw chip reading, if any
 */
PaceCalculator.prototype.updateMoving = function (chipSpeed) {
  var wasMoving = this.moving;
  if (chipSpeed !== null && this.chipTrusted) {
    // Doppler speed is steadier than any position-derived speed, so the
    // decision uses the RAW readings: moving the moment one reads running,
    // still only after two consecutive below-still ones, so a single noisy
    // sample can't auto-pause the run. Between the lines the state holds.
    // The chip is authoritative: it also settles any provisional
    // positions-only entry (kept, not clawed back).
    if (chipSpeed >= CHIP_MOVE_MPS) {
      this.moving = true;
      this.stillCount = 0;
    } else if (chipSpeed < STILL_SPEED_MPS) {
      this.stillCount = this.stillCount + 1;
      if (this.stillCount >= CHIP_STILL_COUNT) {
        this.moving = false;
      }
    } else {
      this.stillCount = 0;
    }
    this.probation = 0;
    this.quietCount = 0;
    if (wasMoving && !this.moving) {
      this.stillSince = this.lastTimestamp;
    }
    return;
  }
  // Positions-only: net displacement over a trailing window of accepted
  // fixes (see windowStats). A walk nets ~11 m in 10 s where standing still
  // nets ~1-2 m; city multipath meanders instead of travelling (path >> net).
  // Once the ledger has shown running pace (recentRun latch: a 30 s stop
  // does not clear it, only a reset does), the fast entry/exit below react
  // in seconds; walks and pure stillness never arm them. A start-up filter
  // spike can trip the latch on a walk, so sustained walk-band ledger over
  // the full 120 s releases it again (a stop reads ~0, running reads 2.5+).
  if (!this.recentRun &&
      this.ledgerRate(LATCH_SPAN_SEC, LATCH_MIN_SPAN_SEC) > LATCH_LEDGER_RATE_MPS) {
    this.recentRun = true;
  }
  if (this.recentRun) {
    var sustained = this.ledgerRate(UNLATCH_SPAN_SEC, UNLATCH_MIN_SPAN_SEC);
    if (sustained > UNLATCH_LO_MPS && sustained < UNLATCH_HI_MPS) {
      this.recentRun = false;
    }
  }
  var w = this.windowStats();
  if (w === null) {
    return; // too little window yet: hold the state
  }
  if (this.moving) {
    if (this.probation > 0) {
      // A provisional fast entry: confirm it or revert it, but never
      // fast-exit meanwhile -- the window still holds pre-entry stillness,
      // which would instantly un-enter a genuine restart.
      this.probation--;
      if (this.probation <= 0) {
        var c = this.subWindow(15);
        if (c !== null && c.span >= CONFIRM_SPAN_SEC &&
            c.net >= CONFIRM_NET_M && c.ratio < CONFIRM_RATIO) {
          this.probation = 0; // confirmed: the runner is going somewhere
                        // Credit the entry delay's ground, but only after real stillness
          // (a restart): mid-run churn re-enters within seconds, and nothing
          // was lost there worth crediting.
          if (this.entryTime - this.stillSince >= CREDIT_STILL_SEC * 1000) {
            this.creditEntry(c);
          }
        } else if (c !== null && c.span >= CONFIRM_SPAN_SEC) {
          this.revertEntry();
        } else {
          this.probation = PROBATION_EXTEND_SEC; // too little window: re-check
        }
      }
    } else if (this.armedForFastExit() && this.fastExitQuiet() &&
        this.ledgerRate(PROBATION_SEC, FAST_EXIT_SPAN_SEC) < ARM_LEDGER_RATE_MPS) {
      // One quiet window is often city jitter on a slow patch, not a stop:
      // count two of them (CHIP_STILL_COUNT) before calling it a stop. The
      // count itself needs the trailing ledger to have fallen off running
      // pace (the latch window, the arming bar): a patch the phone still
      // counts through must not even start the count.
      if (this.quietCount === 0 && this.paceHist.length >= 2 &&
          this.win.length >= 2) {
        var prevT = this.win[this.win.length - 2].t;
        if (this.win[this.win.length - 1].t - prevT <= GAP_SEC * 1000) {
          var n = this.paceHist.length;
          var prevStep = this.paceHist[n - 1].d - this.paceHist[n - 2].d;
          if (prevStep > 0) {
            this.totalDistance -= prevStep;
            this.paceHist[n - 1].d -= prevStep;
            if (this.goodState !== null && this.goodState.t === prevT) {
              this.goodState.d -= prevStep;
            }
          }
        }
      }
      this.quietCount++;
      if (this.quietCount >= CHIP_STILL_COUNT) {
        this.moving = false;
        this.quietCount = 0;
      }
    } else if (!this.armedForFastExit() && this.recentRun && this.fastExitQuiet()) {
      // No longer running fast (disarmed) but was recently: a quiet window
      // is a stop even without two in a row (a flickering drain never
      // manages consecutive ones). Walks and pure stillness never arm the
      // fast path, and chirpy phones use the chip branch above instead.
      this.moving = false;
      this.quietCount = 0;
    } else if ((w.span >= 2 && w.span < WIN_EXIT_SPAN_SEC && w.net < WIN_STILL_NET_M) ||
        (w.span >= WIN_EXIT_SPAN_SEC && w.rate < WIN_EXIT_RATE_MPS) ||
        (w.span >= WIN_EXIT_ASSIST_SEC && w.span < WIN_EXIT_SPAN_SEC &&
          this.prevSpeed !== null && this.prevSpeed < WIN_EXIT_ASSIST_MPS &&
          this.currentSpeed < WIN_EXIT_ASSIST_MPS)) {
      this.quietCount = 0;
      this.moving = false;
    } else {
      // A cleanly-moving fix resets the count; ambiguous jitter holds it,
      // so a flickering drain still exits promptly (and stays frozen).
      var rs = this.subWindow(FAST_EXIT_SPAN_SEC);
      if (rs !== null && rs.span >= FAST_ENTRY_SPAN_SEC &&
          rs.net >= FAST_ENTRY_NET_M && rs.ratio < FAST_ENTRY_RATIO) {
        this.quietCount = 0;
      }
    }
  } else {
    // The fast entry only fires once the ledger has shown running pace
    // (recentRun): walks and pure stillness keep the 30 s window's rules,
    // which decide them correctly. The 30 s rules enter directly (no
    // probation); only the fast trigger is provisional.
    var s6 = this.recentRun ? this.subWindow(6) : null;
    if (s6 !== null && s6.span >= FAST_ENTRY_SPAN_SEC &&
        s6.net >= FAST_ENTRY_NET_M && s6.ratio < WIN_RATIO_ENTRY) {
      this.enterMoving();
    } else if ((w.span >= WIN_ENTRY_SPAN_SEC && w.span < WIN_FULL_SPAN_SEC &&
        w.net >= WIN_ENTRY_NET_M && w.rate >= WIN_ENTRY_RATE_MPS &&
        (w.span < 10 || w.ratio < WIN_RATIO_ENTRY)) ||
      (w.span >= WIN_FULL_SPAN_SEC && w.net >= WIN_FULL_ENTRY_NET_M &&
        w.ratio < WIN_RATIO_MOVE)) {
      // A post-exit re-entry sees a window still full of pre-stop running,
      // so it goes through probation like a fast entry: a false restart is
      // confirmed or clawed back instead of accruing phantom ground.
      // (The 120 s walk entry below stays direct: walks never arm the fast
      // exit, so this guard never trips for them.)
      this.moving = true;
    } else if (!this.recentRun) {
      // Walk-speed entry for phones without a usable chip: the trailing
      // 120 s netted far enough to only be sustained travel (see WIN_LONG_*).
      // Gated on never having shown running pace, so run stops/restarts --
      // whose 60 s window still holds running history -- never reach it.
      var longW = this.subWindow(WIN_LONG_SEC);
      if (longW !== null && longW.span >= WIN_LONG_MIN_SPAN_SEC &&
          longW.net >= WIN_LONG_ENTRY_NET_M) {
        this.moving = true;
      }
    }
  }
  if (wasMoving && !this.moving && this.win.length > 0 && !this.justReverted) {
    this.stillSince = this.win[this.win.length - 1].t;
  }
  this.justReverted = false;
};

/**
 * Net displacement, rate and straightness over the trailing `sec` seconds
 * of accepted raw fixes. Null until the window spans 2 s.
 * @returns {{span:number, net:number, rate:number, ratio:number}|null}
 */
PaceCalculator.prototype.subWindow = function (sec) {
  if (this.win.length < 2) {
    return null;
  }
  var endT = this.win[this.win.length - 1].t;
  var i = this.win.length - 1;
  while (i > 0 && this.win[i - 1].t >= endT - sec * 1000) {
    i--;
  }
  var first = this.win[i];
  var last = this.win[this.win.length - 1];
  var span = (last.t - first.t) / 1000;
  if (span < 2) {
    return null;
  }
  var net = haversineDistance(first.lat, first.lng, last.lat, last.lng);
  var path = 0;
  for (var j = i + 1; j < this.win.length; j++) {
    path += haversineDistance(this.win[j - 1].lat, this.win[j - 1].lng,
      this.win[j].lat, this.win[j].lng);
  }
  return {
    span: span,
    net: net,
    rate: net / span,
    ratio: net > 0.01 ? path / net : 999
  };
};

/**
 * Distance rate over the trailing `sec` seconds of the ledger samples.
 * @param {number} sec window length in seconds
 * @param {number} minSpan minimum window span in seconds, else 0
 * @returns {number} m/s, or 0 when the ledger is too short
 */
PaceCalculator.prototype.ledgerRate = function (sec, minSpan) {
  if (this.paceHist.length < 2) {
    return 0;
  }
  var last = this.paceHist[this.paceHist.length - 1];
  var cutoff = last.t - sec * 1000;
  var first = null;
  for (var i = this.paceHist.length - 1; i >= 0; i--) {
    if (this.paceHist[i].t < cutoff) {
      break;
    }
    first = this.paceHist[i];
  }
  if (first === null) {
    return 0;
  }
  var span = (last.t - first.t) / 1000;
  if (span < minSpan) {
    return 0;
  }
  return (last.d - first.d) / span;
};

/**
 * Whether the fast stop exit may run: the runner was RUNNING, so a quiet
 * short window means a stop, not a walk. The distance ledger rate over the
 * trailing ARM_SPAN_SEC separates them (a 1.1 m/s walk reads ~1.1,
 * running ~3.3). Needs ARM_MIN_SPAN_SEC of ledger first.
 * @returns {boolean}
 */
PaceCalculator.prototype.armedForFastExit = function () {
  return this.ledgerRate(ARM_SPAN_SEC, ARM_MIN_SPAN_SEC) >= ARM_LEDGER_RATE_MPS;
};

/**
 * The fast stop exit on the trailing 8 s: a small net (stood still) or a high
 * path/net ratio (city wander meanders; genuine running reads ~1-2).
 * @returns {boolean}
 */
PaceCalculator.prototype.fastExitQuiet = function () {
  var s = this.subWindow(8);
  return s !== null && s.span >= FAST_EXIT_SPAN_SEC &&
    (s.net < FAST_EXIT_NET_M || s.ratio > FAST_EXIT_RATIO);
};

PaceCalculator.prototype.enterMoving = function () {
  this.moving = true;
  this.probation = PROBATION_SEC;
  this.entryDist = this.totalDistance;
  this.entryTime = this.win.length > 0 ? this.win[this.win.length - 1].t : 0;
};

/**
 * Credit the ground covered during a confirmed entry delay: the 15 s
 * window's net minus what the ledger already counted over it. Restarts
 * otherwise lose the delay's distance (the filter ramps up from still),
 * while a false entry confirms so rarely -- and then with a net barely
 * above the bar -- that the capped credit costs it nothing.
 * @param {{span:number, net:number}} c the confirming 15 s window
 */
PaceCalculator.prototype.creditEntry = function (c) {
  var endT = this.lastTimestamp;
  var first = null;
  for (var i = this.paceHist.length - 1; i >= 0; i--) {
    if (this.paceHist[i].t < endT - 15 * 1000) {
      break;
    }
    first = this.paceHist[i];
  }
  if (first === null) {
    return;
  }
  var credit = c.net - (this.totalDistance - first.d);
  if (credit > CREDIT_CAP_M) {
    credit = CREDIT_CAP_M;
  }
  if (credit > 0) {
    this.totalDistance += credit;
    // The ledger's tail now sits credit low: lift it so pace and the
    // ledger rate stay consistent with the total.
    for (var j = 0; j < this.paceHist.length; j++) {
      if (this.paceHist[j].t >= first.t) {
        this.paceHist[j].d += credit;
      }
    }
    if (this.goodState !== null && this.goodState.t >= first.t) {
      this.goodState.d += credit;
    }
  }
};

/**
 * Revert a provisional entry: back to still, and claw back the meters that
 * accrued meanwhile (plus the ledger samples, so pace and the ledger rate
 * stay consistent). A false entry in city stillness thus costs no distance.
 */
PaceCalculator.prototype.revertEntry = function () {
  this.moving = false;
  this.probation = 0;
  // A revert corrects a false entry: the run was still all along, so the
  // still-since stamp keeps pointing at the original exit (the updateMoving
  // tail must not refresh it -- see justReverted).
  this.justReverted = true;
  var claw = this.totalDistance - this.entryDist;
  if (claw > 0) {
    this.totalDistance -= claw;
    for (var i = 0; i < this.paceHist.length; i++) {
      if (this.paceHist[i].t >= this.entryTime) {
        this.paceHist[i].d -= claw;
      }
    }
    if (this.goodState !== null && this.goodState.t >= this.entryTime) {
      this.goodState.d -= claw;
    }
  }
  this.entryDist = 0;
  this.entryTime = 0;
};

/**
 * Net displacement, rate and straightness over the trailing WIN_SEC of
 * accepted raw fixes. Null until the window spans 2 s.
 * @returns {{span:number, net:number, rate:number, ratio:number}|null}
 */
PaceCalculator.prototype.windowStats = function () {
  return this.subWindow(WIN_SEC);
};

/**
 * Whether the runner counts as moving (hysteresis state). The watch's
 * auto-pause and the distance gate read this, not an instant speed.
 */
PaceCalculator.prototype.isMoving = function () {
  return this.moving;
};

/**
 * Record a rejected fix. Most rejections are one-off glitches, but when
 * REANCHOR_COUNT consecutive rejects agree with each other (each within
 * 20 m + 12.5 m/s*dt of the previous rejected one), the runner is really
 * at the new spot -- multipath ended, GPS re-acquired across town -- so
 * restart the stretch at the latest rejected fix. The jump itself is never
 * counted: when the anchor is reachable from the last accepted fix the
 * re-anchor is treated like any gap crossing (the straight line is
 * counted), otherwise the stretch restarts at 0 for the gap. While moving
 * the anchor counts like any gap crossing (the reachable straight line);
 * standing still counts nothing (a stationary jump is multipath).
 * @returns {boolean} true when the fix re-anchored the stretch (accepted)
 */
PaceCalculator.prototype.noteRejected = function (location) {
  var prev = this.rejected.length > 0
    ? this.rejected[this.rejected.length - 1] : null;
  if (prev) {
    var dt = (location.timestamp - prev.timestamp) / 1000;
    if (dt > 0 && haversineDistance(prev.lat, prev.lng, location.lat,
        location.lng) <= REANCHOR_AGREE_M + REANCHOR_AGREE_RATE_MPS * dt) {
      this.rejected.push(location);
    } else {
      this.rejected = [location];
    }
  } else {
    this.rejected = [location];
  }
  if (this.rejected.length < REANCHOR_COUNT) {
    return false;
  }
  var anchor = this.rejected[this.rejected.length - 1];
  this.rejected = [];
  this.stillCount = 0;
  var gapDt = 0;
  var gapDist = 0;
  if (this.locations.length > 0) {
    var last = this.locations[this.locations.length - 1];
    gapDt = (anchor.timestamp - last.timestamp) / 1000;
    gapDist = haversineDistance(last.rawLat, last.rawLng, anchor.lat, anchor.lng);
  }
  var reachable = gapDt > 0 && gapDist <= MAX_SPEED_MPS * gapDt;
  // The stretch teleported; the runner most likely kept doing what they
  // were doing (the rejects are GPS garbage, not stillness), so the moving
  // state carries over instead of dropping. The speed ledger and the fresh
  // filter seed from the last good (non-gap) fix: a gap fix's own speed may
  // be yanked by the jump, but the fix before it is clean. (A stopped
  // runner was already reading still with ~0 speed, which carries over.)
  var wasMoving = this.moving;
  var ref = this.goodState;
  var refSpeed = (ref !== null && !this.chipActive) ? ref.speed : null;
  // Cruising pace before the teleport (minute up to the last good fix): the
  // reported pace holds this until the window refills. Computed before the
  // stretch restarts below (which clears the ledger samples).
  var hold = this.cruisePaceBefore(ref);
  this.startStretch(anchor, 0);
  this.moving = wasMoving;
  if (refSpeed !== null) {
    this.fixSpeed = refSpeed;
  }
  // Seed the fresh filter's velocity: the runner kept their speed through
  // the teleport, so the first post-anchor fixes read full rate at once
  // instead of snapping to one noisy displacement and freezing there.
  // Direction comes from the last good fix to the anchor.
  if (ref !== null && refSpeed !== null && refSpeed > STILL_SPEED_MPS) {
    var dxM = (anchor.lng - ref.lng) * this.kalman.mPerDegLng;
    var dyM = (anchor.lat - ref.lat) * M_PER_DEG;
    var lenM = Math.sqrt(dxM * dxM + dyM * dyM);
    if (lenM > 1) {
      this.kalman.east.v = refSpeed * dxM / lenM;
      this.kalman.north.v = refSpeed * dyM / lenM;
      this.kalman.east.Pvv = 4;
      this.kalman.north.Pvv = 4;
    }
  }
  if (wasMoving && reachable && gapDt > GAP_SEC) {
    // A gap like any other while moving: the runner covered this ground
    // while the fixes were unusable. Standing still covers nothing, so a
    // stationary jump (multipath while stopped) counts nothing here.
    // (The jump itself -- the rejected fixes' displacement beyond this
    // line -- is never counted.)
    this.totalDistance += gapDist;
    anchor.distance = gapDist;
  }
  if (hold > 0) {
    this.holdPace = hold;
    this.holdUntil = anchor.timestamp + HOLD_AFTER_ANCHOR_SEC * 1000;
  }
  this.pushWindow(anchor.timestamp, anchor.lat, anchor.lng);
  this.pushPaceSample(anchor.timestamp);
  return this.keep(anchor, anchor.lat, anchor.lng);
};

/**
 * Cruising pace over the minute up to the last good fix, from the distance
 * ledger. Used to hold the reported pace across a re-anchor. 0 when the
 * history is too short or holds no distance (e.g. standing still).
 */
PaceCalculator.prototype.cruisePaceBefore = function (ref) {
  if (ref === null) {
    return 0;
  }
  var end = null;
  var start = null;
  for (var i = this.paceHist.length - 1; i >= 0; i--) {
    var s = this.paceHist[i];
    if (s.t > ref.t) {
      continue;
    }
    if (end === null) {
      end = s;
    }
    if (ref.t - s.t > HOLD_BASELINE_SEC * 1000) {
      break;
    }
    start = s;
  }
  if (end === null || start === null) {
    return 0;
  }
  var dt = (end.t - start.t) / 1000;
  var dd = end.d - start.d;
  if (dt < HOLD_MIN_SPAN_SEC || dd <= 0) {
    return 0;
  }
  return 1000 * dt / dd;
};

/**
 * Pick up after a pause: the next fix starts a fresh stretch, so ground
 * covered while paused isn't counted. Distance and the run clock are kept.
 */
PaceCalculator.prototype.resumeAfterPause = function () {
  this.locations = []; // the next fix starts a fresh stretch
  this.currentSpeed = 0;
  this.moving = false;
  this.stillCount = 0;
  this.quietCount = 0;
  this.prevSpeed = null;
  this.probation = 0;
  this.entryDist = 0;
  this.entryTime = 0;
  this.chipActive = false;
  this.win = [];
  this.paceHist = [];
  this.rejected = [];
  this.goodState = null;
  this.holdPace = 0;
  this.holdUntil = 0;
};

/**
 * Calculate current pace (seconds per kilometer). Chip phones read the
 * smoothed Doppler speed; positions-only phones read distance over a short
 * window -- the filter lags corners (pace is 1/speed, so every corner dip
 * biases the mean slow), while the distance ledger stays nearly unbiased.
 * @returns {number} Pace in seconds/km, or 0 if insufficient data / stopped
 */
PaceCalculator.prototype.getCurrentPace = function () {
  // Need at least one post-init fix for a velocity estimate.
  if (this.locations.length < 2) {
    return 0;
  }
  var pace = 0;
  if (this.chipActive) {
    if (this.currentSpeed <= 0) {
      return 0;
    }
    // Pace = seconds per kilometer = 1000 / (meters per second).
    pace = 1000 / this.currentSpeed;
  } else if (this.holdPace > 0 && this.lastTimestamp <= this.holdUntil) {
    // Fresh off a re-anchor: the window is empty and the GPS is chaos, so
    // report the pre-teleport cruising pace until live data refills it.
    pace = this.holdPace;
  } else {
    pace = this.windowPace();
    if (pace <= 0) {
      return 0;
    }
  }

  // Clamp to reasonable values
  if (pace < 120) pace = 120;  // Faster than 2:00/km is probably GPS error
  if (pace > 1200) pace = 1200; // Slower than 20:00/km is walking/stopped

  return Math.round(pace);
};

/**
 * Pace from the distance ledger over the trailing window: unbiased through
 * corners, responsive within ~PACE_WIN_SEC of a pace change. Reads the
 * trailing PACE_WIN_SEC of ledger samples (the history is retained longer
 * for the post-re-anchor hold baseline).
 * @returns {number} seconds/km, or 0 when the window holds no distance yet
 */
PaceCalculator.prototype.windowPace = function () {
  if (this.paceHist.length < 2) {
    return 0;
  }
  var last = this.paceHist[this.paceHist.length - 1];
  var first = this.paceHist[0];
  for (var i = this.paceHist.length - 2; i >= 0; i--) {
    if (last.t - this.paceHist[i].t > (PACE_WIN_SEC + 2) * 1000) {
      break;
    }
    first = this.paceHist[i];
  }
  var dt = (last.t - first.t) / 1000;
  var dd = last.d - first.d;
  if (dt < 3 || dd <= 0) {
    return 0;
  }
  return 1000 * dt / dd;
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

