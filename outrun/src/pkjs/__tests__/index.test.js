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
