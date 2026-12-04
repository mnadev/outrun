/**
 * test_readiness.c - The ready screen's HRV check: RMSSD, artifacts, and the
 * usual it is compared against.
 */

#include "../src/c/readiness.h"
#include "support/persist_stub.h"
#include "unity/unity.h"

void setUp(void) { persist_stub_reset(); }
void tearDown(void) {}

// Beats alternating a and b ms: every successive difference is |a - b|.
static bool feed(int beats, uint16_t a, uint16_t b) {
  bool done = false;
  for (int i = 0; i < beats; i++) {
    done = readiness_add_ppi(i % 2 ? b : a) || done;
  }
  return done;
}

void test_rmssd_shows_after_enough_beats(void) {
  readiness_begin();
  TEST_ASSERT_EQUAL(READINESS_READING, readiness_state());
  feed(READINESS_MIN_BEATS, 800, 840); // 29 differences: not yet
  TEST_ASSERT_EQUAL_UINT16(0, readiness_rmssd());
  feed(1, 800, 840); // 840 -> 800: the 30th
  TEST_ASSERT_EQUAL_UINT16(40, readiness_rmssd());
}

void test_a_full_reading_becomes_the_usual(void) {
  readiness_begin();
  TEST_ASSERT_EQUAL_UINT16(0, readiness_usual());
  TEST_ASSERT_TRUE(feed(READINESS_BEATS + 1, 800, 840));
  TEST_ASSERT_EQUAL(READINESS_DONE, readiness_state());
  TEST_ASSERT_EQUAL_UINT16(40, readiness_rmssd());
  TEST_ASSERT_FALSE(readiness_low()); // no usual to be low against yet
  // The next check is compared against it, and moves it a quarter.
  readiness_begin();
  TEST_ASSERT_EQUAL_UINT16(40, readiness_usual());
  feed(READINESS_BEATS + 1, 800, 830);
  TEST_ASSERT_EQUAL_UINT16(30, readiness_rmssd());
  TEST_ASSERT_TRUE(readiness_low()); // 30 < 85% of 40
  readiness_begin();
  TEST_ASSERT_EQUAL_UINT16(38, readiness_usual()); // 40 + (30 - 40) / 4
}

void test_artifacts_are_skipped(void) {
  readiness_begin();
  readiness_add_ppi(800);
  readiness_add_ppi(1000); // a jump of a quarter: a missed beat
  readiness_add_ppi(250);  // 240 bpm: not a heartbeat
  feed(READINESS_MIN_BEATS + 1, 820, 860);
  TEST_ASSERT_EQUAL_UINT16(40, readiness_rmssd()); // only the clean beats
}

void test_the_beat_after_an_artifact_starts_afresh(void) {
  readiness_begin();
  readiness_add_ppi(800);
  readiness_add_ppi(980); // over a fifth above the last: an artifact
  readiness_add_ppi(800); // within a fifth of the artifact, but no pair for it
  TEST_ASSERT_EQUAL_UINT16(0, readiness_beats());
  readiness_add_ppi(810);
  TEST_ASSERT_EQUAL_UINT16(1, readiness_beats());
}

void test_a_usual_no_reading_could_reach_is_dropped(void) {
  uint16_t junk = 0xFFFF;
  persist_stub_write_raw(READINESS_PERSIST_KEY, &junk, sizeof(junk));
  readiness_begin();
  TEST_ASSERT_EQUAL_UINT16(0, readiness_usual());
  feed(READINESS_BEATS + 1, 800, 830);
  TEST_ASSERT_FALSE(readiness_low()); // nothing to call it low against
  readiness_begin();
  TEST_ASSERT_EQUAL_UINT16(30, readiness_usual()); // a new usual
}

void test_ending_early_keeps_a_long_enough_reading(void) {
  readiness_begin();
  feed(READINESS_MIN_BEATS + 1, 800, 850);
  readiness_end();
  TEST_ASSERT_EQUAL(READINESS_DONE, readiness_state());
  readiness_begin();
  TEST_ASSERT_EQUAL_UINT16(50, readiness_usual());
}

void test_ending_too_early_keeps_nothing(void) {
  readiness_begin();
  feed(10, 800, 850);
  readiness_end();
  TEST_ASSERT_EQUAL(READINESS_OFF, readiness_state());
  readiness_begin();
  TEST_ASSERT_EQUAL_UINT16(0, readiness_usual());
}

void test_beats_after_the_reading_change_nothing(void) {
  readiness_begin();
  feed(READINESS_BEATS + 1, 800, 840);
  TEST_ASSERT_FALSE(readiness_add_ppi(1200));
  TEST_ASSERT_EQUAL_UINT16(40, readiness_rmssd());
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_rmssd_shows_after_enough_beats);
  RUN_TEST(test_a_full_reading_becomes_the_usual);
  RUN_TEST(test_artifacts_are_skipped);
  RUN_TEST(test_ending_early_keeps_a_long_enough_reading);
  RUN_TEST(test_ending_too_early_keeps_nothing);
  RUN_TEST(test_beats_after_the_reading_change_nothing);
  RUN_TEST(test_the_beat_after_an_artifact_starts_afresh);
  RUN_TEST(test_a_usual_no_reading_could_reach_is_dropped);
  return UNITY_END();
}
