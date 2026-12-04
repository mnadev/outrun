#include "unity.h"

#include "../src/c/comm.h"
#include "../src/c/pace_engine.h"
#include "../src/c/plan.h"
#include "../src/c/run_session.h"
#include "../src/c/run_state.h"
#include "../src/c/run_summary.h"
#include "../src/c/settings.h"
#include "support/mock_watch.h"
#include "support/persist_stub.h"

#include <pebble.h> // the host stub, with the AppMessage fake

// Raw AppMessage keys (package.json order; comm.c's enum).
#define KEY_TARGET_PACE 1
#define KEY_COMMAND 3
#define KEY_CONNECTED 8
#define KEY_CURRENT_DISTANCE 9
#define KEY_PLAN_INDEX 11
#define KEY_PLAN_NAME 12
#define KEY_PLAN_SEG_COUNT 13
#define KEY_PLAN_DATA 14
#define KEY_PLAN_TOTAL 15
#define KEY_RUN_SUMMARY 17
#define KEY_GPS_STATE 18

void setUp(void) {
  persist_stub_reset();
  mock_watch_reset();
  mock_watch_install();
  fake_pebble_reset();
  settings_init();
  plan_store_init();
  plan_store_load_defaults();
  pace_engine_init(settings_get()->target_pace_sec_per_km);
  run_state_init();
  run_session_init();
  comm_init();
}

void tearDown(void) {}

static void deliver_int(uint32_t key, int32_t value) {
  DictionaryIterator message;
  fake_dict_clear(&message);
  dict_write_int32(&message, key, value);
  fake_app_message_deliver(&message);
}

// The phone takes everything queued.
static void deliver_all(void) {
  while (fake_outbox_in_flight()) {
    fake_outbox_finish(true);
  }
}

static const DictionaryIterator *last_sent(void) {
  return fake_outbox_sent(fake_outbox_sent_count() - 1);
}

static int32_t command_of(const DictionaryIterator *message) {
  Tuple *t = dict_find(message, KEY_COMMAND);
  return t ? t->value->int32 : -1;
}

static const uint8_t *summary_of(const DictionaryIterator *message) {
  Tuple *t = dict_find(message, KEY_RUN_SUMMARY);
  return t && t->length == RUN_SUMMARY_LEN ? t->value->data : NULL;
}

static void tick(int seconds) {
  for (int i = 0; i < seconds; i++) {
    mock_watch_advance(1);
    run_state_tick();
    run_session_tick();
  }
}

// A record told apart by its second byte (elapsed seconds).
static void record(uint8_t out[RUN_SUMMARY_LEN], uint8_t tag) {
  memset(out, 0, RUN_SUMMARY_LEN);
  out[0] = RUN_SUMMARY_VERSION;
  out[1] = tag;
}

void test_stopping_a_run_sends_its_record_with_the_stop(void) {
  run_session_prepare_quick();
  TEST_ASSERT_TRUE(run_session_start_quick());
  deliver_all();
  tick(12);
  run_state_stop();
  run_session_stop();
  const DictionaryIterator *stop = last_sent();
  TEST_ASSERT_EQUAL_INT32(CMD_STOP, command_of(stop));
  const uint8_t *summary = summary_of(stop);
  TEST_ASSERT_NOT_NULL(summary);
  TEST_ASSERT_EQUAL_UINT8(RUN_SUMMARY_VERSION, summary[0]);
  TEST_ASSERT_EQUAL_UINT8(12, summary[1]); // elapsed seconds
}

void test_a_retried_stop_never_carries_a_later_runs_record(void) {
  uint8_t first[RUN_SUMMARY_LEN];
  uint8_t second[RUN_SUMMARY_LEN];
  record(first, 11);
  record(second, 22);
  comm_send_stop(first); // goes out at once, with its record
  TEST_ASSERT_EQUAL_UINT8(11, summary_of(last_sent())[1]);
  comm_send_stop(second); // a later run stops while the first is in flight
  fake_outbox_finish(false); // the phone was out of reach: retry
  // The retry goes without a record (the phone uses its own numbers)...
  TEST_ASSERT_EQUAL_INT32(CMD_STOP, command_of(last_sent()));
  TEST_ASSERT_NULL(summary_of(last_sent()));
  fake_outbox_finish(true);
  // ...and the later STOP carries its own.
  TEST_ASSERT_EQUAL_INT32(CMD_STOP, command_of(last_sent()));
  TEST_ASSERT_EQUAL_UINT8(22, summary_of(last_sent())[1]);
}

