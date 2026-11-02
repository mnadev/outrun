/**
 * test_pace_engine.c - Unit tests for pace engine
 */

#include "../../src/c/pace_engine.h"
#include "../unity/unity.h"

void setUp(void) {
  // Reset pace engine before each test
  pace_engine_init(300); // 5:00/km target
  pace_engine_reset();
}

void tearDown(void) {
  // Nothing to clean up
}

// Feed `pace` once per second of run time and advance the chase with it, from
// run time `from` (exclusive) to `to` (inclusive).
static void run_at(int32_t pace, uint32_t from, uint32_t to) {
  for (uint32_t t = from + 1; t <= to; t++) {
    pace_engine_update(pace, t);
    pace_engine_advance(t, true);
  }
}

static int32_t lead(void) { return pace_engine_get_data()->distance_from_killer; }

// Test pace_calculate_state pure function
void test_pace_on_target_when_within_tolerance(void) {
  // Within ±10 seconds tolerance
  TEST_ASSERT_EQUAL(PACE_ON_TARGET, pace_calculate_state(0));
  TEST_ASSERT_EQUAL(PACE_ON_TARGET, pace_calculate_state(5));
  TEST_ASSERT_EQUAL(PACE_ON_TARGET, pace_calculate_state(-5));
  TEST_ASSERT_EQUAL(PACE_ON_TARGET, pace_calculate_state(10));
  TEST_ASSERT_EQUAL(PACE_ON_TARGET, pace_calculate_state(-10));
}

void test_pace_ahead_when_faster_than_target(void) {
  // Negative delta means running faster
  TEST_ASSERT_EQUAL(PACE_AHEAD, pace_calculate_state(-15));
  TEST_ASSERT_EQUAL(PACE_AHEAD, pace_calculate_state(-30));
  TEST_ASSERT_EQUAL(PACE_AHEAD, pace_calculate_state(-60));
}

void test_pace_behind_when_slower_than_target(void) {
  // Positive delta between tolerance and danger zone
  TEST_ASSERT_EQUAL(PACE_BEHIND, pace_calculate_state(15));
  TEST_ASSERT_EQUAL(PACE_BEHIND, pace_calculate_state(20));
  TEST_ASSERT_EQUAL(PACE_BEHIND, pace_calculate_state(30));
}

void test_pace_danger_when_critically_behind(void) {
  // More than 30 seconds behind
  TEST_ASSERT_EQUAL(PACE_DANGER, pace_calculate_state(35));
  TEST_ASSERT_EQUAL(PACE_DANGER, pace_calculate_state(60));
  TEST_ASSERT_EQUAL(PACE_DANGER, pace_calculate_state(120));
}

// Test pace_engine_update
void test_update_returns_correct_state(void) {
  // Target is 300 (5:00/km)
  TEST_ASSERT_EQUAL(PACE_ON_TARGET, pace_engine_update(300, 1)); // Exact
  TEST_ASSERT_EQUAL(PACE_AHEAD, pace_engine_update(280, 2));     // Faster
  TEST_ASSERT_EQUAL(PACE_BEHIND, pace_engine_update(315, 3));    // Slower
  TEST_ASSERT_EQUAL(PACE_DANGER, pace_engine_update(340, 4));    // Way behind
}

// --- Freshness -------------------------------------------------------------

void test_no_pace_is_not_fresh(void) {
  TEST_ASSERT_FALSE(pace_engine_get_data()->has_pace);
  TEST_ASSERT_FALSE(pace_engine_is_fresh(0));
  TEST_ASSERT_FALSE(pace_engine_is_fresh(5));
}

void test_pace_goes_stale_after_the_window(void) {
  pace_engine_update(300, 20);
  TEST_ASSERT_TRUE(pace_engine_get_data()->has_pace);
  TEST_ASSERT_TRUE(pace_engine_is_fresh(20));
  TEST_ASSERT_TRUE(pace_engine_is_fresh(20 + PACE_STALE_SEC));
  TEST_ASSERT_FALSE(pace_engine_is_fresh(20 + PACE_STALE_SEC + 1));
}

void test_non_positive_pace_is_ignored(void) {
  pace_engine_update(0, 3);
  pace_engine_update(-50, 4);
  TEST_ASSERT_FALSE(pace_engine_get_data()->has_pace);
  TEST_ASSERT_EQUAL_INT32(300, pace_engine_get_data()->current_pace_sec_per_km);
}

// --- The chase -------------------------------------------------------------
// The stalker runs at your target pace from a 100 m head start, so your lead
// changes by the gap between your speed and its speed, every second.

void test_chase_starts_with_head_start(void) {
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, lead());
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, pace_engine_get_data()->closest_call);
}

void test_lead_holds_before_any_pace(void) {
  pace_engine_advance(5, true);
  pace_engine_advance(30, true);
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, lead());
}

void test_lead_shrinks_by_the_speed_gap_when_behind(void) {
  // 5:30/km vs 5:00/km: 3.030 m/s vs 3.333 m/s -> ~0.30 m lost per second.
  run_at(330, 0, 10);
  TEST_ASSERT_EQUAL_INT32(97, lead());
}

