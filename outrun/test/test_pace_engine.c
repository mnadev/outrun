/**
 * test_pace_engine.c - Unit tests for pace engine
 */

#include "../../src/c/pace_engine.h"
#include "../unity/unity.h"

static double s_dist;

void setUp(void) {
  // Reset pace engine before each test
  pace_engine_init(300); // 5:00/km target
  pace_engine_reset();
  s_dist = 0;
}

void tearDown(void) {
  // Nothing to clean up
}

// Feed `pace` once per second of run time and advance the chase with it, from
// run time `from` (exclusive) to `to` (inclusive). Distance tracks the pace
// speed like the phone's integral, so chase math sees a consistent stream.
static void run_at(int32_t pace, uint32_t from, uint32_t to) {
  for (uint32_t t = from + 1; t <= to; t++) {
    s_dist += 1000.0 / pace;
    pace_engine_update(pace, t);
    pace_engine_advance(t, true, (uint32_t)s_dist);
  }
}

// Advance without fresh pace (a GPS gap): the phone keeps moving, but the
// watch sees nothing new, so the shown lead must hold. The phone's distance
// keeps accumulating and is charged when data returns.
static void gap_for(uint32_t from, uint32_t to, double speed) {
  uint32_t frozen = (uint32_t)s_dist;
  for (uint32_t t = from + 1; t <= to; t++) {
    s_dist += speed;
    pace_engine_advance(t, true, frozen);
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

// Test pace_engine_update: the first fresh pace after start inits the state.
void test_update_returns_correct_state(void) {
  // Target is 300 (5:00/km); each reading is the first after a reset, so the
  // smoothed pace equals the raw pace.
  pace_engine_reset();
  TEST_ASSERT_EQUAL(PACE_ON_TARGET, pace_engine_update(300, 1)); // Exact
  pace_engine_reset();
  TEST_ASSERT_EQUAL(PACE_AHEAD, pace_engine_update(280, 2)); // Faster
  pace_engine_reset();
  TEST_ASSERT_EQUAL(PACE_BEHIND, pace_engine_update(315, 3)); // Slower
  pace_engine_reset();
  TEST_ASSERT_EQUAL(PACE_DANGER, pace_engine_update(340, 4)); // Way behind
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

// --- Smoothed pace ---------------------------------------------------------

void test_smoothed_pace_inits_from_first_pace(void) {
  TEST_ASSERT_EQUAL_INT32(0, pace_engine_smoothed_pace());
  pace_engine_update(330, 1);
  TEST_ASSERT_EQUAL_INT32(330, pace_engine_smoothed_pace());
  // Hero number keeps the raw pace.
  TEST_ASSERT_EQUAL_INT32(330, pace_engine_get_data()->current_pace_sec_per_km);
}

void test_smoothed_pace_averages_weight_one_sixteenth(void) {
  pace_engine_update(300, 1);
  TEST_ASSERT_EQUAL_INT32(300, pace_engine_smoothed_pace());
  // One 330 sample moves the EMA only ~1/16 of the way: speed 3333 -> 3314.
  pace_engine_update(330, 2);
  int32_t smoothed = pace_engine_smoothed_pace();
  TEST_ASSERT_TRUE(smoothed > 300 && smoothed < 310);
  // State follows the smoothed pace, so one noisy sample doesn't flip it.
  TEST_ASSERT_EQUAL(PACE_ON_TARGET, pace_engine_get_data()->state);
  // ...but a sustained slowdown converges to it.
  for (uint32_t t = 3; t <= 100; t++) {
    pace_engine_update(330, t);
  }
  TEST_ASSERT_INT_WITHIN(2, 330, pace_engine_smoothed_pace());
  TEST_ASSERT_EQUAL(PACE_BEHIND, pace_engine_get_data()->state);
}

void test_smoothed_pace_reinits_after_stale_gap(void) {
  pace_engine_update(300, 1);
  for (uint32_t t = 2; t <= 20; t++) {
    pace_engine_update(300, t);
  }
  TEST_ASSERT_INT_WITHIN(2, 300, pace_engine_smoothed_pace());
  // Gap longer than the stale window, then a fresh pace: re-init, no drag.
  pace_engine_update(330, 40);
  TEST_ASSERT_EQUAL_INT32(330, pace_engine_smoothed_pace());
}

// --- The chase -------------------------------------------------------------
// The stalker runs at your target pace from a 100 m head start; lead = base +
// (d - d0) - v_target * (t - t0).

void test_chase_starts_with_head_start(void) {
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, lead());
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, pace_engine_get_data()->closest_call);
}

void test_lead_holds_before_any_pace(void) {
  pace_engine_advance(5, true, 0);
  pace_engine_advance(30, true, 0);
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, lead());
}

