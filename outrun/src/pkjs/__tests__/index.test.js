/**
 * index.test.js - GPS watch lifecycle and pause wiring.
 *
 * The entry point otherwise exports nothing; Jest loads it with faked
 * globals (Pebble, navigator) and drives the watch-command handlers plus
 * the startWatch/stopWatch helpers through the exported __test__ hooks.
 */

// Fakes must exist before index.js loads (it registers Pebble handlers).
global.Pebble = {
  addEventListener: jest.fn(),
  sendAppMessage: jest.fn(),
  getActiveWatchInfo: jest.fn(() => undefined) // a phone, not the emulator
};

const index = require('../index');
const T = index.__test__;

function payload(command) {
  return { payload: { 3: command } }; // key 3 == COMMAND
}

beforeEach(() => {
  jest.useFakeTimers();
  delete global.navigator;
  Pebble.sendAppMessage.mockClear();
  // Leave any running tracking behind: stop via the STOP command path.
  T.handleAppMessage(payload(2)); // STOP
  jest.clearAllTimers();
});

afterEach(() => {
  jest.useRealTimers();
});

describe('GPS watch helpers', () => {
  test('startWatch uses real geolocation on a phone', () => {
    const watchPosition = jest.fn(() => 42);
    const clearWatch = jest.fn();
    global.navigator = { geolocation: { watchPosition, clearWatch } };
    T.startWatch();
    expect(watchPosition).toHaveBeenCalledTimes(1);
    expect(T.watchId()).toBe(42);
    T.stopWatch();
    expect(clearWatch).toHaveBeenCalledWith(42);
    expect(T.watchId()).toBeNull();
  });

  test('stopWatch without a watch is a no-op', () => {
    delete global.navigator;
    expect(() => T.stopWatch()).not.toThrow();
    expect(T.watchId()).toBeNull();
  });

  test('startWatch uses the debug simulator on the emulator', () => {
    // A navigator WITH geolocation, but the watch says qemu: the phone's
    // GPS is useless there, so the run uses the debug simulator instead.
    const watchPosition = jest.fn(() => 99);
    global.navigator = { geolocation: { watchPosition, clearWatch: jest.fn() } };
    Pebble.getActiveWatchInfo.mockReturnValueOnce({ model: 'qemu_basalt' });
    T.startWatch();
    expect(watchPosition).not.toHaveBeenCalled();
    T.stopWatch();
    expect(T.watchId()).toBeNull();
  });
});

describe('manual pause wiring', () => {
  function startPhoneTracking() {
    const watchPosition = jest.fn(() => 7);
    global.navigator = { geolocation: { watchPosition, clearWatch: jest.fn() } };
    T.handleAppMessage(payload(1)); // START
    return watchPosition;
  }

  test('manual PAUSE stops the watch, RESUME starts it again', () => {
    const watchPosition = startPhoneTracking();
    expect(watchPosition).toHaveBeenCalledTimes(1);
    expect(T.isTracking()).toBe(true);

    T.handleAppMessage(payload(3)); // PAUSE
    expect(T.isPaused()).toBe(true);
    expect(T.isTracking()).toBe(false);
    const clearWatch = global.navigator.geolocation.clearWatch;
    expect(clearWatch).toHaveBeenCalledTimes(1); // GPS watch stopped

    T.handleAppMessage(payload(4)); // RESUME
    expect(T.isPaused()).toBe(false);
    expect(T.isTracking()).toBe(true);
    expect(watchPosition).toHaveBeenCalledTimes(2); // GPS watch restarted
  });

  test('a second PAUSE/RESUME pair keeps working', () => {
    startPhoneTracking();
    T.handleAppMessage(payload(3));
    T.handleAppMessage(payload(4));
    expect(T.isTracking()).toBe(true);
    expect(T.isPaused()).toBe(false);
    T.handleAppMessage(payload(2)); // STOP
    expect(T.isTracking()).toBe(false);
  });

  test('the emulator debug simulator respects manual pause', () => {
    Pebble.getActiveWatchInfo.mockReturnValue({ model: 'qemu_basalt' });
    try {
      T.handleAppMessage(payload(1)); // START -> debug simulator ticks
      jest.advanceTimersByTime(3000);
      const sentWhileRunning = Pebble.sendAppMessage.mock.calls.length;
      expect(sentWhileRunning).toBeGreaterThan(0);

      T.handleAppMessage(payload(3)); // PAUSE: the simulator must go quiet
      jest.advanceTimersByTime(5000);
      expect(Pebble.sendAppMessage.mock.calls.length).toBe(sentWhileRunning);

      T.handleAppMessage(payload(4)); // RESUME: ticks again
      jest.advanceTimersByTime(3000);
      expect(Pebble.sendAppMessage.mock.calls.length).toBeGreaterThan(sentWhileRunning);
      T.handleAppMessage(payload(2)); // STOP
    } finally {
      Pebble.getActiveWatchInfo.mockReturnValue(undefined);
    }
  });
});