void test_stops_waiting_behind_another_send_keep_their_own_records(void) {
  uint8_t first[RUN_SUMMARY_LEN];
  uint8_t second[RUN_SUMMARY_LEN];
  record(first, 11);
  record(second, 22);
  comm_send_command(CMD_START); // in flight
  comm_send_stop(first);
  comm_send_stop(second);
  fake_outbox_finish(true);
  TEST_ASSERT_NULL(summary_of(last_sent())); // the older STOP: no record
  fake_outbox_finish(true);
  TEST_ASSERT_EQUAL_UINT8(22, summary_of(last_sent())[1]);
}

void test_a_stop_without_a_record_sends_none(void) {
  comm_send_stop(NULL);
  TEST_ASSERT_EQUAL_INT32(CMD_STOP, command_of(last_sent()));
  TEST_ASSERT_NULL(summary_of(last_sent()));
}

void test_phone_distance_reaches_the_run_and_negatives_are_ignored(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  deliver_all();
  deliver_int(KEY_CURRENT_DISTANCE, 500);
  TEST_ASSERT_EQUAL_UINT32(500, run_state_get_stats()->distance_meters);
  deliver_int(KEY_CURRENT_DISTANCE, -5);
  TEST_ASSERT_EQUAL_UINT32(500, run_state_get_stats()->distance_meters);
}

void test_a_phone_app_starting_mid_run_is_told_to_resume(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  deliver_all();
  int before = fake_outbox_sent_count();
  deliver_int(KEY_CONNECTED, 1);
  TEST_ASSERT_GREATER_THAN_INT(before, fake_outbox_sent_count());
  TEST_ASSERT_EQUAL_INT32(CMD_RESUME, command_of(last_sent()));
  deliver_all(); // then the target, so it judges the right pace
  TEST_ASSERT_NOT_NULL(dict_find(last_sent(), KEY_TARGET_PACE));
}

void test_a_phone_app_starting_before_a_run_is_told_nothing(void) {
  deliver_int(KEY_CONNECTED, 1);
  TEST_ASSERT_EQUAL_INT(0, fake_outbox_sent_count());
}

void test_the_phones_gps_state_reaches_the_run(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  deliver_all();
  deliver_int(KEY_GPS_STATE, GPS_STATE_OFF);
  TEST_ASSERT_EQUAL(PHONE_GPS_OFF, run_session_phone_gps());
  deliver_int(KEY_GPS_STATE, GPS_STATE_SEARCHING);
  TEST_ASSERT_EQUAL(PHONE_GPS_OK, run_session_phone_gps());
}

static void deliver_one_plan(void) {
  uint8_t packed[] = {0x09, 0x05, 0x00, 0x2C, 0x01, 0x4A, 0x01};
  DictionaryIterator message;
  fake_dict_clear(&message);
  dict_write_int32(&message, KEY_PLAN_TOTAL, 1);
  dict_write_int32(&message, KEY_PLAN_INDEX, 0);
  fake_dict_write_cstring(&message, KEY_PLAN_NAME, "Short");
  dict_write_int32(&message, KEY_PLAN_SEG_COUNT, 1);
  dict_write_data(&message, KEY_PLAN_DATA, packed, sizeof(packed));
  fake_app_message_deliver(&message);
}

void test_plans_arrive_between_runs_but_not_during_one(void) {
  run_session_prepare_quick();
  run_session_start_quick();
  deliver_all();
  uint8_t during = plan_store_count();
  deliver_one_plan();
  TEST_ASSERT_EQUAL_UINT8(during, plan_store_count()); // ignored mid-run
  run_state_stop();
  run_session_stop();
  deliver_one_plan();
  TEST_ASSERT_EQUAL_UINT8(1, plan_store_count());
  TEST_ASSERT_EQUAL_STRING("Short", plan_store_get(0)->name);
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_stopping_a_run_sends_its_record_with_the_stop);
  RUN_TEST(test_a_retried_stop_never_carries_a_later_runs_record);
  RUN_TEST(test_stops_waiting_behind_another_send_keep_their_own_records);
  RUN_TEST(test_a_stop_without_a_record_sends_none);
  RUN_TEST(test_phone_distance_reaches_the_run_and_negatives_are_ignored);
  RUN_TEST(test_a_phone_app_starting_mid_run_is_told_to_resume);
  RUN_TEST(test_a_phone_app_starting_before_a_run_is_told_nothing);
  RUN_TEST(test_the_phones_gps_state_reaches_the_run);
  RUN_TEST(test_plans_arrive_between_runs_but_not_during_one);
  return UNITY_END();
}
