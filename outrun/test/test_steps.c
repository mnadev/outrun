/**
 * test_steps.c - The watch's pedometer: cadence, stride calibration and the
 * distance a gap's steps are worth.
 */

#include "../src/c/steps.h"
#include "unity/unity.h"

static Steps s;

void setUp(void) { steps_reset(&s); }
void tearDown(void) {}

// n seconds at spm steps a minute, from the day's count `day`.
static uint32_t run_for(int n, int per_sec, uint32_t day) {
  for (int i = 0; i < n; i++) {
    day += per_sec;
    steps_tick(&s, day);
  }
  return day;
}

void test_the_first_tick_only_rebases(void) {
  TEST_ASSERT_EQUAL_UINT16(0, steps_tick(&s, 5000)); // the day so far
  TEST_ASSERT_EQUAL_UINT16(3, steps_tick(&s, 5003));
  TEST_ASSERT_EQUAL_UINT32(3, s.total);
}

void test_cadence_over_the_last_ten_seconds(void) {
  steps_tick(&s, 1000);
  run_for(10, 3, 1000); // 180 spm
  TEST_ASSERT_EQUAL_UINT16(180, steps_cadence(&s));
  run_for(5, 0, 1030); // stopped for 5 s: half the window
  TEST_ASSERT_EQUAL_UINT16(90, steps_cadence(&s));
}

void test_batched_steps_still_add_up(void) {
  // PebbleOS may deliver a few seconds of steps at once.
  steps_tick(&s, 0);
  steps_tick(&s, 0);
  steps_tick(&s, 0);
  steps_tick(&s, 9); // three seconds' worth in one
  TEST_ASSERT_EQUAL_UINT32(9, s.total);
  TEST_ASSERT_EQUAL_UINT16(54, steps_cadence(&s)); // 9 in 10 s
}

void test_a_day_rollover_or_pause_rebases(void) {
  steps_tick(&s, 20000);
  TEST_ASSERT_EQUAL_UINT16(0, steps_tick(&s, 12)); // midnight
  TEST_ASSERT_EQUAL_UINT16(3, steps_tick(&s, 15));
  steps_rebase(&s); // a pause: steps taken meanwhile don't count
  TEST_ASSERT_EQUAL_UINT16(0, steps_tick(&s, 400));
  TEST_ASSERT_EQUAL_UINT32(3, s.total);
}

void test_stride_calibrates_from_good_gps(void) {
  TEST_ASSERT_EQUAL_UINT32(0, steps_mm(&s, 10)); // not calibrated
  for (int i = 0; i < 20; i++) {
    steps_calibrate(&s, 3, 3); // 3 steps, 3 m a second: a 1 m stride
  }
  TEST_ASSERT_EQUAL_UINT16(1000, s.stride_mm);
  for (int i = 0; i < 20; i++) {
    steps_calibrate(&s, 3, 4); // longer strides now: 1.33 m
  }
  TEST_ASSERT_EQUAL_UINT16(1083, s.stride_mm); // a quarter of the way
  TEST_ASSERT_EQUAL_UINT32(3249, steps_mm(&s, 3));
}

void test_an_unbelievable_stride_is_dropped(void) {
  for (int i = 0; i < 20; i++) {
    steps_calibrate(&s, 3, 30); // 10 m a step: a GPS jump, not a stride
  }
  TEST_ASSERT_EQUAL_UINT16(0, s.stride_mm);
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_the_first_tick_only_rebases);
  RUN_TEST(test_cadence_over_the_last_ten_seconds);
  RUN_TEST(test_batched_steps_still_add_up);
  RUN_TEST(test_a_day_rollover_or_pause_rebases);
  RUN_TEST(test_stride_calibrates_from_good_gps);
  RUN_TEST(test_an_unbelievable_stride_is_dropped);
  return UNITY_END();
}
