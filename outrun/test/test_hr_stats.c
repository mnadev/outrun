/**
 * test_hr_stats.c - Unit tests for the portable HR average accumulator.
 */

#include "../src/c/hr_stats.h"
#include "unity/unity.h"

static HrStats s_stats;

void setUp(void) { hr_stats_reset(&s_stats); }
void tearDown(void) {}

void test_empty_average_is_zero(void) {
  TEST_ASSERT_EQUAL_UINT32(0, hr_stats_average(&s_stats));
}

void test_average_of_samples(void) {
  hr_stats_add(&s_stats, 100);
  hr_stats_add(&s_stats, 200);
  TEST_ASSERT_EQUAL_UINT32(150, hr_stats_average(&s_stats));
}

void test_zero_samples_are_ignored(void) {
  hr_stats_add(&s_stats, 150);
  hr_stats_add(&s_stats, 0); // "no reading" must not drag the average down
  TEST_ASSERT_EQUAL_UINT32(150, hr_stats_average(&s_stats));
}

void test_reset_clears_samples(void) {
  hr_stats_add(&s_stats, 180);
  hr_stats_reset(&s_stats);
  TEST_ASSERT_EQUAL_UINT32(0, hr_stats_average(&s_stats));
}

void test_zones_by_share_of_max(void) {
  // Max 200: Z1 from 100, Z2 from 120, Z3 from 140, Z4 from 160, Z5 from 180.
  TEST_ASSERT_EQUAL_UINT8(0, hr_zone_of(0, 200));
  TEST_ASSERT_EQUAL_UINT8(0, hr_zone_of(99, 200));
  TEST_ASSERT_EQUAL_UINT8(1, hr_zone_of(100, 200));
  TEST_ASSERT_EQUAL_UINT8(1, hr_zone_of(119, 200));
  TEST_ASSERT_EQUAL_UINT8(2, hr_zone_of(120, 200));
  TEST_ASSERT_EQUAL_UINT8(3, hr_zone_of(140, 200));
  TEST_ASSERT_EQUAL_UINT8(4, hr_zone_of(179, 200));
  TEST_ASSERT_EQUAL_UINT8(5, hr_zone_of(180, 200));
  TEST_ASSERT_EQUAL_UINT8(5, hr_zone_of(230, 200)); // above max: still Z5
  TEST_ASSERT_EQUAL_UINT8(0, hr_zone_of(150, 0));   // no max: no zone
}

void test_time_in_zone_counts_seconds(void) {
  HrStats stats;
  hr_stats_reset(&stats);
  for (int i = 0; i < 3; i++) {
    hr_stats_count_zone(&stats, 150, 190); // 78%: Z3
  }
  hr_stats_count_zone(&stats, 175, 190); // 92%: Z5
  hr_stats_count_zone(&stats, 0, 190);   // no reading
  hr_stats_count_zone(&stats, 80, 190);  // below Z1
  TEST_ASSERT_EQUAL_UINT16(0, stats.zone_sec[0]);
  TEST_ASSERT_EQUAL_UINT16(3, stats.zone_sec[2]);
  TEST_ASSERT_EQUAL_UINT16(1, stats.zone_sec[4]);
  hr_stats_reset(&stats);
  TEST_ASSERT_EQUAL_UINT16(0, stats.zone_sec[2]);
}

void test_time_in_zone_saturates(void) {
  HrStats stats;
  hr_stats_reset(&stats);
  stats.zone_sec[1] = UINT16_MAX;
  hr_stats_count_zone(&stats, 120, 190); // Z2
  TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, stats.zone_sec[1]);
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_empty_average_is_zero);
  RUN_TEST(test_average_of_samples);
  RUN_TEST(test_zero_samples_are_ignored);
  RUN_TEST(test_reset_clears_samples);
  RUN_TEST(test_zones_by_share_of_max);
  RUN_TEST(test_time_in_zone_counts_seconds);
  RUN_TEST(test_time_in_zone_saturates);
  return UNITY_END();
}
