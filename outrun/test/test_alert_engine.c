/**
 * test_alert_engine.c - Unit tests for alert engine
 */

#include "../src/c/alert_engine.h"
#include "unity/unity.h"

static AlertState s_state;

void setUp(void) { alert_engine_init(&s_state); }

void tearDown(void) {}

static AlertInput make_input(int32_t pace, uint8_t hr) {
  AlertInput input;
  input.pace_alerts_enabled = true;
  input.hr_alerts_enabled = true;
  input.pace_lo_sec_per_km = 290;
  input.pace_hi_sec_per_km = 310;
  input.hr_lo = 120;
  input.hr_hi = 150;
  input.current_pace_sec_per_km = pace;
  input.current_hr = hr;
  input.hr_available = true;
  return input;
}

void test_check_pace_too_slow(void) {
  AlertInput input = make_input(320, 130);
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_SLOW, alert_engine_check(&input));
}

void test_check_pace_too_fast(void) {
  AlertInput input = make_input(280, 130);
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_FAST, alert_engine_check(&input));
}

void test_check_hr_takes_priority(void) {
  AlertInput input = make_input(320, 160);
  TEST_ASSERT_EQUAL(ALERT_HR_TOO_HIGH, alert_engine_check(&input));
}

void test_debounce_requires_five_seconds(void) {
  AlertInput input = make_input(320, 130);

  for (int i = 0; i < 4; i++) {
    TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_tick(&s_state, &input));
  }

  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_SLOW, alert_engine_tick(&s_state, &input));
}

void test_repeat_waits_twenty_seconds(void) {
  AlertInput input = make_input(320, 130);

  for (int i = 0; i < 5; i++) {
    alert_engine_tick(&s_state, &input);
  }
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_SLOW, s_state.last_fired);

  for (int i = 0; i < 19; i++) {
    TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_tick(&s_state, &input));
  }

  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_SLOW, alert_engine_tick(&s_state, &input));
}

void test_re_excursion_fires_after_five_seconds(void) {
  AlertInput slow = make_input(320, 130);
  AlertInput in_band = make_input(300, 130);

  for (int i = 0; i < 5; i++) {
    alert_engine_tick(&s_state, &slow);
  }
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_SLOW, s_state.last_fired);

  for (int i = 0; i < 3; i++) {
    alert_engine_tick(&s_state, &in_band);
  }

  for (int i = 0; i < 4; i++) {
    TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_tick(&s_state, &slow));
  }
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_SLOW, alert_engine_tick(&s_state, &slow));
}

void test_type_switch_restarts_debounce(void) {
  AlertInput slow = make_input(320, 130);
  AlertInput fast = make_input(280, 130);

  for (int i = 0; i < 3; i++) {
    TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_tick(&s_state, &slow));
  }

  for (int i = 0; i < 4; i++) {
    TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_tick(&s_state, &fast));
  }
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_FAST, alert_engine_tick(&s_state, &fast));
}

void test_boundary_pace_is_in_band(void) {
  AlertInput at_hi = make_input(310, 130);
  AlertInput at_lo = make_input(290, 130);
  TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_check(&at_hi));
  TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_check(&at_lo));
}

void test_hr_unavailable_skips_hr_alerts(void) {
  AlertInput input = make_input(320, 160);
  input.hr_available = false;
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_SLOW, alert_engine_check(&input));
}

void test_sustained_alert_repeats_without_gaps(void) {
  AlertInput input = make_input(320, 130);
  int fire_ticks[600];
  int fire_count = 0;

  for (int i = 0; i < 600; i++) {
    if (alert_engine_tick(&s_state, &input) != ALERT_NONE) {
      fire_ticks[fire_count++] = i;
    }
  }

  TEST_ASSERT_TRUE(fire_count > 1);
  // First fire on the debounce point (5th tick), then every repeat window.
  TEST_ASSERT_EQUAL(ALERT_DEBOUNCE_SEC - 1, fire_ticks[0]);
  for (int i = 1; i < fire_count; i++) {
    TEST_ASSERT_EQUAL(ALERT_REPEAT_SEC, fire_ticks[i] - fire_ticks[i - 1]);
  }
}