void test_lead_shrinks_by_the_distance_gap_when_behind(void) {
  // 5:30/km vs 5:00/km: ~0.30 m lost per second.
  run_at(330, 0, 10);
  TEST_ASSERT_EQUAL_INT32(97, lead());
}

void test_lead_grows_by_the_distance_gap_when_ahead(void) {
  // 4:30/km vs 5:00/km: ~0.37 m gained per second.
  run_at(270, 0, 10);
  TEST_ASSERT_EQUAL_INT32(104, lead());
}

void test_lead_tracks_exact_target_pace(void) {
  // Exactly on target: distance and stalker speed cancel, lead holds.
  run_at(300, 0, 60);
  TEST_ASSERT_INT_WITHIN(1, KILLER_START_LEAD_M, lead());
}

void test_small_shortfall_moves_the_lead(void) {
  // 9 s/km slow is inside the old dead band but must still cost ground.
  run_at(309, 0, 100);
  TEST_ASSERT_TRUE(lead() < KILLER_START_LEAD_M);
  // ~0.097 m/s shortfall for 100 s loses ~10 m.
  TEST_ASSERT_INT_WITHIN(3, KILLER_START_LEAD_M - 10, lead());
}

void test_a_short_walk_costs_meters_not_the_race(void) {
  // Walking 20 s at 12:00/km against a 5:00/km stalker loses ~37 m (the first
  // pace rebases, so 19 s are charged).
  run_at(720, 0, 20);
  TEST_ASSERT_INT_WITHIN(1, 63, lead());
}

void test_message_rate_does_not_change_the_chase(void) {
  run_at(360, 0, 30);
  int32_t once_per_second = lead();

  pace_engine_reset();
  s_dist = 0;
  for (uint32_t t = 1; t <= 30; t++) {
    // Same run, but the phone sends three updates every second.
    s_dist += 1000.0 / 360;
    pace_engine_update(360, t);
    pace_engine_update(360, t);
    pace_engine_update(360, t);
    pace_engine_advance(t, true, (uint32_t)s_dist);
  }
  TEST_ASSERT_EQUAL_INT32(once_per_second, lead());
}

void test_stale_pace_freezes_the_chase(void) {
  run_at(400, 0, 5);
  int32_t before = lead();
  // GPS drops out: no updates, but the run clock keeps going.
  pace_engine_advance(40, true, (uint32_t)s_dist);
  pace_engine_advance(90, true, (uint32_t)s_dist);
  TEST_ASSERT_EQUAL_INT32(before, lead());
}

void test_short_gap_holds_then_continues_from_base(void) {
  run_at(330, 0, 60);
  int32_t before = lead();
  // 20 s gap: no new pace, so every tick holds (no drain while stale).
  gap_for(60, 70, 1000.0 / 330);
  TEST_ASSERT_EQUAL_INT32(before, lead());
  gap_for(70, 80, 1000.0 / 330);
  TEST_ASSERT_EQUAL_INT32(before, lead());
  // Resume: the gap (<= 30 s) is charged against the distance that arrives,
  // so the lead steps down by the gap's ~6 m shortfall from where it held.
  run_at(330, 80, 81);
  TEST_ASSERT_TRUE(lead() < before);
  TEST_ASSERT_INT_WITHIN(4, before - 6, lead());
}

