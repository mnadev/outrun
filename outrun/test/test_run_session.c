/**
 * test_run_session.c - Run lifecycle: starting, pausing, plans, the chase.
 */

#include "../src/c/comm.h"
#include "../src/c/haptic_patterns.h"
#include "../src/c/pace_engine.h"
#include "../src/c/plan.h"
#include "../src/c/run_session.h"
#include "../src/c/run_state.h"
#include "../src/c/run_summary.h"
#include "../src/c/settings.h"
#include "support/comm_stub.h"
#include "support/mock_watch.h"
#include "support/persist_stub.h"
#include "unity/unity.h"

// Default plans: 0 Easy Run (20 min, pace 5:00-5:30), 1 Tempo (5 min warmup
// with no target, 15 min at 4:45-5:00, 5 min cooldown), 2 Zone 2 (HR).
#define PLAN_EASY 0
#define PLAN_TEMPO 1

// Phone distance integral, kept consistent with the fed pace like the real
// phone (pace and distance arrive together).
static double s_test_dist;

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
  s_test_dist = 0;
}

void tearDown(void) {}

// One second of running: the clock moves, a GPS pace may arrive, the run ticks.
static void second(int32_t pace) {
  mock_watch_advance(1);
  run_state_tick();
  if (pace > 0) {
    s_test_dist += 1000.0 / pace;
    run_state_set_distance((uint32_t)s_test_dist);
    pace_engine_update(pace, run_state_get_stats()->elapsed_seconds);
  }
  run_session_tick();
}

static void seconds(int n, int32_t pace) {
  for (int i = 0; i < n; i++) {
    second(pace);
  }
}

// One second with an explicit phone distance (the phone's cumulative GPS
// meters), delivered the way comm.c's inbox handler delivers it: pace first,
// then distance, then the tick.
static void feed_phone(uint32_t phone_m, int32_t pace) {
  mock_watch_advance(1);
  run_state_tick();
  if (pace > 0) {
    pace_engine_update(pace, run_state_get_stats()->elapsed_seconds);
  }
  run_session_set_phone_distance(phone_m);
  run_session_tick();
}

