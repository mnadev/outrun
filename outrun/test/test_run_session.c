/**
 * test_run_session.c - Run lifecycle: starting, pausing, plans, the chase.
 */

#include "../src/c/comm.h"
#include "../src/c/haptic_patterns.h"
#include "../src/c/pace_engine.h"
#include "../src/c/plan.h"
#include "../src/c/run_session.h"
#include "../src/c/run_state.h"
#include "../src/c/settings.h"
#include "support/comm_stub.h"
#include "support/mock_watch.h"
#include "support/persist_stub.h"
#include "unity/unity.h"

// Default plans: 0 Easy Run (20 min, pace 5:00-5:30), 1 Tempo (5 min warmup
// with no target, 15 min at 4:45-5:00, 5 min cooldown), 2 Zone 2 (HR).
#define PLAN_EASY 0
#define PLAN_TEMPO 1

void setUp(void) {
  persist_stub_reset();
  mock_watch_reset();
  mock_watch_install();
  comm_stub_reset();
  settings_init();
  plan_store_init();
  plan_store_load_defaults();
  pace_engine_init(settings_get()->target_pace_sec_per_km);
  run_state_init();
  run_session_init();
}

void tearDown(void) {}

// One second of running: the clock moves, a GPS pace may arrive, the run ticks.
static void second(int32_t pace) {
  mock_watch_advance(1);
  run_state_tick();
  if (pace > 0) {
    pace_engine_update(pace, run_state_get_stats()->elapsed_seconds);
  }
  run_session_tick();
}

static void seconds(int n, int32_t pace) {
  for (int i = 0; i < n; i++) {
    second(pace);
  }
}

static bool last_pattern_is(HapticEvent event) {
  return mock_watch_last_pattern() == haptic_pattern_for(event);
}

// --- Quick runs -------------------------------------------------------------

void test_ready_screen_shows_the_saved_target(void) {
  settings_set_target_pace(330);
  run_session_prepare_quick();
  TEST_ASSERT_EQUAL_INT32(330, pace_engine_get_data()->target_pace_sec_per_km);
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M,
                          pace_engine_get_data()->distance_from_killer);
  TEST_ASSERT_EQUAL(RUN_IDLE, run_state_get());
}

void test_quick_run_starts_with_the_target_picked_before_start(void) {
  run_session_prepare_quick();
  settings_set_target_pace(285); // UP on the ready screen saves the choice
  TEST_ASSERT_TRUE(run_session_start_quick());
  TEST_ASSERT_EQUAL_INT32(285, pace_engine_get_data()->target_pace_sec_per_km);
  TEST_ASSERT_EQUAL(CMD_START, comm_stub_last_command());
}

void test_quick_run_always_has_a_pace_target(void) {
  run_session_prepare_quick();
  TEST_ASSERT_TRUE(run_session_has_pace_target());
  run_session_start_quick();
  TEST_ASSERT_TRUE(run_session_has_pace_target());
}

void test_quick_run_after_a_plan_uses_the_saved_target(void) {
  run_session_prepare_planned(PLAN_EASY);
  run_session_start_planned(PLAN_EASY);
  run_state_stop();
  run_session_stop();
  run_state_reset();

  run_session_prepare_quick();
  TEST_ASSERT_EQUAL(SESSION_NONE, run_session_get_type());
  TEST_ASSERT_EQUAL_INT32(settings_get()->target_pace_sec_per_km,
                          pace_engine_get_data()->target_pace_sec_per_km);
}

void test_slow_running_lets_the_stalker_gain(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  seconds(60, 360); // 6:00/km against 5:00/km
  TEST_ASSERT_TRUE(pace_engine_get_data()->distance_from_killer < KILLER_START_LEAD_M);
}

void test_stale_pace_stops_pace_alerts(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  seconds(30, 420); // way too slow: alerts fire while the pace is live
  TEST_ASSERT_TRUE(mock_watch_play_count() > 0);

  // GPS drops out. After the pace goes stale, nothing should keep buzzing.
  seconds(PACE_STALE_SEC + 1, 0);
  uint32_t buzzes = mock_watch_play_count();
  seconds(120, 0);
  TEST_ASSERT_EQUAL_UINT32(buzzes, mock_watch_play_count());
}

void test_getting_caught_buzzes_once(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  seconds(240, 450); // 7:30/km against a 5:00/km stalker: caught ~90 s in
  TEST_ASSERT_EQUAL_INT32(0, pace_engine_get_data()->distance_from_killer);
  TEST_ASSERT_EQUAL_UINT32(1, mock_watch_play_count_of(haptic_pattern_for(HAPTIC_CAUGHT)));
}

// --- Pausing ----------------------------------------------------------------

void test_manual_pause_and_resume_tell_the_phone_and_buzz(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  seconds(3, 300);

  run_session_pause();
  TEST_ASSERT_EQUAL(RUN_PAUSED, run_state_get());
  TEST_ASSERT_EQUAL(CMD_PAUSE, comm_stub_last_command());
  TEST_ASSERT_TRUE(last_pattern_is(HAPTIC_RUN_PAUSED));

  run_session_resume();
  TEST_ASSERT_EQUAL(RUN_ACTIVE, run_state_get());
  TEST_ASSERT_EQUAL(CMD_RESUME, comm_stub_last_command());
  TEST_ASSERT_TRUE(last_pattern_is(HAPTIC_RUN_RESUMED));
}