void test_lead_grows_by_the_speed_gap_when_ahead(void) {
  // 4:30/km vs 5:00/km: 3.703 m/s vs 3.333 m/s -> ~0.37 m gained per second.
  run_at(270, 0, 10);
  TEST_ASSERT_EQUAL_INT32(104, lead());
}

void test_lead_holds_steady_when_on_target(void) {
  // Small deltas within tolerance (<= PACE_TOLERANCE_SOFT) must not move the
  // lead, so a well-paced runner's bar doesn't slowly drift.
  run_at(305, 0, 20);
  run_at(295, 20, 40);
  run_at(310, 40, 60);
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, lead());
}

void test_a_short_walk_costs_meters_not_the_race(void) {
  // Walking 20 s at 12:00/km against a 5:00/km stalker loses ~39 m.
  run_at(720, 0, 20);
  TEST_ASSERT_EQUAL_INT32(61, lead());
}

void test_message_rate_does_not_change_the_chase(void) {
  run_at(360, 0, 30);
  int32_t once_per_second = lead();

  pace_engine_reset();
  for (uint32_t t = 1; t <= 30; t++) {
    // Same run, but the phone sends three updates every second.
    pace_engine_update(360, t);
    pace_engine_update(360, t);
    pace_engine_update(360, t);
    pace_engine_advance(t, true);
  }
  TEST_ASSERT_EQUAL_INT32(once_per_second, lead());
}

void test_stale_pace_freezes_the_chase(void) {
  run_at(400, 0, 5);
  int32_t before = lead();
  // GPS drops out: no updates, but the run clock keeps going.
  pace_engine_advance(40, true);
  pace_engine_advance(90, true);
  TEST_ASSERT_EQUAL_INT32(before, lead());
}

void test_chase_holds_when_not_chasing(void) {
  // A plan step with no pace target: time passes, the stalker waits.
  for (uint32_t t = 1; t <= 30; t++) {
    pace_engine_update(600, t);
    pace_engine_advance(t, false);
  }
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, lead());
  // ...and picks up from the current second when chasing resumes.
  pace_engine_update(600, 31);
  pace_engine_advance(31, true);
  TEST_ASSERT_TRUE(lead() >= KILLER_START_LEAD_M - 2);
}

void test_a_run_without_a_chase_is_not_judged(void) {
  // A heart-rate workout: pace arrives, but the stalker never runs.
  for (uint32_t t = 1; t <= 30; t++) {
    pace_engine_update(330, t);
    pace_engine_advance(t, false);
  }
  TEST_ASSERT_FALSE(pace_engine_get_data()->chased);
  run_at(330, 30, 31);
  TEST_ASSERT_TRUE(pace_engine_get_data()->chased);
  pace_engine_reset();
  TEST_ASSERT_FALSE(pace_engine_get_data()->chased);
}

void test_stalker_close_is_a_small_lead_or_a_catch(void) {
  TEST_ASSERT_FALSE(pace_stalker_close(KILLER_START_LEAD_M));
  TEST_ASSERT_FALSE(pace_stalker_close(KILLER_CLOSE_CALL_M));
  TEST_ASSERT_TRUE(pace_stalker_close(KILLER_CLOSE_CALL_M - 1));
  TEST_ASSERT_TRUE(pace_stalker_close(1));
  // Caught: still flashing -- you have to break free.
  TEST_ASSERT_TRUE(pace_stalker_close(0));
}

// --- Catches ---------------------------------------------------------------

// Like run_at, but returns how many advances reported a catch.
static int catches_while(int32_t pace, uint32_t from, uint32_t to) {
  int caught = 0;
  for (uint32_t t = from + 1; t <= to; t++) {
    pace_engine_update(pace, t);
    if (pace_engine_advance(t, true)) {
      caught++;
    }
  }
  return caught;
}

void test_getting_caught_is_reported_once(void) {
  TEST_ASSERT_EQUAL_INT(1, catches_while(450, 0, 120)); // caught ~90 s in
  TEST_ASSERT_EQUAL_INT(0, lead());
  TEST_ASSERT_EQUAL_INT(0, catches_while(450, 120, 300)); // still caught
  TEST_ASSERT_EQUAL_UINT8(1, pace_engine_get_data()->catches);
}

void test_a_wobble_at_zero_is_one_catch(void) {
  catches_while(450, 0, 120);
  // Edge a few meters clear, then fall back: the same catch, no new buzz.
  run_at(270, 120, 130);
  TEST_ASSERT_TRUE(lead() > 0 && lead() < KILLER_REARM_M);
  TEST_ASSERT_EQUAL_INT(0, catches_while(450, 130, 200));
  TEST_ASSERT_EQUAL_UINT8(1, pace_engine_get_data()->catches);
}

void test_breaking_free_then_caught_again_counts_twice(void) {
  catches_while(450, 0, 120);
  run_at(240, 120, 180); // pull well clear
  TEST_ASSERT_TRUE(lead() >= KILLER_REARM_M);
  TEST_ASSERT_EQUAL_INT(1, catches_while(450, 180, 400));
  TEST_ASSERT_EQUAL_UINT8(2, pace_engine_get_data()->catches);
}

