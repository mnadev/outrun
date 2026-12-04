/**
 * test_plan.c - Unit tests for plan engine
 */

#include "../src/c/plan.h"
#include "unity/unity.h"

void setUp(void) { plan_store_init(); }

void tearDown(void) {}

void test_parse_segment_pace_target(void) {
  uint8_t data[] = {0x09, 0xB0, 0x04, 0x2C, 0x01, 0x4A, 0x01};
  PlanSegment segment;

  TEST_ASSERT_TRUE(plan_parse_segment(data, &segment));
  TEST_ASSERT_EQUAL(SEG_LABEL_RUN, segment.label);
  TEST_ASSERT_EQUAL(SEG_END_DURATION, segment.end_type);
  TEST_ASSERT_EQUAL(SEG_TARGET_PACE, segment.target_type);
  TEST_ASSERT_EQUAL(1200, segment.end_value);
  TEST_ASSERT_EQUAL(300, segment.target_lo);
  TEST_ASSERT_EQUAL(330, segment.target_hi);
}

void test_store_and_progress_duration_segment(void) {
  uint8_t packed[] = {0x09, 0x0A, 0x00, 0x2C, 0x01, 0x4A, 0x01};
  TEST_ASSERT_TRUE(plan_store_add(0, "Short", 1, packed, sizeof(packed)));

  PlanProgress progress;
  plan_progress_init(&progress);
  TEST_ASSERT_TRUE(plan_progress_start(&progress, 0));

  for (uint32_t i = 1; i < 10; i++) {
    plan_progress_tick(&progress, i, 0);
    TEST_ASSERT_TRUE(progress.active);
  }

  plan_progress_tick(&progress, 10, 0);
  TEST_ASSERT_TRUE(progress.completed);
}

void test_defaults_loaded(void) {
  plan_store_load_defaults();
  TEST_ASSERT_TRUE(plan_store_count() >= 2);
  TEST_ASSERT_NOT_NULL(plan_store_get(0));
}

void test_progress_distance_segment(void) {
  uint8_t packed[] = {0x0D, 0x90, 0x01, 0x0E, 0x01, 0x1D, 0x01};
  TEST_ASSERT_TRUE(plan_store_add(0, "400m", 1, packed, sizeof(packed)));

  PlanProgress progress;
  plan_progress_init(&progress);
  TEST_ASSERT_TRUE(plan_progress_start(&progress, 0));

  plan_progress_tick(&progress, 10, 399);
  TEST_ASSERT_TRUE(progress.active);
  TEST_ASSERT_EQUAL(1, plan_progress_remaining(&progress));

  plan_progress_tick(&progress, 12, 400);
  TEST_ASSERT_TRUE(progress.completed);
}

void test_progress_overshoot_advances_once(void) {
  uint8_t packed[] = {0x09, 0x05, 0x00, 0x2C, 0x01, 0x4A, 0x01};
  TEST_ASSERT_TRUE(plan_store_add(0, "FiveSec", 1, packed, sizeof(packed)));

  PlanProgress progress;
  plan_progress_init(&progress);
  TEST_ASSERT_TRUE(plan_progress_start(&progress, 0));

  plan_progress_tick(&progress, 10, 0);
  TEST_ASSERT_TRUE(progress.completed);
  TEST_ASSERT_FALSE(progress.active);
}

// 100 m at a pace target, 100 m recovery, then 1000 m at a pace target.
static const uint8_t s_short_steps[] = {
  0x0D, 0x64, 0x00, 0x2C, 0x01, 0x4A, 0x01,
  0x06, 0x64, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x0D, 0xE8, 0x03, 0x2C, 0x01, 0x4A, 0x01,
};

void test_one_tick_crosses_several_steps_and_carries_the_rest(void) {
  TEST_ASSERT_TRUE(plan_store_add(0, "Short", 3, s_short_steps,
                                  sizeof(s_short_steps)));
  PlanProgress progress;
  plan_progress_init(&progress);
  TEST_ASSERT_TRUE(plan_progress_start(&progress, 0));

  // A GPS-gap jump to 250 m crosses the first two steps at once.
  plan_progress_tick(&progress, 60, 250);
  TEST_ASSERT_TRUE(progress.active);
  TEST_ASSERT_EQUAL_UINT8(2, progress.segment_index);
  TEST_ASSERT_EQUAL_UINT32(50, progress.segment_distance_m);
  TEST_ASSERT_EQUAL_UINT32(0, progress.segment_elapsed_sec);
}