void test_pace_hysteresis_holds_until_three_inside(void) {
  AlertInput slow = make_input(320, 130);
  for (int i = 0; i < 5; i++) {
    alert_engine_tick(&s_state, &slow);
  }
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_SLOW, s_state.last_fired);

  // Just inside the band (309 vs hi 310) is still pending: not cleared.
  AlertInput edge = make_input(309, 130);
  TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_check(&edge));
  alert_engine_tick(&s_state, &edge);
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_SLOW, s_state.pending_alert);

  // 3 s/km inside (307) clears.
  AlertInput clear = make_input(307, 130);
  TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_tick(&s_state, &clear));
  TEST_ASSERT_EQUAL(ALERT_NONE, s_state.pending_alert);
}

void test_band_narrower_than_the_margins_clears_inside(void) {
  // A 4 s/km band would invert once narrowed by 3 each side and never
  // clear; it gets no hysteresis instead, so back inside means cleared.
  AlertInput slow = make_input(320, 130);
  slow.pace_lo_sec_per_km = 300;
  slow.pace_hi_sec_per_km = 304;
  for (int i = 0; i < 5; i++) {
    alert_engine_tick(&s_state, &slow);
  }
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_SLOW, s_state.last_fired);
  AlertInput inside = slow;
  inside.current_pace_sec_per_km = 303;
  TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_tick(&s_state, &inside));
  TEST_ASSERT_EQUAL(ALERT_NONE, s_state.pending_alert);
}

void test_fast_hysteresis_holds_until_three_inside(void) {
  AlertInput fast = make_input(280, 130);
  for (int i = 0; i < 5; i++) {
    alert_engine_tick(&s_state, &fast);
  }
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_FAST, s_state.last_fired);

  AlertInput edge = make_input(291, 130); // lo 290, 1 inside
  alert_engine_tick(&s_state, &edge);
  TEST_ASSERT_EQUAL(ALERT_PACE_TOO_FAST, s_state.pending_alert);

  AlertInput clear = make_input(293, 130); // 3 inside clears
  TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_tick(&s_state, &clear));
  TEST_ASSERT_EQUAL(ALERT_NONE, s_state.pending_alert);
}

void test_hr_hysteresis_needs_two_bpm(void) {
  AlertInput high = make_input(300, 160);
  for (int i = 0; i < 5; i++) {
    alert_engine_tick(&s_state, &high);
  }
  TEST_ASSERT_EQUAL(ALERT_HR_TOO_HIGH, s_state.last_fired);

  AlertInput edge = make_input(300, 149); // hi 150, 1 inside still pending
  alert_engine_tick(&s_state, &edge);
  TEST_ASSERT_EQUAL(ALERT_HR_TOO_HIGH, s_state.pending_alert);

  AlertInput clear = make_input(300, 148); // 2 inside clears
  TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_tick(&s_state, &clear));
}

void test_stale_input_clears_despite_hysteresis(void) {
  AlertInput slow = make_input(320, 130);
  for (int i = 0; i < 5; i++) {
    alert_engine_tick(&s_state, &slow);
  }
  // Pace 0 = no live pace: clears at once (run_session feeds 0 when stale).
  AlertInput stale = make_input(0, 130);
  TEST_ASSERT_EQUAL(ALERT_NONE, alert_engine_tick(&s_state, &stale));
  TEST_ASSERT_EQUAL(ALERT_NONE, s_state.pending_alert);
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_check_pace_too_slow);
  RUN_TEST(test_check_pace_too_fast);
  RUN_TEST(test_check_hr_takes_priority);
  RUN_TEST(test_debounce_requires_five_seconds);
  RUN_TEST(test_repeat_waits_twenty_seconds);
  RUN_TEST(test_re_excursion_fires_after_five_seconds);
  RUN_TEST(test_type_switch_restarts_debounce);
  RUN_TEST(test_boundary_pace_is_in_band);
  RUN_TEST(test_hr_unavailable_skips_hr_alerts);
  RUN_TEST(test_sustained_alert_repeats_without_gaps);
  RUN_TEST(test_pace_hysteresis_holds_until_three_inside);
  RUN_TEST(test_band_narrower_than_the_margins_clears_inside);
  RUN_TEST(test_fast_hysteresis_holds_until_three_inside);
  RUN_TEST(test_hr_hysteresis_needs_two_bpm);
  RUN_TEST(test_stale_input_clears_despite_hysteresis);
  return UNITY_END();
}
