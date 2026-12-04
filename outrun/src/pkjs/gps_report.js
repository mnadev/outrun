/**
 * gps_report.js - What to tell the watch after a GPS fix.
 *
 * The watch auto-pauses a run after a few seconds of "not moving", so the phone
 * may only say "not moving" when it measured the runner standing still. A fix
 * it rejected (inaccurate, a glitch) or the very first fix (no velocity yet)
 * says nothing about movement, so nothing is reported for it.
 */

/**
 * Feed a fix to the calculator and decide what to report.
 *
 * Whether the runner is moving comes from the calculator's hysteresis
 * state (raw chip readings, or net displacement over a trailing window
 * positions-only), not from an instant speed comparison: a single noisy
 * sample must not flip the watch's auto-pause. moveThresholdMps is kept
 * for call-site compatibility but no longer decides movement.
 * @param {PaceCalculator} calculator
 * @param {Object} location {lat, lng, accuracy, timestamp}
 * @param {number} moveThresholdMps (unused; movement is the hysteresis state)
 * @param {function(Object)} [onAccepted] called with the (smoothed) fix if used
 * @returns {{pace: number, moving: boolean}|null} null: send nothing
 */
function reportForFix(calculator, location, moveThresholdMps, onAccepted) {
  if (!calculator.addLocation(location)) {
    // Too scattered to place, but its Doppler speed may still be good: keep
    // the watch's pace and movement live without adding it to the track.
    if (calculator.useSpeedOnly(location) && calculator.hasSpeed()) {
      return {
        pace: calculator.getCurrentPace(),
        moving: calculator.isMoving()
      };
    }
    return null;
  }
  if (onAccepted) {
    onAccepted(location);
  }
  if (!calculator.hasSpeed()) {
    return null;
  }
  return {
    pace: calculator.getCurrentPace(),
    moving: calculator.isMoving()
  };
}

/**
 * Build a calculator fix from a geolocation Position.
 * The Pebble phone app's geolocation shim sends NO timestamp (its success
 * callbacks carry only coords), so the fix time falls back to nowMs unless
 * the position carries a finite timestamp of its own. Speed is kept only when
 * it is a real measurement (finite and >= 0): iOS reports -1 and Android
 * null when the fix has none. Accuracy and lat/lng are copied as given;
 * validation happens in the calculator.
 * @param {Object} position geolocation Position ({coords, timestamp?})
 * @param {number} nowMs fallback timestamp (Date.now() at the fix)
 * @returns {Object} {lat, lng, accuracy, speed, timestamp} (speed null: unknown)
 */
function fixFromPosition(position, nowMs) {
  var coords = (position && position.coords) || {};
  var ts = position ? position.timestamp : undefined;
  var rawSpeed = coords.speed;
  return {
    lat: coords.latitude,
    lng: coords.longitude,
    accuracy: coords.accuracy,
    speed: (typeof rawSpeed === 'number' && isFinite(rawSpeed) && rawSpeed >= 0)
      ? rawSpeed : null,
    timestamp: (typeof ts === 'number' && isFinite(ts)) ? ts : nowMs
  };
}

module.exports = {
  reportForFix: reportForFix,
  fixFromPosition: fixFromPosition
};
