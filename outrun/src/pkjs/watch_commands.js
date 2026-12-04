/**
 * watch_commands.js - Handle incoming AppMessage payloads from the watch
 */

var Commands = {
  START: 1,
  STOP: 2,
  PAUSE: 3,
  RESUME: 4,
  REQUEST_PLANS: 5
};

// Raw AppMessage keys, matching comm.c KEY_* and index.js Keys. The C app
// deliberately uses raw integer keys 0..18 on both sides (bypassing the SDK's
// MESSAGE_KEY_* which are based at 10000), so a watch->phone message arrives
// keyed by these integers (e.g. e.payload[3]) -- NOT by name (e.payload.COMMAND
// would be undefined). Read the integer key; the name is also accepted for
// forward-compatibility and tests.
var MessageKeys = {
  TARGET_PACE: 1,
  COMMAND: 3,
  RUN_SUMMARY: 17
};

// The watch's record of the run, sent with STOP (run_summary.c). Little-endian;
// later versions only append, so unknown trailing bytes are ignored.
var RUN_SUMMARY_MIN_BYTES = 18;
// v2 appends seconds in heart-rate zones Z1..Z5, v3 the average cadence.
var RUN_SUMMARY_V2_BYTES = 28;
var RUN_SUMMARY_V3_BYTES = 29;

function u16(b, i) {
  return b[i] | (b[i + 1] << 8);
}

function u32(b, i) {
  return (u16(b, i) + u16(b, i + 2) * 65536);
}

/**
 * Decode the watch's run record, or null when it's missing or unreadable
 * (an older watch build, a lost message): the phone then uses its own numbers.
 * @param {number[]} bytes
 * @returns {Object|null}
 */
function parseRunSummary(bytes) {
  if (!bytes || typeof bytes.length !== 'number' ||
      bytes.length < RUN_SUMMARY_MIN_BYTES || bytes[0] < 1) {
    return null;
  }
  var flags = bytes[15];
  return {
    version: bytes[0],
    elapsedSec: u32(bytes, 1),
    distanceM: u32(bytes, 5),
    targetPace: u16(bytes, 9),
    avgHr: bytes[11],
    catches: bytes[12],
    closestCallM: u16(bytes, 13),
    chased: (flags & 1) !== 0,
    planned: (flags & 2) !== 0,
    planCompleted: (flags & 4) !== 0,
    planIndex: bytes[16] === 0xFF ? null : bytes[16],
    finalLeadM: bytes[17],
    zoneSec: bytes[0] >= 2 && bytes.length >= RUN_SUMMARY_V2_BYTES
      ? [u16(bytes, 18), u16(bytes, 20), u16(bytes, 22), u16(bytes, 24), u16(bytes, 26)]
      : null,
    avgCadence: bytes[0] >= 3 && bytes.length >= RUN_SUMMARY_V3_BYTES && bytes[28] > 0
      ? bytes[28] : null
  };
}

function readKey(payload, numericKey, name) {
  if (payload[numericKey] !== undefined) {
    return payload[numericKey];
  }
  if (payload[name] !== undefined) {
    return payload[name];
  }
  return undefined;
}

function applyWatchPayload(payload, handlers) {
  if (!payload) {
    return;
  }

  var command = readKey(payload, MessageKeys.COMMAND, 'COMMAND');
  if (command !== undefined) {
    switch (command) {
      case Commands.START:
        handlers.startTracking();
        break;
      case Commands.STOP:
        handlers.stopTracking(parseRunSummary(
          readKey(payload, MessageKeys.RUN_SUMMARY, 'RUN_SUMMARY')));
        break;
      case Commands.PAUSE:
        handlers.pauseTracking();
        break;
      case Commands.RESUME:
        handlers.resumeTracking();
        break;
      case Commands.REQUEST_PLANS:
        if (handlers.requestPlans) {
          handlers.requestPlans();
        }
        break;
    }
  }

  var targetPace = readKey(payload, MessageKeys.TARGET_PACE, 'TARGET_PACE');
  if (targetPace !== undefined) {
    handlers.setTargetPace(targetPace);
  }
}

module.exports = {
  Commands: Commands,
  MessageKeys: MessageKeys,
  parseRunSummary: parseRunSummary,
  applyWatchPayload: applyWatchPayload
};