describe('duplicate watch protection', () => {
  function phoneGeolocation(firstId) {
    let nextId = firstId;
    return {
      watchPosition: jest.fn(() => nextId++),
      clearWatch: jest.fn()
    };
  }

  test('RESUME without PAUSE and a double RESUME leave exactly one active watch', () => {
    global.navigator = { geolocation: phoneGeolocation(7) };
    T.handleAppMessage(payload(4)); // RESUME while idle: starts tracking
    expect(T.isTracking()).toBe(true);
    T.handleAppMessage(payload(4)); // duplicate RESUME: must not start another
    expect(global.navigator.geolocation.watchPosition).toHaveBeenCalledTimes(1);
    expect(T.watchId()).toBe(7);
    T.handleAppMessage(payload(2)); // STOP clears it
    expect(global.navigator.geolocation.clearWatch).toHaveBeenCalledWith(7);
    expect(T.watchId()).toBeNull();
  });

  test('PAUSE -> RESUME clears the old watch and starts exactly one new one', () => {
    global.navigator = { geolocation: phoneGeolocation(11) };
    T.handleAppMessage(payload(1)); // START
    expect(global.navigator.geolocation.watchPosition).toHaveBeenCalledTimes(1);
    expect(T.watchId()).toBe(11);

    T.handleAppMessage(payload(3)); // PAUSE stops the GPS watch
    expect(global.navigator.geolocation.clearWatch).toHaveBeenCalledWith(11);
    expect(T.watchId()).toBeNull();

    T.handleAppMessage(payload(4)); // RESUME restarts it, twice for duplicates
    T.handleAppMessage(payload(4));
    expect(global.navigator.geolocation.watchPosition).toHaveBeenCalledTimes(2);
    expect(global.navigator.geolocation.clearWatch).toHaveBeenCalledTimes(1);
    expect(T.watchId()).toBe(12);
    T.handleAppMessage(payload(2)); // STOP
    expect(global.navigator.geolocation.clearWatch).toHaveBeenCalledTimes(2);
    expect(T.watchId()).toBeNull();
  });
});

describe('rival banner', () => {
  const GhostRacing = require('../ghost_racing');

  // Start a run with a 45 s ghost to race; with no navigator the debug
  // simulator drives the fixes, as on the emulator.
  function runAgainstShortGhost() {
    const points = [];
    for (let i = 0; i < 10; i++) {
      points.push({ lat: 40.7 + i * 0.0001, lng: -73.9, timestamp: i * 5000 });
    }
    GhostRacing.saveGhost('Last run', points, 45000, 100);
    T.handleAppMessage(payload(1)); // START: races the newest ghost
    expect(GhostRacing.isRacing()).toBe(true);
  }

  function sent() {
    return Pebble.sendAppMessage.mock.calls.map((c) => c[0]);
  }

  function ghostDoneShown() {
    return sent().some((m) => m[4] === 1 && m[6] === 'ghost done');
  }

  function bannerCleared() {
    return sent().some((m) => m[4] === 0);
  }

  // Run until the ghost finishes and its label goes to the watch.
  function runUntilGhostDone() {
    for (let s = 0; s < 90 && !ghostDoneShown(); s++) {
      jest.advanceTimersByTime(1000);
    }
    expect(ghostDoneShown()).toBe(true);
  }

  test('"ghost done" shows, then the banner clears after 10 s', () => {
    runAgainstShortGhost();
    runUntilGhostDone();
    expect(bannerCleared()).toBe(false);
    jest.advanceTimersByTime(9000);
    expect(bannerCleared()).toBe(false);
    jest.advanceTimersByTime(1000);
    expect(bannerCleared()).toBe(true);
  });

  test('stopping the run cancels the pending clear', () => {
    runAgainstShortGhost();
    runUntilGhostDone();
    T.handleAppMessage(payload(2)); // STOP clears the banner itself
    Pebble.sendAppMessage.mockClear();
    jest.advanceTimersByTime(10000);
    expect(sent()).toEqual([]);
  });

  test('segment names are capped for the watch', () => {
    T.sendSegmentAlert('x'.repeat(200), 'PR', 0);
    expect(sent()[0][5]).toBe('x'.repeat(31));
    expect(sent()[0][6]).toBe('PR');
  });
});

describe('phone GPS state', () => {
  function startPhoneTracking() {
    const watchPosition = jest.fn(() => 5);
    global.navigator = { geolocation: { watchPosition, clearWatch: jest.fn() } };
    T.handleAppMessage(payload(1)); // START with real geolocation
  }

  function gpsStates() {
    return Pebble.sendAppMessage.mock.calls.map((c) => c[0][18]).filter((v) => v !== undefined);
  }

  test('no fix: "searching" every 5 s', () => {
    startPhoneTracking();
    jest.advanceTimersByTime(4999);
    expect(gpsStates()).toEqual([]);
    jest.advanceTimersByTime(10001);
    expect(gpsStates()).toEqual([1, 1, 1]);
  });

  test('location permission denied says "off"', () => {
    startPhoneTracking();
    T.handleLocationError({ code: 1, message: 'denied' });
    jest.advanceTimersByTime(5000);
    expect(gpsStates()).toEqual([2]);
  });

  test('a manual pause stops it, and resume starts it again', () => {
    startPhoneTracking();
    T.handleAppMessage(payload(3)); // PAUSE
    jest.advanceTimersByTime(20000);
    expect(gpsStates()).toEqual([]);
    T.handleAppMessage(payload(4)); // RESUME
    jest.advanceTimersByTime(5000);
    expect(gpsStates()).toEqual([1]);
    T.handleAppMessage(payload(2)); // STOP
    jest.advanceTimersByTime(20000);
    expect(gpsStates()).toEqual([1]);
  });
});