void test_auto_pause_and_resume_buzz(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  run_session_set_moving(false);
  seconds(10, 0);
  TEST_ASSERT_EQUAL(RUN_PAUSED, run_state_get());
  TEST_ASSERT_TRUE(run_session_is_auto_paused());
  TEST_ASSERT_TRUE(last_pattern_is(HAPTIC_RUN_PAUSED));

  run_session_set_moving(true);
  TEST_ASSERT_EQUAL(RUN_ACTIVE, run_state_get());
  TEST_ASSERT_TRUE(last_pattern_is(HAPTIC_RUN_RESUMED));
}

void test_pausing_during_auto_pause_holds_the_pause(void) {
  // Stopped at a light (auto-paused), the runner presses BACK: that must hold
  // the run paused -- not end it, and not auto-resume when they walk off.
  run_session_prepare_quick();
  run_session_start_quick();
  run_session_set_moving(false);
  seconds(10, 0);
  TEST_ASSERT_TRUE(run_session_is_auto_paused());

  run_session_pause();
  TEST_ASSERT_EQUAL(RUN_PAUSED, run_state_get());
  TEST_ASSERT_FALSE(run_session_is_auto_paused());
  TEST_ASSERT_EQUAL(CMD_PAUSE, comm_stub_last_command());

  run_session_set_moving(true);
  TEST_ASSERT_EQUAL(RUN_PAUSED, run_state_get());
}

// --- Plans ------------------------------------------------------------------

void test_plan_ready_screen_does_not_start_the_run(void) {
  run_session_prepare_planned(PLAN_TEMPO);
  TEST_ASSERT_EQUAL(RUN_IDLE, run_state_get());
  TEST_ASSERT_EQUAL(SESSION_PLANNED, run_session_get_type());
  TEST_ASSERT_EQUAL_UINT8(PLAN_TEMPO, run_session_pending_plan_index());
  TEST_ASSERT_EQUAL(0, comm_stub_command_count());
  const PlanSegment *first = run_session_first_segment();
  TEST_ASSERT_NOT_NULL(first);
  TEST_ASSERT_EQUAL(SEG_LABEL_WARMUP, first->label);
}

void test_backing_out_of_a_plan_leaves_a_quick_run(void) {
  run_session_prepare_planned(PLAN_TEMPO);
  run_session_prepare_quick(); // BACK to home, then Quick Run
  TEST_ASSERT_TRUE(run_session_start_quick());
  TEST_ASSERT_FALSE(run_session_is_planned());
}

void test_warmup_without_a_target_does_not_chase(void) {
  run_session_prepare_planned(PLAN_TEMPO);
  TEST_ASSERT_TRUE(run_session_start_planned(PLAN_TEMPO));
  TEST_ASSERT_FALSE(run_session_has_pace_target());

  seconds(120, 420); // an easy jog, far slower than any target
  TEST_ASSERT_EQUAL_INT32(KILLER_START_LEAD_M,
                          pace_engine_get_data()->distance_from_killer);
}

void test_pace_step_chases(void) {
  run_session_prepare_planned(PLAN_EASY); // 5:00-5:30 band, target 5:15
  run_session_start_planned(PLAN_EASY);
  TEST_ASSERT_TRUE(run_session_has_pace_target());
  seconds(60, 400);
  TEST_ASSERT_TRUE(pace_engine_get_data()->distance_from_killer < KILLER_START_LEAD_M);
}

void test_finishing_a_plan_stops_the_run_and_buzzes(void) {
  // A 5-second plan with no target.
  uint8_t packed[] = {0x01, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00};
  TEST_ASSERT_TRUE(plan_store_add(0, "Blink", 1, packed, sizeof(packed)));
  run_session_prepare_planned(0);
  run_session_start_planned(0);

  seconds(6, 300);
  TEST_ASSERT_EQUAL(RUN_COMPLETE, run_state_get());
  TEST_ASSERT_EQUAL(CMD_STOP, comm_stub_last_command());
  TEST_ASSERT_TRUE(last_pattern_is(HAPTIC_PLAN_COMPLETE));
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_ready_screen_shows_the_saved_target);
  RUN_TEST(test_quick_run_starts_with_the_target_picked_before_start);
  RUN_TEST(test_quick_run_always_has_a_pace_target);
  RUN_TEST(test_quick_run_after_a_plan_uses_the_saved_target);
  RUN_TEST(test_slow_running_lets_the_stalker_gain);
  RUN_TEST(test_stale_pace_stops_pace_alerts);
  RUN_TEST(test_getting_caught_buzzes_once);
  RUN_TEST(test_manual_pause_and_resume_tell_the_phone_and_buzz);
  RUN_TEST(test_auto_pause_and_resume_buzz);
  RUN_TEST(test_pausing_during_auto_pause_holds_the_pause);
  RUN_TEST(test_plan_ready_screen_does_not_start_the_run);
  RUN_TEST(test_backing_out_of_a_plan_leaves_a_quick_run);
  RUN_TEST(test_warmup_without_a_target_does_not_chase);
  RUN_TEST(test_pace_step_chases);
  RUN_TEST(test_finishing_a_plan_stops_the_run_and_buzzes);
  return UNITY_END();
}
