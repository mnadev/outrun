var WatchCommands = require('../watch_commands');

// Build a payload the way PebbleKit JS delivers a watch message that used a raw
// integer AppMessage key: the property is the integer (as a string key).
function makePayload(numericKey, value) {
  var payload = {};
  payload[numericKey] = value;
  return payload;
}

describe('watch_commands', function () {
  test('handles named COMMAND START key', function () {
    var started = false;
    WatchCommands.applyWatchPayload({ COMMAND: WatchCommands.Commands.START }, {
      startTracking: function () { started = true; },
      stopTracking: function () {},
      pauseTracking: function () {},
      resumeTracking: function () {},
      setTargetPace: function () {}
    });
    expect(started).toBe(true);
  });

  // The watch sends RAW integer keys (comm.c KEY_COMMAND = 3), and PebbleKit JS
  // delivers them under the integer property, not the name. This is what real
  // hardware actually sends, so it MUST be handled.
  test('handles raw numeric COMMAND key (key 3) from the watch', function () {
    var started = false;
    WatchCommands.applyWatchPayload(
      makePayload(WatchCommands.MessageKeys.COMMAND, WatchCommands.Commands.START),
      {
        startTracking: function () { started = true; },
        stopTracking: function () {},
        pauseTracking: function () {},
        resumeTracking: function () {},
        setTargetPace: function () {}
      });
    expect(started).toBe(true);
  });

  test('handles raw numeric TARGET_PACE key (key 1) from the watch', function () {
    var target = null;
    WatchCommands.applyWatchPayload(
      makePayload(WatchCommands.MessageKeys.TARGET_PACE, 240),
      {
        startTracking: function () {},
        stopTracking: function () {},
        pauseTracking: function () {},
        resumeTracking: function () {},
        setTargetPace: function (pace) { target = pace; }
      });
    expect(target).toBe(240);
  });

  test('handles named TARGET_PACE key', function () {
    var target = null;
    WatchCommands.applyWatchPayload({ TARGET_PACE: 285 }, {
      startTracking: function () {},
      stopTracking: function () {},
      pauseTracking: function () {},
      resumeTracking: function () {},
      setTargetPace: function (pace) { target = pace; }
    });
    expect(target).toBe(285);
  });

  test('pause and resume callbacks are invoked', function () {
    var paused = false;
    var resumed = false;

    WatchCommands.applyWatchPayload({ COMMAND: WatchCommands.Commands.PAUSE }, {
      startTracking: function () {},
      stopTracking: function () {},
      pauseTracking: function () { paused = true; },
      resumeTracking: function () {},
      setTargetPace: function () {}
    });
    expect(paused).toBe(true);

    WatchCommands.applyWatchPayload({ COMMAND: WatchCommands.Commands.RESUME }, {
      startTracking: function () {},
      stopTracking: function () {},
      pauseTracking: function () {},
      resumeTracking: function () { resumed = true; },
      setTargetPace: function () {}
    });
    expect(resumed).toBe(true);
  });
});

