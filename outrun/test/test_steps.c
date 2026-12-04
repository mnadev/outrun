/**
 * test_steps.c - The watch's pedometer: cadence, stride calibration and the
 * distance a gap's steps are worth. PebbleOS counts steps in 5 s epochs, so
 * the day's count moves in batches, a batch every 5 s while running.
 */

#include "../src/c/steps.h"
#include "unity/unity.h"

static Steps s;

void setUp(void) { steps_reset(&s); }
void tearDown(void) {}

// n seconds of running at 180 steps a minute: a batch of 15 every 5 s, the
// first `phase` seconds in. Returns the day's count after.
static uint32_t run_batches(int n, int phase, uint32_t day) {
  for (int i = 0; i < n; i++) {
    if ((i + 5 - phase) % 5 == 4) {
      day += 15;
    }
    steps_tick(&s, day);
  }
  return day;
}

// n seconds of good GPS at 3 m a second with batches of 15 steps every 5 s,
// the first batch `phase` seconds in.
static void calibrate_batches(int n, int phase, uint32_t meters_per_sec) {
  for (int i = 0; i < n; i++) {
    steps_calibrate(&s, (i + 5 - phase) % 5 == 4 ? 15 : 0, meters_per_sec);
  }
}

void test_the_first_tick_only_rebases(void) {
  TEST_ASSERT_EQUAL_UINT16(0, steps_tick(&s, 5000)); // the day so far
  TEST_ASSERT_EQUAL_UINT16(15, steps_tick(&s, 5015));
  TEST_ASSERT_EQUAL_UINT32(15, s.total);
}

void test_cadence_over_one_batch(void) {
  uint32_t day = 1000;
  steps_tick(&s, day);
  for (int phase = 1; phase <= 5; phase++) {
    day = run_batches(5, phase, day);
    TEST_ASSERT_EQUAL_UINT16(180, steps_cadence(&s)); // one batch, wherever it fell
  }
  day = run_batches(20, 5, day); // the last batch on the last second
  TEST_ASSERT_EQUAL_UINT16(180, steps_cadence(&s));
  // Stopped: the cadence is gone 5 s after the last batch.
  for (int i = 0; i < 4; i++) {
    steps_tick(&s, day);
  }
  TEST_ASSERT_EQUAL_UINT16(180, steps_cadence(&s));
  steps_tick(&s, day);
  TEST_ASSERT_EQUAL_UINT16(0, steps_cadence(&s));
}

void test_batches_add_up(void) {
  steps_tick(&s, 0);
  run_batches(60, 3, 0);
  TEST_ASSERT_EQUAL_UINT32(180, s.total); // a minute at 180
}

void test_a_day_rollover_or_pause_rebases(void) {
  steps_tick(&s, 20000);
  TEST_ASSERT_EQUAL_UINT16(0, steps_tick(&s, 12)); // midnight
  TEST_ASSERT_EQUAL_UINT16(15, steps_tick(&s, 27));
  steps_rebase(&s); // a pause: steps taken meanwhile don't count
  TEST_ASSERT_EQUAL_UINT16(0, steps_tick(&s, 400));
  TEST_ASSERT_EQUAL_UINT32(15, s.total);
}

void test_a_jump_no_runner_could_step_rebases(void) {
  steps_tick(&s, 5000);
  TEST_ASSERT_EQUAL_UINT16(15, steps_tick(&s, 5015));
  // Health off: the count reads 0 (backwards: a rebase). Back on, the whole
  // day's count at once is no batch of steps either.
  TEST_ASSERT_EQUAL_UINT16(0, steps_tick(&s, 0));
  TEST_ASSERT_EQUAL_UINT16(0, steps_tick(&s, 5030));
  TEST_ASSERT_EQUAL_UINT16(15, steps_tick(&s, 5045));
  TEST_ASSERT_EQUAL_UINT32(30, s.total);
  // Three batches at a sprint in one late tick still count.
  TEST_ASSERT_EQUAL_UINT16(STEPS_MAX_TICK, steps_tick(&s, 5045 + STEPS_MAX_TICK));
}

void test_a_rebase_starts_the_cadence_over(void) {
  uint32_t day = 1000;
  steps_tick(&s, day);
  run_batches(5, 5, day);
  TEST_ASSERT_EQUAL_UINT16(180, steps_cadence(&s));
  steps_rebase(&s); // a pause: the cadence before it isn't the cadence now
  TEST_ASSERT_EQUAL_UINT16(0, steps_cadence(&s));
}

void test_a_stretch_runs_from_batch_to_batch(void) {
  // Calibration begins between batches, 2 s before the next: those seconds'
  // meters must not count against the steps (a 1 m stride, not 1.1 m).
  for (int phase = 1; phase <= 5; phase++) {
    steps_reset(&s);
    calibrate_batches(25, phase, 3); // 15 steps and 15 m every 5 s
    TEST_ASSERT_EQUAL_UINT16(1000, s.stride_mm);
  }
}

void test_stride_follows_a_quarter_of_the_way(void) {
  TEST_ASSERT_EQUAL_UINT32(0, steps_mm(&s, 10)); // not calibrated
  calibrate_batches(25, 5, 3);
  TEST_ASSERT_EQUAL_UINT16(1000, s.stride_mm);
  calibrate_batches(20, 5, 4); // longer strides now: 1.33 m
  TEST_ASSERT_EQUAL_UINT16(1083, s.stride_mm);
  TEST_ASSERT_EQUAL_UINT32(16245, steps_mm(&s, 15));
}

void test_an_unbelievable_stride_is_dropped(void) {
  calibrate_batches(25, 5, 30); // 10 m a step: a GPS jump, not a stride
  TEST_ASSERT_EQUAL_UINT16(0, s.stride_mm);
  calibrate_batches(20, 5, 3); // the next stretch is believed
  TEST_ASSERT_EQUAL_UINT16(1000, s.stride_mm);
}

void test_a_restart_drops_the_stretch_and_waits_for_a_batch(void) {
  calibrate_batches(15, 5, 6); // most of a stretch at 2 m a step
  steps_calibrate_restart(&s); // a GPS gap
  calibrate_batches(25, 3, 3);
  TEST_ASSERT_EQUAL_UINT16(1000, s.stride_mm); // nothing of the 2 m stretch
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_the_first_tick_only_rebases);
  RUN_TEST(test_cadence_over_one_batch);
  RUN_TEST(test_batches_add_up);
  RUN_TEST(test_a_day_rollover_or_pause_rebases);
  RUN_TEST(test_a_jump_no_runner_could_step_rebases);
  RUN_TEST(test_a_rebase_starts_the_cadence_over);
  RUN_TEST(test_a_stretch_runs_from_batch_to_batch);
  RUN_TEST(test_stride_follows_a_quarter_of_the_way);
  RUN_TEST(test_an_unbelievable_stride_is_dropped);
  RUN_TEST(test_a_restart_drops_the_stretch_and_waits_for_a_batch);
  return UNITY_END();
}