// Feed `n` seconds on the 5:00/km target: the phone gains 10 m every 3 s, so
// pace and distance stay consistent like the real phone. Returns the phone
// distance after the last second.
static uint32_t feed_on_target(uint32_t phone_m, int n) {
  for (int i = 1; i <= n; i++) {
    int r = i % 3;
    phone_m += (uint32_t)(r == 0 ? 4 : 3); // 3, 3, 4: 10 m every 3 s
    feed_phone(phone_m, 300);
  }
  return phone_m;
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

void test_a_restarted_phone_is_told_the_run_goes_on(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  seconds(3, 300);
  comm_stub_reset();
  run_session_phone_ready();
  TEST_ASSERT_EQUAL(CMD_RESUME, comm_stub_last_command());
  TEST_ASSERT_EQUAL_INT32(pace_engine_get_data()->target_pace_sec_per_km,
                          comm_stub_last_target_pace());
}

void test_a_restarted_phone_during_auto_pause_tracks_again(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  run_session_set_moving(false);
  seconds(10, 0);
  TEST_ASSERT_TRUE(run_session_is_auto_paused());
  comm_stub_reset();
  run_session_phone_ready();
  TEST_ASSERT_EQUAL(CMD_RESUME, comm_stub_last_command());
}

void test_a_restarted_phone_leaves_a_manual_pause_alone(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  seconds(3, 300);
  run_session_pause();
  comm_stub_reset();
  run_session_phone_ready();
  TEST_ASSERT_EQUAL(0, comm_stub_command_count());
}

void test_a_phone_starting_before_a_run_is_told_nothing(void) {
  run_session_prepare_quick();
  comm_stub_reset();
  run_session_phone_ready();
  TEST_ASSERT_EQUAL(0, comm_stub_command_count());
}

void test_phone_gps_silence_and_off(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  run_session_note_phone_gps(0); // a report
  TEST_ASSERT_EQUAL(PHONE_GPS_OK, run_session_phone_gps());
  seconds(14, 0);
  TEST_ASSERT_EQUAL(PHONE_GPS_OK, run_session_phone_gps());
  seconds(1, 0); // 15 s without a word: its GPS isn't running
  TEST_ASSERT_EQUAL(PHONE_GPS_SILENT, run_session_phone_gps());
  run_session_note_phone_gps(GPS_STATE_SEARCHING); // no fix, but alive
  TEST_ASSERT_EQUAL(PHONE_GPS_OK, run_session_phone_gps());
  run_session_note_phone_gps(GPS_STATE_OFF);
  TEST_ASSERT_EQUAL(PHONE_GPS_OFF, run_session_phone_gps());
}

void test_a_new_run_starts_with_the_phone_gps_trusted(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  seconds(20, 0);
  TEST_ASSERT_EQUAL(PHONE_GPS_SILENT, run_session_phone_gps());
  run_state_stop();
  run_session_stop();
  run_state_reset();
  run_session_prepare_quick();
  run_session_start_quick();
  TEST_ASSERT_EQUAL(PHONE_GPS_OK, run_session_phone_gps());
}

// --- The watch's pedometer ----------------------------------------------------

static uint32_t s_day_steps;
static uint32_t s_phone_m;

// A second with a phone report (pace and distance) and the pedometer.
static void report_second(uint32_t metres, uint32_t steps) {
  s_phone_m += metres;
  s_day_steps += steps;
  mock_watch_set_steps(s_day_steps);
  feed_phone(s_phone_m, 333);
}

// A second without the phone (a GPS gap), the pedometer still counting.
static void gap_second(uint32_t steps) {
  s_day_steps += steps;
  mock_watch_set_steps(s_day_steps);
  mock_watch_advance(1);
  run_state_tick();
  run_session_tick();
}

static void start_with_stride(void) {
  s_day_steps = 5000;
  s_phone_m = 0;
  mock_watch_set_steps(s_day_steps);
  run_session_prepare_quick();
  run_session_start_quick();
  for (int i = 0; i < 40; i++) {
    report_second(3, 3); // 3 m a second in 3 steps: a 1 m stride
  }
}

void test_steps_keep_the_distance_moving_through_a_gps_gap(void) {
  start_with_stride();
  uint32_t before = run_state_get_stats()->distance_meters;
  for (int i = 0; i < 20; i++) {
    gap_second(3);
  }
  TEST_ASSERT_EQUAL_UINT32(before + 60, run_state_get_stats()->distance_meters);
  // The phone is back with the straight line across a bend (45 m): the
  // steps' 60 m stand, and the run counts on from there.
  report_second(45, 3);
  uint32_t after = run_state_get_stats()->distance_meters;
  TEST_ASSERT_EQUAL_UINT32(before + 60, after);
  report_second(3, 3);
  TEST_ASSERT_EQUAL_UINT32(after + 3, run_state_get_stats()->distance_meters);
}

void test_a_longer_straight_line_beats_the_steps(void) {
  start_with_stride();
  uint32_t before = run_state_get_stats()->distance_meters;
  for (int i = 0; i < 10; i++) {
    gap_second(2); // short steps: 20 m
  }
  report_second(35, 3); // the phone measured 35 m across the gap
  TEST_ASSERT_EQUAL_UINT32(before + 35, run_state_get_stats()->distance_meters);
}

void test_no_stride_no_bridge(void) {
  s_day_steps = 100;
  mock_watch_set_steps(s_day_steps);
  run_session_prepare_quick();
  run_session_start_quick();
  for (int i = 0; i < 10; i++) {
    gap_second(3); // no GPS yet: nothing to calibrate a stride from
  }
  TEST_ASSERT_EQUAL_UINT32(0, run_state_get_stats()->distance_meters);
}

void test_a_running_cadence_keeps_the_run_going(void) {
  start_with_stride();
  // The phone's GPS thinks you stopped, but the watch counts 180 steps a
  // minute: no auto-pause.
  run_session_set_moving(false);
  for (int i = 0; i < 10; i++) {
    report_second(3, 3);
  }
  TEST_ASSERT_EQUAL(RUN_ACTIVE, run_state_get());
  // Really stopped: the steps end, and the auto-pause follows.
  for (int i = 0; i < 15; i++) {
    report_second(0, 0);
  }
  TEST_ASSERT_EQUAL(RUN_PAUSED, run_state_get());
}

void test_the_record_carries_the_average_cadence(void) {
  start_with_stride(); // 40 s at 3 steps a second
  run_state_stop();
  run_session_stop();
  const uint8_t *summary = comm_stub_run_summary();
  TEST_ASSERT_NOT_NULL(summary);
  TEST_ASSERT_UINT8_WITHIN(5, 180, summary[28]);
}

void test_auto_pause_and_resume_buzz(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  run_session_set_moving(false);
  seconds(10, 0);
  TEST_ASSERT_EQUAL(RUN_PAUSED, run_state_get());
  TEST_ASSERT_TRUE(run_session_is_auto_paused());
  TEST_ASSERT_TRUE(last_pattern_is(HAPTIC_RUN_PAUSED));

  // Resume needs two consecutive moving reports: one blip is not enough.
  run_session_set_moving(true);
  TEST_ASSERT_EQUAL(RUN_PAUSED, run_state_get());
  run_session_set_moving(true);
  TEST_ASSERT_EQUAL(RUN_ACTIVE, run_state_get());
  TEST_ASSERT_TRUE(last_pattern_is(HAPTIC_RUN_RESUMED));
}

void test_isolated_blip_does_not_resume_run(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  run_session_set_moving(false);
  seconds(10, 0);
  TEST_ASSERT_TRUE(run_session_is_auto_paused());

  run_session_set_moving(true); // blip
  run_session_set_moving(false); // still: streak resets
  run_session_set_moving(true); // blip again, still no resume
  TEST_ASSERT_EQUAL(RUN_PAUSED, run_state_get());
  TEST_ASSERT_TRUE(run_session_is_auto_paused());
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
  // The STOP carries the watch's record of the finished plan.
  const uint8_t *summary = comm_stub_run_summary();
  TEST_ASSERT_NOT_NULL(summary);
  TEST_ASSERT_EQUAL_UINT8(RUN_SUMMARY_VERSION, summary[0]);
  TEST_ASSERT_EQUAL_UINT8(run_state_get_stats()->elapsed_seconds, summary[1]);
  TEST_ASSERT_EQUAL_HEX8(0x06, summary[15] & 0x06); // planned, completed
  TEST_ASSERT_EQUAL_UINT8(0, summary[16]);          // plan slot 0
}

void test_a_distance_jump_over_short_steps_keeps_the_rest(void) {
  // 100 m, 100 m recovery, then 1000 m.
  static const uint8_t plan[] = {
    0x0D, 0x64, 0x00, 0x2C, 0x01, 0x4A, 0x01,
    0x06, 0x64, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0D, 0xE8, 0x03, 0x2C, 0x01, 0x4A, 0x01,
  };
  TEST_ASSERT_TRUE(plan_store_add(3, "Short", 3, plan, sizeof(plan)));
  run_session_prepare_planned(3);
  TEST_ASSERT_TRUE(run_session_start_planned(3));
  feed_phone(40, 300);
  // A GPS gap's straight line crosses two step ends in one tick.
  feed_phone(250, 300);
  TEST_ASSERT_EQUAL_UINT8(2, run_session_get_progress()->segment_index);
  TEST_ASSERT_EQUAL_UINT32(50, run_session_get_progress()->segment_distance_m);
  // The new step counts on from the carried start.
  feed_phone(260, 300);
  TEST_ASSERT_EQUAL_UINT32(60, run_session_get_progress()->segment_distance_m);
}

void test_each_plan_step_tells_the_phone_its_target(void) {
  // 5 s at a 5:00-5:30 pace target, then 5 s with no target.
  uint8_t packed[] = {0x09, 0x05, 0x00, 0x2C, 0x01, 0x4A, 0x01,
                      0x02, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00};
  TEST_ASSERT_TRUE(plan_store_add(0, "Steps", 2, packed, sizeof(packed)));
  run_session_prepare_planned(0);
  run_session_start_planned(0);
  TEST_ASSERT_EQUAL_INT32(315, comm_stub_last_target_pace());
  seconds(6, 300);
  TEST_ASSERT_EQUAL_INT32(0, comm_stub_last_target_pace());
}

// --- Phone restarts and clawbacks --------------------------------------------

// Two distance steps at a 5:00-5:30 target: 300 m, then 1000 m. Packs as
// RUN label + DISTANCE end + PACE target (flags 0x0D).
static const uint8_t s_restart_plan[] = {
  0x0D, 0x2C, 0x01, 0x2C, 0x01, 0x4A, 0x01,
  0x0D, 0xE8, 0x03, 0x2C, 0x01, 0x4A, 0x01,
};

void test_phone_restart_mid_plan_keeps_the_run(void) {
  TEST_ASSERT_TRUE(plan_store_add(3, "Restart", 2, s_restart_plan,
                                  sizeof(s_restart_plan)));
  run_session_prepare_planned(3);
  TEST_ASSERT_TRUE(run_session_start_planned(3));

  (void)feed_on_target(0, 96); // 320 m, segment 2 started at 300
  feed_phone(321, 300);
  TEST_ASSERT_EQUAL_UINT8(1, run_session_get_progress()->segment_index);
  TEST_ASSERT_EQUAL_UINT32(321, run_state_get_stats()->distance_meters);

  // The phone app restarts and counts from ~0 again: the run carries on from
  // 321 m instead of wrapping the segment math and completing the plan.
  run_session_set_phone_distance(10);
  mock_watch_advance(1);
  run_state_tick();
  run_session_tick();
  TEST_ASSERT_EQUAL_UINT32(321, run_state_get_stats()->distance_meters);
  TEST_ASSERT_EQUAL(RUN_ACTIVE, run_state_get());
  TEST_ASSERT_EQUAL_UINT8(1, run_session_get_progress()->segment_index);
  TEST_ASSERT_FALSE(run_session_get_progress()->completed);

  // The phone re-counts at running rate: the run grows with it, no completion.
  (void)feed_on_target(10, 15); // phone 60 m, run 311 + 60
  TEST_ASSERT_EQUAL_UINT32(371, run_state_get_stats()->distance_meters);
  TEST_ASSERT_EQUAL_UINT8(1, run_session_get_progress()->segment_index);
  TEST_ASSERT_FALSE(run_session_get_progress()->completed);
  TEST_ASSERT_EQUAL(RUN_ACTIVE, run_state_get());
}

void test_phone_restart_early_holds_then_recounts(void) {
  run_session_prepare_quick();
  TEST_ASSERT_TRUE(run_session_start_quick());

  (void)feed_on_target(0, 15); // 50 m on target
  int32_t lead_before = pace_engine_get_data()->distance_from_killer;
  TEST_ASSERT_EQUAL_UINT32(50, run_state_get_stats()->distance_meters);

  // Phone restart back to 0: the run holds at 50 m...
  run_session_set_phone_distance(0);
  TEST_ASSERT_EQUAL_UINT32(50, run_state_get_stats()->distance_meters);

  // ...and while the phone re-counts, the stalker gains nothing extra: pace
  // and distance stay consistent, so the lead holds.
  (void)feed_on_target(0, 15);
  TEST_ASSERT_EQUAL_UINT32(100, run_state_get_stats()->distance_meters);
  TEST_ASSERT_INT_WITHIN(5, lead_before,
                         pace_engine_get_data()->distance_from_killer);
}

void test_phone_clawback_holds_then_resumes(void) {
  run_session_prepare_quick();
  TEST_ASSERT_TRUE(run_session_start_quick());

  (void)feed_on_target(0, 30); // 100 m
  TEST_ASSERT_EQUAL_UINT32(100, run_state_get_stats()->distance_meters);

  // A 10 m clawback (the phone reverted a provisional credit): hold until
  // the phone climbs back, then carry on.
  feed_phone(90, 300);
  TEST_ASSERT_EQUAL_UINT32(100, run_state_get_stats()->distance_meters);
  for (uint32_t p = 91; p <= 99; p++) {
    feed_phone(p, 300);
  }
  TEST_ASSERT_EQUAL_UINT32(100, run_state_get_stats()->distance_meters);
  feed_phone(100, 300);
  TEST_ASSERT_EQUAL_UINT32(100, run_state_get_stats()->distance_meters);
  feed_phone(101, 300);
  TEST_ASSERT_EQUAL_UINT32(101, run_state_get_stats()->distance_meters);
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
  RUN_TEST(test_a_restarted_phone_is_told_the_run_goes_on);
  RUN_TEST(test_a_restarted_phone_during_auto_pause_tracks_again);
  RUN_TEST(test_a_restarted_phone_leaves_a_manual_pause_alone);
  RUN_TEST(test_a_phone_starting_before_a_run_is_told_nothing);
  RUN_TEST(test_phone_gps_silence_and_off);
  RUN_TEST(test_a_new_run_starts_with_the_phone_gps_trusted);
  RUN_TEST(test_steps_keep_the_distance_moving_through_a_gps_gap);
  RUN_TEST(test_a_longer_straight_line_beats_the_steps);
  RUN_TEST(test_no_stride_no_bridge);
  RUN_TEST(test_a_running_cadence_keeps_the_run_going);
  RUN_TEST(test_the_record_carries_the_average_cadence);
  RUN_TEST(test_auto_pause_and_resume_buzz);
  RUN_TEST(test_isolated_blip_does_not_resume_run);
  RUN_TEST(test_pausing_during_auto_pause_holds_the_pause);
  RUN_TEST(test_plan_ready_screen_does_not_start_the_run);
  RUN_TEST(test_backing_out_of_a_plan_leaves_a_quick_run);
  RUN_TEST(test_warmup_without_a_target_does_not_chase);
  RUN_TEST(test_pace_step_chases);
  RUN_TEST(test_finishing_a_plan_stops_the_run_and_buzzes);
  RUN_TEST(test_each_plan_step_tells_the_phone_its_target);
  RUN_TEST(test_a_distance_jump_over_short_steps_keeps_the_rest);
  RUN_TEST(test_phone_restart_mid_plan_keeps_the_run);
  RUN_TEST(test_phone_restart_early_holds_then_recounts);
  RUN_TEST(test_phone_clawback_holds_then_resumes);
  return UNITY_END();
}