void test_crossing_the_last_step_completes(void) {
  TEST_ASSERT_TRUE(plan_store_add(0, "Short", 3, s_short_steps,
                                  sizeof(s_short_steps)));
  PlanProgress progress;
  plan_progress_init(&progress);
  TEST_ASSERT_TRUE(plan_progress_start(&progress, 0));
  plan_progress_tick(&progress, 300, 1300);
  TEST_ASSERT_TRUE(progress.completed);
  TEST_ASSERT_FALSE(progress.active);
}

void test_menu_lists_only_plans_that_arrived(void) {
  plan_store_clear();
  plan_store_set_expected_total(3);
  uint8_t packed[] = {0x09, 0x05, 0x00, 0x2C, 0x01, 0x4A, 0x01};
  TEST_ASSERT_TRUE(plan_store_add(0, "A", 1, packed, sizeof(packed)));
  TEST_ASSERT_TRUE(plan_store_add(2, "C", 1, packed, sizeof(packed))); // B lost
  TEST_ASSERT_EQUAL_UINT8(2, plan_store_listed_count());
  TEST_ASSERT_EQUAL_UINT8(0, plan_store_listed(0));
  TEST_ASSERT_EQUAL_UINT8(2, plan_store_listed(1));
  TEST_ASSERT_EQUAL_UINT8(PLAN_STORE_NONE, plan_store_listed(2));
  TEST_ASSERT_TRUE(plan_store_incomplete());
  TEST_ASSERT_TRUE(plan_store_add(1, "B", 1, packed, sizeof(packed)));
  TEST_ASSERT_FALSE(plan_store_incomplete());
}

void test_an_empty_store_is_incomplete(void) {
  plan_store_clear();
  TEST_ASSERT_EQUAL_UINT8(0, plan_store_listed_count());
  TEST_ASSERT_EQUAL_UINT8(PLAN_STORE_NONE, plan_store_listed(0));
  TEST_ASSERT_TRUE(plan_store_incomplete());
}

void test_store_rejects_short_data(void) {
  uint8_t packed[] = {0x09, 0xB0, 0x04};
  TEST_ASSERT_FALSE(plan_store_add(0, "Bad", 1, packed, sizeof(packed)));
}

void test_totals_for_a_timed_plan(void) {
  plan_store_load_defaults();
  const RunPlan *tempo = plan_store_get(1); // 5 min + 15 min + 5 min
  TEST_ASSERT_NOT_NULL(tempo);
  TEST_ASSERT_EQUAL_UINT32(1500, plan_total_duration_sec(tempo));
  TEST_ASSERT_EQUAL_UINT32(0, plan_total_distance_m(tempo));
}

void test_totals_for_a_mixed_plan(void) {
  // 400 m rep, 60 s recovery, 400 m rep.
  uint8_t packed[] = {0x0D, 0x90, 0x01, 0x0E, 0x01, 0x1D, 0x01,
                      0x02, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00,
                      0x0D, 0x90, 0x01, 0x0E, 0x01, 0x1D, 0x01};
  TEST_ASSERT_TRUE(plan_store_add(0, "Reps", 3, packed, sizeof(packed)));
  const RunPlan *plan = plan_store_get(0);
  TEST_ASSERT_EQUAL_UINT32(800, plan_total_distance_m(plan));
  TEST_ASSERT_EQUAL_UINT32(60, plan_total_duration_sec(plan));
}

void test_label_caps_names(void) {
  TEST_ASSERT_EQUAL_STRING("WARMUP", plan_segment_label_caps(SEG_LABEL_WARMUP));
  TEST_ASSERT_EQUAL_STRING("RUN", plan_segment_label_caps(SEG_LABEL_RUN));
  TEST_ASSERT_EQUAL_STRING("RECOVER", plan_segment_label_caps(SEG_LABEL_RECOVER));
  TEST_ASSERT_EQUAL_STRING("COOLDOWN", plan_segment_label_caps(SEG_LABEL_COOLDOWN));
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_totals_for_a_timed_plan);
  RUN_TEST(test_totals_for_a_mixed_plan);
  RUN_TEST(test_label_caps_names);
  RUN_TEST(test_parse_segment_pace_target);
  RUN_TEST(test_store_and_progress_duration_segment);
  RUN_TEST(test_defaults_loaded);
  RUN_TEST(test_progress_distance_segment);
  RUN_TEST(test_progress_overshoot_advances_once);
  RUN_TEST(test_one_tick_crosses_several_steps_and_carries_the_rest);
  RUN_TEST(test_crossing_the_last_step_completes);
  RUN_TEST(test_menu_lists_only_plans_that_arrived);
  RUN_TEST(test_an_empty_store_is_incomplete);
  RUN_TEST(test_store_rejects_short_data);
  return UNITY_END();
}