describe('stop while paused', function () {
  test('stopTracking clears paused state', function () {
    var isTracking = false;
    var isPaused = true;
    var watchId = 42;
    var cleared = false;

    function stopTracking() {
      if (!isTracking && !isPaused) return;
      isTracking = false;
      isPaused = false;
      if (watchId !== null) {
        cleared = true;
        watchId = null;
      }
    }

    stopTracking();
    expect(isPaused).toBe(false);
    expect(cleared).toBe(true);
    expect(watchId).toBeNull();
  });

  // The watch's run record (run_summary.c, v1, little-endian): 1:02:05 and
  // 10,250 m chasing 5:00/km, avg HR 151, caught twice, closest 3 m, a
  // completed plan in slot 2, finishing 42 m clear.
  var SUMMARY = [1, 0x8D, 0x0E, 0, 0, 0x0A, 0x28, 0, 0, 0x2C, 0x01, 151, 2,
    3, 0, 0x07, 2, 42];

  test('decodes the watch run summary', function () {
    expect(WatchCommands.parseRunSummary(SUMMARY)).toEqual({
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
      zoneSec: null,
      avgCadence: null
    });
  });

  test('a v2 summary adds seconds in heart-rate zones (test_run_summary.c)', function () {
    var v2 = SUMMARY.slice();
    v2[0] = 2;
    v2.push(0x3C, 0, 0x2C, 0x01, 0x08, 0x07, 0x84, 0x03, 0x41, 0);
    var s = WatchCommands.parseRunSummary(v2);
    expect(s.zoneSec).toEqual([60, 300, 1800, 900, 65]);
    expect(s.elapsedSec).toBe(3725);
  });

  test('a v3 summary adds the average cadence', function () {
    var v3 = SUMMARY.slice();
    v3[0] = 3;
    v3.push(0x3C, 0, 0x2C, 0x01, 0x08, 0x07, 0x84, 0x03, 0x41, 0, 172);
    var s = WatchCommands.parseRunSummary(v3);
    expect(s.avgCadence).toBe(172);
    expect(s.zoneSec[2]).toBe(1800);
  });

  test('a v2 summary cut short has no zones but the rest stands', function () {
    var cut = SUMMARY.slice();
    cut[0] = 2;
    var s = WatchCommands.parseRunSummary(cut);
    expect(s.zoneSec).toBeNull();
    expect(s.distanceM).toBe(10250);
  });

  test('a later summary version with extra bytes still decodes', function () {
    var longer = SUMMARY.slice();
    longer[0] = 2;
    longer.push(9, 9, 9);
    expect(WatchCommands.parseRunSummary(longer).distanceM).toBe(10250);
  });

  test('a missing, short or version-0 summary is null', function () {
    expect(WatchCommands.parseRunSummary(undefined)).toBeNull();
    expect(WatchCommands.parseRunSummary(SUMMARY.slice(0, 17))).toBeNull();
    var zero = SUMMARY.slice();
    zero[0] = 0;
    expect(WatchCommands.parseRunSummary(zero)).toBeNull();
  });

  test('no plan reads as planIndex null', function () {
    var quick = SUMMARY.slice();
    quick[15] = 1;
    quick[16] = 0xFF;
    var s = WatchCommands.parseRunSummary(quick);
    expect(s.planned).toBe(false);
    expect(s.planIndex).toBeNull();
  });

  function handlersRecording(log) {
    return {
      startTracking: function () { log.push('start'); },
      stopTracking: function (summary) { log.push(['stop', summary]); },
      pauseTracking: function () { log.push('pause'); },
      resumeTracking: function () { log.push('resume'); },
      requestPlans: function () { log.push('plans'); },
      setTargetPace: function () {}
    };
  }

  test('STOP hands over the summary sent with it (raw keys)', function () {
    var log = [];
    var payload = makePayload(WatchCommands.MessageKeys.COMMAND,
      WatchCommands.Commands.STOP);
    payload[WatchCommands.MessageKeys.RUN_SUMMARY] = SUMMARY;
    WatchCommands.applyWatchPayload(payload, handlersRecording(log));
    expect(log[0][0]).toBe('stop');
    expect(log[0][1].elapsedSec).toBe(3725);
  });

  test('STOP without a summary hands over null', function () {
    var log = [];
    WatchCommands.applyWatchPayload(
      makePayload(WatchCommands.MessageKeys.COMMAND, WatchCommands.Commands.STOP),
      handlersRecording(log));
    expect(log).toEqual([['stop', null]]);
  });

  test('REQUEST_PLANS asks for the plans', function () {
    var log = [];
    WatchCommands.applyWatchPayload(
      makePayload(WatchCommands.MessageKeys.COMMAND,
        WatchCommands.Commands.REQUEST_PLANS),
      handlersRecording(log));
    expect(log).toEqual(['plans']);
  });
});