void test_long_gap_is_forgiven(void) {
  run_at(330, 0, 60);
  int32_t before = lead();
  // 40 s gap: every tick holds, and the resume is rebased to the held lead.
  gap_for(60, 70, 1000.0 / 330);
  TEST_ASSERT_EQUAL_INT32(before, lead());
  gap_for(70, 100, 1000.0 / 330);
  TEST_ASSERT_EQUAL_INT32(before, lead());
  int32_t held = lead();
  run_at(330, 100, 101);
  TEST_ASSERT_INT_WITHIN(1, held, lead());
}

void test_first_pace_costs_nothing(void) {
  // GPS locks late: ticks before the lock hold, and the first pace rebases,
  // so the pre-lock period costs nothing.
  pace_engine_advance(5, true, 0);
  pace_engine_advance(30, true, 0);
  pace_engine_update(300, 45);
  pace_engine_advance(45, true, 0);
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, lead());
  // Running on target from the lock holds the lead.
  run_at(300, 45, 105);
  TEST_ASSERT_INT_WITHIN(1, KILLER_START_LEAD_M, lead());
}

void test_resume_rebases_at_the_next_pace(void) {
  run_at(300, 0, 100);
  int32_t before = lead();
  // A resume: the phone's GPS restarts, so its first pace lands 8 s of run
  // time later carrying a single fix of distance. Nothing is charged until
  // then, and that pace starts the chase afresh.
  pace_engine_rebase();
  TEST_ASSERT_FALSE(pace_engine_advance(101, true, (uint32_t)s_dist));
  TEST_ASSERT_EQUAL_INT32(before, lead());
  s_dist += 1000.0 / 300;
  pace_engine_update(300, 108);
  pace_engine_advance(108, true, (uint32_t)s_dist);
  TEST_ASSERT_EQUAL_INT32(before, lead());
  run_at(300, 108, 160);
  TEST_ASSERT_INT_WITHIN(1, before, lead());
}

void test_ten_second_gap_near_catch_holds_then_charges(void) {
  // Slightly slow until the lead is thin (~15 m).
  run_at(330, 0, 280);
  int32_t before = lead();
  TEST_ASSERT_TRUE(before < 20);
  TEST_ASSERT_TRUE(before > 5);
  // 10 s gap: the phone keeps moving but the watch sees nothing new: the
  // shown lead holds and the stalker cannot catch mid-gap.
  uint32_t frozen = (uint32_t)s_dist;
  for (uint32_t t = 281; t <= 290; t++) {
    s_dist += 1000.0 / 330;
    TEST_ASSERT_FALSE(pace_engine_advance(t, true, frozen));
    TEST_ASSERT_EQUAL_INT32(before, lead());
  }
  // Recovery: the gap (<= 30 s) is charged against the distance that arrives.
  int32_t held = lead();
  s_dist += 1000.0 / 330;
  pace_engine_update(330, 291);
  TEST_ASSERT_FALSE(pace_engine_advance(291, true, (uint32_t)s_dist));
  TEST_ASSERT_TRUE(lead() < held);
  TEST_ASSERT_TRUE(lead() > 0);
}

void test_sixty_second_gap_costs_nothing(void) {
  run_at(330, 0, 120);
  int32_t before = lead();
  // 60 s gap while running: every tick holds, no drain.
  uint32_t frozen = (uint32_t)s_dist;
  for (uint32_t t = 121; t <= 180; t++) {
    s_dist += 1000.0 / 330;
    TEST_ASSERT_FALSE(pace_engine_advance(t, true, frozen));
    TEST_ASSERT_EQUAL_INT32(before, lead());
  }
  // Recovery after > 30 s is forgiven: continue from the held lead.
  s_dist += 1000.0 / 330;
  pace_engine_update(330, 181);
  TEST_ASSERT_FALSE(pace_engine_advance(181, true, (uint32_t)s_dist));
  TEST_ASSERT_EQUAL_INT32(before, lead());
}

