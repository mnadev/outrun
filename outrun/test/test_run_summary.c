#include "unity.h"
#include "run_summary.h"

#include <string.h>

void setUp(void) {}
void tearDown(void) {}

static RunStats stats(uint32_t elapsed, uint32_t distance, uint32_t avg_hr) {
  RunStats s;
  memset(&s, 0, sizeof(s));
  s.elapsed_seconds = elapsed;
  s.distance_meters = distance;
  s.avg_hr_bpm = avg_hr;
  return s;
}

static PaceData chase(bool chased, int32_t target, uint8_t catches, int32_t closest) {
  PaceData p;
  memset(&p, 0, sizeof(p));
  p.chased = chased;
  p.distance_from_killer = 42;
  p.target_pace_sec_per_km = target;
  p.catches = catches;
  p.closest_call = closest;
  return p;
}

void test_packs_a_planned_run_byte_for_byte(void) {
  // The same record watch_commands.test.js decodes: keep them in step.
  RunStats s = stats(3725, 10250, 151);
  PaceData p = chase(true, 300, 2, 3);
  uint8_t out[RUN_SUMMARY_LEN];
  // 1:00 in Z1, 5:00 Z2, 30:00 Z3, 15:00 Z4, 1:05 Z5.
  const uint16_t zones[5] = {60, 300, 1800, 900, 65};
  run_summary_pack(out, &s, &p, true, true, 2, zones, 172);
  const uint8_t expected[RUN_SUMMARY_LEN] = {
      3, 0x8D, 0x0E, 0, 0, 0x0A, 0x28, 0, 0, 0x2C, 0x01, 151, 2, 3, 0, 0x07, 2, 42,
      0x3C, 0, 0x2C, 0x01, 0x08, 0x07, 0x84, 0x03, 0x41, 0, 172};
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, out, RUN_SUMMARY_LEN);
}

void test_quick_run_without_a_chase(void) {
  RunStats s = stats(600, 1500, 0);
  PaceData p = chase(false, 300, 0, KILLER_START_LEAD_M);
  uint8_t out[RUN_SUMMARY_LEN];
  run_summary_pack(out, &s, &p, false, false, 7, NULL, 0);
  TEST_ASSERT_EQUAL_UINT8(0, out[9]); // never chased: no target
  TEST_ASSERT_EQUAL_UINT8(0, out[10]);
  TEST_ASSERT_EQUAL_UINT8(0, out[11]); // no heart rate
  TEST_ASSERT_EQUAL_UINT8(0, out[15]); // no flags
  TEST_ASSERT_EQUAL_UINT8(RUN_SUMMARY_NO_PLAN, out[16]);
  for (int i = 18; i < RUN_SUMMARY_LEN; i++) {
    TEST_ASSERT_EQUAL_UINT8(0, out[i]); // no heart rate: no zone time
  }
}

void test_large_values_and_saturation(void) {
  RunStats s = stats(0x01020304, 0xA0B0C0D0, 300);
  PaceData p = chase(true, 900, 255, 0);
  p.distance_from_killer = 0;
  uint8_t out[RUN_SUMMARY_LEN];
  const uint16_t zones[5] = {0, 0, 0, 0, UINT16_MAX};
  run_summary_pack(out, &s, &p, false, false, 0, zones, UINT8_MAX);
  TEST_ASSERT_EQUAL_HEX8(0x04, out[1]);
  TEST_ASSERT_EQUAL_HEX8(0x01, out[4]);
  TEST_ASSERT_EQUAL_HEX8(0xD0, out[5]);
  TEST_ASSERT_EQUAL_HEX8(0xA0, out[8]);
  TEST_ASSERT_EQUAL_UINT8(255, out[11]); // HR saturates at a byte
  TEST_ASSERT_EQUAL_UINT8(255, out[12]);
  TEST_ASSERT_EQUAL_UINT8(0, out[13]);   // caught: closest call 0
  TEST_ASSERT_EQUAL_UINT8(0, out[17]);   // caught at the end
  TEST_ASSERT_EQUAL_HEX8(0xFF, out[26]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, out[27]);
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_packs_a_planned_run_byte_for_byte);
  RUN_TEST(test_quick_run_without_a_chase);
  RUN_TEST(test_large_values_and_saturation);
  return UNITY_END();
}
