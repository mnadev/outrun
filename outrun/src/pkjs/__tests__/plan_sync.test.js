var PlanSync = require('../plan_sync').PlanSync;

var PLANS = [{ name: 'A' }, { name: 'B' }, { name: 'C' }];

// A watch that refuses some sends: refusals[name] = how many times.
function fakeWatch(refusals) {
  var log = [];
  var left = Object.assign({}, refusals || {});
  function sendPlan(index, plan, total) {
    log.push(plan.name + index + '/' + total);
    if (left[plan.name] > 0) {
      left[plan.name]--;
      return Promise.reject('busy');
    }
    return Promise.resolve();
  }
  return { log: log, sendPlan: sendPlan };
}

function noWait(waits) {
  return function (ms) {
    waits.push(ms);
    return Promise.resolve();
  };
}

beforeAll(function () {
  jest.spyOn(console, 'log').mockImplementation(function () {});
});

afterAll(function () {
  console.log.mockRestore();
});

describe('plan_sync', function () {
  test('sends every plan in order with the total', function () {
    var watch = fakeWatch();
    var sync = new PlanSync(watch.sendPlan, function () { return PLANS; }, noWait([]));
    return sync.sync().then(function (failed) {
      expect(failed).toEqual([]);
      expect(watch.log).toEqual(['A0/3', 'B1/3', 'C2/3']);
    });
  });

  test('a refused plan is retried a second later and the rest follow', function () {
    var watch = fakeWatch({ B: 2 });
    var waits = [];
    var sync = new PlanSync(watch.sendPlan, function () { return PLANS; }, noWait(waits));
    return sync.sync().then(function (failed) {
      expect(failed).toEqual([]);
      expect(watch.log).toEqual(['A0/3', 'B1/3', 'B1/3', 'B1/3', 'C2/3']);
      expect(waits).toEqual([1000, 1000]);
    });
  });

  test('a plan refused every time is skipped, not the ones after it', function () {
    var watch = fakeWatch({ B: 99 });
    var sync = new PlanSync(watch.sendPlan, function () { return PLANS; }, noWait([]));
    return sync.sync().then(function (failed) {
      expect(failed).toEqual([1]);
      expect(watch.log.filter(function (l) { return l === 'B1/3'; }).length).toBe(3);
      expect(watch.log[watch.log.length - 1]).toBe('C2/3');
    });
  });

  test('a request during a sync runs it once more afterwards, never alongside', function () {
    var watch = fakeWatch();
    var sync = new PlanSync(watch.sendPlan, function () { return PLANS; }, noWait([]));
    var first = sync.sync();
    sync.sync();
    sync.sync(); // coalesces with the one above
    return first.then(function () {
      expect(watch.log).toEqual(['A0/3', 'B1/3', 'C2/3', 'A0/3', 'B1/3', 'C2/3']);
    });
  });
});
