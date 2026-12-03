/**
 * test_hr_filter.c - Unit tests for the portable raw-HR smoothing filter.
 */

#include "../src/c/hr_filter.h"
#include "unity/unity.h"

static HrFilter s_filter;

void setUp(void) { hr_filter_reset(&s_filter); }

void tearDown(void) {}

void test_empty_filter_reads_zero(void) {
  TEST_ASSERT_EQUAL_UINT8(0, hr_filter_current(&s_filter, 100));
}

void test_single_reading_is_reported(void) {
  hr_filter_add(&s_filter, 120, 100);
  TEST_ASSERT_EQUAL_UINT8(120, hr_filter_current(&s_filter, 100));
}

void test_two_readings_report_their_mean(void) {
  hr_filter_add(&s_filter, 100, 100);
  hr_filter_add(&s_filter, 120, 101);
  TEST_ASSERT_EQUAL_UINT8(110, hr_filter_current(&s_filter, 101));
}

void test_median_rejects_a_single_spike(void) {
  hr_filter_add(&s_filter, 120, 100);
  hr_filter_add(&s_filter, 121, 101);
  hr_filter_add(&s_filter, 200, 102);
  TEST_ASSERT_EQUAL_UINT8(121, hr_filter_current(&s_filter, 102));
}

void test_window_slides_to_newest_three(void) {
  hr_filter_add(&s_filter, 100, 100);
  hr_filter_add(&s_filter, 110, 101);
  hr_filter_add(&s_filter, 120, 102);
  hr_filter_add(&s_filter, 130, 103);
  // Holds 110, 120, 130 now; the dropped 100 must not matter.
  TEST_ASSERT_EQUAL_UINT8(120, hr_filter_current(&s_filter, 103));
}

void test_implausible_values_are_ignored(void) {
  hr_filter_add(&s_filter, 0, 100);
  hr_filter_add(&s_filter, 29, 101);
  hr_filter_add(&s_filter, 231, 102);
  TEST_ASSERT_EQUAL_UINT8(0, hr_filter_current(&s_filter, 102));
  hr_filter_add(&s_filter, 100, 103);
  TEST_ASSERT_EQUAL_UINT8(100, hr_filter_current(&s_filter, 103));
}

void test_implausible_reading_does_not_evict(void) {
  hr_filter_add(&s_filter, 100, 100);
  hr_filter_add(&s_filter, 110, 101);
  hr_filter_add(&s_filter, 120, 102);
  hr_filter_add(&s_filter, 0, 103);
  TEST_ASSERT_EQUAL_UINT8(110, hr_filter_current(&s_filter, 103));
}

void test_boundary_values_are_plausible(void) {
  hr_filter_add(&s_filter, 30, 100);
  TEST_ASSERT_EQUAL_UINT8(30, hr_filter_current(&s_filter, 100));
  hr_filter_reset(&s_filter);
  hr_filter_add(&s_filter, 230, 100);
  TEST_ASSERT_EQUAL_UINT8(230, hr_filter_current(&s_filter, 100));
}

void test_reading_expires_after_stale_sec(void) {
  hr_filter_add(&s_filter, 120, 100);
  TEST_ASSERT_EQUAL_UINT8(120, hr_filter_current(&s_filter, 100 + HR_STALE_SEC));
  TEST_ASSERT_EQUAL_UINT8(0, hr_filter_current(&s_filter, 100 + HR_STALE_SEC + 1));
}

void test_reset_clears_readings(void) {
  hr_filter_add(&s_filter, 120, 100);
  hr_filter_reset(&s_filter);
  TEST_ASSERT_EQUAL_UINT8(0, hr_filter_current(&s_filter, 100));
}

// A phone time sync can move the clock back; the reading isn't old for it.
void test_backwards_clock_keeps_the_reading(void) {
  hr_filter_add(&s_filter, 120, 100);
  TEST_ASSERT_EQUAL_UINT8(120, hr_filter_current(&s_filter, 50));
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_empty_filter_reads_zero);
  RUN_TEST(test_single_reading_is_reported);
  RUN_TEST(test_two_readings_report_their_mean);
  RUN_TEST(test_median_rejects_a_single_spike);
  RUN_TEST(test_window_slides_to_newest_three);
  RUN_TEST(test_implausible_values_are_ignored);
  RUN_TEST(test_implausible_reading_does_not_evict);
  RUN_TEST(test_boundary_values_are_plausible);
  RUN_TEST(test_reading_expires_after_stale_sec);
  RUN_TEST(test_reset_clears_readings);
  RUN_TEST(test_backwards_clock_keeps_the_reading);
  return UNITY_END();
}