void test_reset_clears_catches(void) {
  catches_while(450, 0, 120);
  pace_engine_reset();
  TEST_ASSERT_EQUAL_UINT8(0, pace_engine_get_data()->catches);
  TEST_ASSERT_EQUAL_INT(1, catches_while(450, 0, 120));
}

void test_lead_never_goes_below_zero(void) {
  run_at(900, 0, 600);
  TEST_ASSERT_EQUAL_INT32(0, lead());
}

void test_lead_never_exceeds_the_cap(void) {
  run_at(180, 0, 3600);
  TEST_ASSERT_EQUAL_INT32(KILLER_MAX_LEAD_M, lead());
}

void test_closest_call_remembers_the_smallest_lead(void) {
  run_at(450, 0, 60);  // fall well behind
  int32_t low = lead();
  run_at(240, 60, 600); // then pull away
  TEST_ASSERT_TRUE(lead() > low);
  TEST_ASSERT_EQUAL_INT32(low, pace_engine_get_data()->closest_call);
}

// Test target adjustment
void test_adjust_target_decreases(void) {
  pace_engine_adjust_target(-30);
  TEST_ASSERT_EQUAL(270, pace_engine_get_data()->target_pace_sec_per_km);
}

void test_adjust_target_increases(void) {
  pace_engine_adjust_target(30);
  TEST_ASSERT_EQUAL(330, pace_engine_get_data()->target_pace_sec_per_km);
}

void test_target_clamped_to_minimum(void) {
  pace_engine_init(200);
  pace_engine_adjust_target(-100); // Try to go below 3:00/km
  TEST_ASSERT_EQUAL(180, pace_engine_get_data()->target_pace_sec_per_km);
}

void test_target_clamped_to_maximum(void) {
  pace_engine_init(850);
  pace_engine_adjust_target(100); // Try to go above 15:00/km
  TEST_ASSERT_EQUAL(900, pace_engine_get_data()->target_pace_sec_per_km);
}

// Test reset
void test_reset_starts_a_fresh_chase(void) {
  run_at(450, 0, 60);
  pace_engine_reset();
  const PaceData *data = pace_engine_get_data();
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, data->distance_from_killer);
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, data->closest_call);
  TEST_ASSERT_FALSE(data->has_pace);
  TEST_ASSERT_FALSE(pace_engine_is_fresh(0));
}

void test_set_target_preserves_current_pace(void) {
  pace_engine_update(320, 1);
  pace_engine_set_target(280);
  TEST_ASSERT_EQUAL(320, pace_engine_get_data()->current_pace_sec_per_km);
  TEST_ASSERT_EQUAL(280, pace_engine_get_data()->target_pace_sec_per_km);
}

int main(void) {
  UNITY_BEGIN();

  RUN_TEST(test_pace_on_target_when_within_tolerance);
  RUN_TEST(test_pace_ahead_when_faster_than_target);
  RUN_TEST(test_pace_behind_when_slower_than_target);
  RUN_TEST(test_pace_danger_when_critically_behind);
  RUN_TEST(test_update_returns_correct_state);
  RUN_TEST(test_no_pace_is_not_fresh);
  RUN_TEST(test_pace_goes_stale_after_the_window);
  RUN_TEST(test_non_positive_pace_is_ignored);
  RUN_TEST(test_chase_starts_with_head_start);
  RUN_TEST(test_lead_holds_before_any_pace);
  RUN_TEST(test_lead_shrinks_by_the_speed_gap_when_behind);
  RUN_TEST(test_lead_grows_by_the_speed_gap_when_ahead);
  RUN_TEST(test_lead_holds_steady_when_on_target);
  RUN_TEST(test_a_short_walk_costs_meters_not_the_race);
  RUN_TEST(test_message_rate_does_not_change_the_chase);
  RUN_TEST(test_stale_pace_freezes_the_chase);
  RUN_TEST(test_chase_holds_when_not_chasing);
  RUN_TEST(test_a_run_without_a_chase_is_not_judged);
  RUN_TEST(test_stalker_close_is_a_small_lead_or_a_catch);
  RUN_TEST(test_getting_caught_is_reported_once);
  RUN_TEST(test_a_wobble_at_zero_is_one_catch);
  RUN_TEST(test_breaking_free_then_caught_again_counts_twice);
  RUN_TEST(test_reset_clears_catches);
  RUN_TEST(test_lead_never_goes_below_zero);
  RUN_TEST(test_lead_never_exceeds_the_cap);
  RUN_TEST(test_closest_call_remembers_the_smallest_lead);
  RUN_TEST(test_adjust_target_decreases);
  RUN_TEST(test_adjust_target_increases);
  RUN_TEST(test_target_clamped_to_minimum);
  RUN_TEST(test_target_clamped_to_maximum);
  RUN_TEST(test_reset_starts_a_fresh_chase);
  RUN_TEST(test_set_target_preserves_current_pace);

  return UNITY_END();
}