void test_huge_pace_does_not_crash(void) {
  pace_engine_update(2000000, 1);
  TEST_ASSERT_TRUE(pace_engine_smoothed_pace() > 0);
  TEST_ASSERT_FALSE(pace_engine_advance(1, true, 0));
  pace_engine_update(2000000, 2);
  pace_engine_advance(2, true, 0);
  TEST_ASSERT_TRUE(pace_engine_smoothed_pace() > 0);
}

void test_advance_without_new_pace_holds(void) {
  run_at(300, 0, 10);
  int32_t held = lead();
  uint32_t d = (uint32_t)s_dist;
  // Time and distance move, but with no new pace the chase holds.
  TEST_ASSERT_FALSE(pace_engine_advance(11, true, d + 5));
  TEST_ASSERT_EQUAL_INT32(held, lead());
  TEST_ASSERT_FALSE(pace_engine_advance(20, true, d + 50));
  TEST_ASSERT_EQUAL_INT32(held, lead());
}

void test_not_chasing_tracks_then_chasing_continues(void) {
  // Pace arrives while there is no target: the stalker waits, no chase yet.
  for (uint32_t t = 1; t <= 30; t++) {
    s_dist += 1000.0 / 330;
    pace_engine_update(330, t);
    TEST_ASSERT_FALSE(pace_engine_advance(t, false, (uint32_t)s_dist));
  }
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, lead());
  TEST_ASSERT_FALSE(pace_engine_get_data()->chased);
  // Chasing resumes from the held lead.
  s_dist += 1000.0 / 330;
  pace_engine_update(330, 31);
  TEST_ASSERT_FALSE(pace_engine_advance(31, true, (uint32_t)s_dist));
  TEST_ASSERT_INT_WITHIN(1, KILLER_START_LEAD_M, lead());
  TEST_ASSERT_TRUE(pace_engine_get_data()->chased);
}

void test_chase_holds_when_not_chasing(void) {
  // A plan step with no pace target: time and distance move, stalker waits.
  for (uint32_t t = 1; t <= 30; t++) {
    s_dist += 1000.0 / 600;
    pace_engine_update(600, t);
    pace_engine_advance(t, false, (uint32_t)s_dist);
  }
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M, lead());
  // ...and picks up from the current second when chasing resumes.
  s_dist += 1000.0 / 600;
  pace_engine_update(600, 31);
  pace_engine_advance(31, true, (uint32_t)s_dist);
  TEST_ASSERT_TRUE(lead() >= KILLER_START_LEAD_M - 2);
}

void test_target_change_rebases_without_jumping(void) {
  run_at(330, 0, 60);
  int32_t before = lead();
  // Match the target to the pace: the past deficit must not be rewritten.
  pace_engine_set_target(330);
  s_dist += 1000.0 / 330;
  pace_engine_update(330, 61);
  pace_engine_advance(61, true, (uint32_t)s_dist);
  TEST_ASSERT_INT_WITHIN(1, before, lead());
  // Now on target, the lead holds.
  run_at(330, 61, 80);
  TEST_ASSERT_INT_WITHIN(1, before, lead());
}

