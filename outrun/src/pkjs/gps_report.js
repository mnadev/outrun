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
 * @param {PaceCalculator} calculator
 * @param {Object} location {lat, lng, accuracy, timestamp}
 * @param {number} moveThresholdMps speed below which the runner counts as stopped
 * @param {function(Object)} [onAccepted] called with the (smoothed) fix if used
 * @returns {{pace: number, moving: boolean}|null} null: send nothing
 */
function reportForFix(calculator, location, moveThresholdMps, onAccepted) {
  if (!calculator.addLocation(location)) {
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
    moving: calculator.getCurrentSpeed() >= moveThresholdMps
  };
}

module.exports = {
  reportForFix: reportForFix
};
