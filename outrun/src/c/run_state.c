/**
 * run_state.c - Run state machine implementation.
 *
 * The wall clock comes from the active WatchInterface, so this module has
 * no SDK dependency and is fully host-testable by injecting a mock watch.
 */

#include "run_state.h"
#include "watch_interface.h"

static RunState s_state = RUN_IDLE;
static RunStats s_stats;
static uint32_t s_last_now;

void run_state_init(void) {
  s_state = RUN_IDLE;
  s_stats.elapsed_seconds = 0;
  s_stats.distance_meters = 0;
  s_stats.avg_pace_sec_per_km = 0;
  s_stats.avg_hr_bpm = 0;
  s_stats.escaped = false;
  s_last_now = 0;
}

void run_state_deinit(void) {
  // Nothing to clean up
}

// Add the time since the last tick to elapsed. Wall-clock jumps (manual
// change, DST, phone sync) must not jump elapsed, so a step is clamped to
// what a 1 Hz tick can plausibly see.
static void fold_elapsed(void) {
  uint32_t now = watch_now_seconds();
  int32_t delta = (int32_t)(now - s_last_now);
  s_stats.elapsed_seconds += (delta < 0 || delta > 60) ? 1 : (uint32_t)delta;
  s_last_now = now;
}

bool run_state_start(void) {
  if (s_state == RUN_IDLE) {
    s_state = RUN_ACTIVE;
    s_stats.elapsed_seconds = 0;
    s_stats.distance_meters = 0;
    s_stats.avg_pace_sec_per_km = 0;
    s_stats.avg_hr_bpm = 0;
    s_stats.escaped = false;
    s_last_now = watch_now_seconds();
    return true;
  }
  return false;
}

bool run_state_pause(void) {
  if (s_state == RUN_ACTIVE) {
    fold_elapsed(); // keep the slice since the last tick
    s_state = RUN_PAUSED;
    return true;
  }
  return false;
}

bool run_state_resume(void) {
  if (s_state == RUN_PAUSED) {
    // Re-baseline without adding: paused time must not count.
    s_last_now = watch_now_seconds();
    s_state = RUN_ACTIVE;
    return true;
  }
  return false;
}

bool run_state_stop(void) {
  if (s_state == RUN_ACTIVE || s_state == RUN_PAUSED) {
    if (s_state == RUN_ACTIVE) {
      fold_elapsed(); // like pause: keep the slice since the last tick
    }
    s_state = RUN_COMPLETE;
    return true;
  }
  return false;
}

void run_state_reset(void) {
  s_state = RUN_IDLE;
  s_stats.elapsed_seconds = 0;
  s_stats.distance_meters = 0;
  s_stats.avg_pace_sec_per_km = 0;
  s_stats.avg_hr_bpm = 0;
  s_stats.escaped = false;
  s_last_now = 0;
}

RunState run_state_get(void) { return s_state; }

const RunStats *run_state_get_stats(void) { return &s_stats; }

void run_state_tick(void) {
  if (s_state == RUN_ACTIVE) {
    fold_elapsed();

    if (s_stats.distance_meters > 0) {
      s_stats.avg_pace_sec_per_km =
          (s_stats.elapsed_seconds * 1000) / s_stats.distance_meters;
    }
  }
}

void run_state_add_distance(uint32_t meters) {
  s_stats.distance_meters += meters;
}

void run_state_set_distance(uint32_t meters) { s_stats.distance_meters = meters; }

void run_state_set_avg_hr(uint32_t bpm) { s_stats.avg_hr_bpm = bpm; }