void test_a_run_without_a_chase_is_not_judged(void) {
  // A heart-rate workout: pace arrives, but the stalker never runs.
  for (uint32_t t = 1; t <= 30; t++) {
    s_dist += 1000.0 / 330;
    pace_engine_update(330, t);
    pace_engine_advance(t, false, (uint32_t)s_dist);
  }
  TEST_ASSERT_FALSE(pace_engine_get_data()->chased);
  s_dist += 1000.0 / 330;
  pace_engine_update(330, 31);
  pace_engine_advance(31, true, (uint32_t)s_dist);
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
    s_dist += 1000.0 / pace;
    pace_engine_update(pace, t);
    if (pace_engine_advance(t, true, (uint32_t)s_dist)) {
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
  s_dist = 0;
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

void test_clamp_at_top_banks_no_surplus(void) {
  run_at(180, 0, 3600);
  TEST_ASSERT_EQUAL_INT32(KILLER_MAX_LEAD_M, lead());
  // Banking would pin the lead at the cap; rebased, it drops at once.
  run_at(330, 3600, 3610);
  TEST_ASSERT_TRUE(lead() < KILLER_MAX_LEAD_M);
}

void test_clamp_at_zero_banks_no_deficit(void) {
  run_at(900, 0, 600);
  TEST_ASSERT_EQUAL_INT32(0, lead());
  // Banking would pin the lead at zero; rebased, it climbs at once.
  run_at(240, 600, 610);
  TEST_ASSERT_TRUE(lead() > 0);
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
  TEST_ASSERT_EQUAL_INT32(0, pace_engine_smoothed_pace());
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
  RUN_TEST(test_smoothed_pace_inits_from_first_pace);
  RUN_TEST(test_smoothed_pace_averages_weight_one_sixteenth);
  RUN_TEST(test_smoothed_pace_reinits_after_stale_gap);
  RUN_TEST(test_chase_starts_with_head_start);
  RUN_TEST(test_lead_holds_before_any_pace);
  RUN_TEST(test_lead_shrinks_by_the_distance_gap_when_behind);
  RUN_TEST(test_lead_grows_by_the_distance_gap_when_ahead);
  RUN_TEST(test_lead_tracks_exact_target_pace);
  RUN_TEST(test_small_shortfall_moves_the_lead);
  RUN_TEST(test_a_short_walk_costs_meters_not_the_race);
  RUN_TEST(test_message_rate_does_not_change_the_chase);
  RUN_TEST(test_stale_pace_freezes_the_chase);
  RUN_TEST(test_short_gap_holds_then_continues_from_base);
  RUN_TEST(test_long_gap_is_forgiven);
  RUN_TEST(test_first_pace_costs_nothing);
  RUN_TEST(test_resume_rebases_at_the_next_pace);
  RUN_TEST(test_ten_second_gap_near_catch_holds_then_charges);
  RUN_TEST(test_sixty_second_gap_costs_nothing);
  RUN_TEST(test_huge_pace_does_not_crash);
  RUN_TEST(test_advance_without_new_pace_holds);
  RUN_TEST(test_not_chasing_tracks_then_chasing_continues);
  RUN_TEST(test_chase_holds_when_not_chasing);
  RUN_TEST(test_target_change_rebases_without_jumping);
  RUN_TEST(test_a_run_without_a_chase_is_not_judged);
  RUN_TEST(test_stalker_close_is_a_small_lead_or_a_catch);
  RUN_TEST(test_getting_caught_is_reported_once);
  RUN_TEST(test_a_wobble_at_zero_is_one_catch);
  RUN_TEST(test_breaking_free_then_caught_again_counts_twice);
  RUN_TEST(test_reset_clears_catches);
  RUN_TEST(test_lead_never_goes_below_zero);
  RUN_TEST(test_lead_never_exceeds_the_cap);
  RUN_TEST(test_clamp_at_top_banks_no_surplus);
  RUN_TEST(test_clamp_at_zero_banks_no_deficit);
  RUN_TEST(test_closest_call_remembers_the_smallest_lead);
  RUN_TEST(test_adjust_target_decreases);
  RUN_TEST(test_adjust_target_increases);
  RUN_TEST(test_target_clamped_to_minimum);
  RUN_TEST(test_target_clamped_to_maximum);
  RUN_TEST(test_reset_starts_a_fresh_chase);
  RUN_TEST(test_set_target_preserves_current_pace);

  return UNITY_END();
}
