/**
 * plan_sync.js - Send the preset plans to the watch, reliably.
 *
 * One message per plan, in order (the first carries the total, which clears
 * the watch's store). A plan the watch didn't take is retried a few times,
 * then skipped so the rest still arrive; the watch asks again
 * (CMD_REQUEST_PLANS) when its plans menu finds the store incomplete. One
 * sync runs at a time: a request during a sync runs it once more afterwards.
 */

var PLAN_ATTEMPTS = 3;
var RETRY_DELAY_MS = 1000;

function wait(ms) {
  return new Promise(function (resolve) {
    setTimeout(resolve, ms);
  });
}

/**
 * @param {function(number, Object, number): Promise} sendPlan sends one plan
 *   (index, plan, total), resolving once the watch acknowledged it
 * @param {function(): Object[]} getPlans the plans to send
 * @param {function(number): Promise} [delay] waits between attempts
 */
function PlanSync(sendPlan, getPlans, delay) {
  this.sendPlan = sendPlan;
  this.getPlans = getPlans;
  this.delay = delay || wait;
  this.running = null; // the sync in flight, if any
  this.again = false;
}

/**
 * Send every plan. Never rejects.
 * @returns {Promise<number[]>} indexes of the plans the watch never took
 */
PlanSync.prototype.sync = function () {
  var self = this;
  if (self.running) {
    self.again = true;
    return self.running;
  }
  self.running = self.sendAll().then(function (failed) {
    self.running = null;
    if (self.again) {
      self.again = false;
      return self.sync();
    }
    return failed;
  });
  return self.running;
};

PlanSync.prototype.sendAll = function () {
  var self = this;
  var plans = self.getPlans();
  var failed = [];
  var chain = Promise.resolve();
  plans.forEach(function (plan, index) {
    chain = chain.then(function () {
      return self.sendWithRetry(index, plan, plans.length, PLAN_ATTEMPTS)
        .catch(function (err) {
          console.log('Plan not delivered: ' + plan.name + ' (' + err + ')');
          failed.push(index);
        });
    });
  });
  return chain.then(function () {
    return failed;
  });
};

PlanSync.prototype.sendWithRetry = function (index, plan, total, attempts) {
  var self = this;
  return self.sendPlan(index, plan, total).catch(function (err) {
    if (attempts <= 1) {
      throw err;
    }
    return self.delay(RETRY_DELAY_MS).then(function () {
      return self.sendWithRetry(index, plan, total, attempts - 1);
    });
  });
};

module.exports = {
  PlanSync: PlanSync,
  PLAN_ATTEMPTS: PLAN_ATTEMPTS,
  RETRY_DELAY_MS: RETRY_DELAY_MS
};
