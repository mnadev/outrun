/**
 * test_settings.c - Settings persistence (versioned blob) and unit-aware
 * target-pace stepping.
 */

#include "../src/c/settings.h"
#include "support/persist_stub.h"
#include "unity/unity.h"

#include <stddef.h>
#include <string.h>

void setUp(void) { persist_stub_reset(); }
void tearDown(void) {}

// --- Persistence -----------------------------------------------------------

void test_defaults_when_storage_empty(void) {
  settings_init();
  const AppSettings *s = settings_get();
  TEST_ASSERT_EQUAL_INT(UNITS_KM, s->units);
  TEST_ASSERT_EQUAL_INT32(DEFAULT_TARGET_PACE_SEC, s->target_pace_sec_per_km);
  TEST_ASSERT_EQUAL_UINT8(DEFAULT_HR_ZONE_LO, s->hr_zone_lo);
  TEST_ASSERT_EQUAL_UINT8(DEFAULT_HR_ZONE_HI, s->hr_zone_hi);
  TEST_ASSERT_TRUE(s->pace_alerts_enabled);
  TEST_ASSERT_TRUE(s->hr_alerts_enabled);
}

void test_persist_round_trip(void) {
  settings_init();
  settings_set_units(UNITS_MI);
  settings_set_target_pace(360);
  settings_set_hr_zone(130, 160);
  settings_set_pace_alerts(false);
  settings_set_accent(ACCENT_CYAN);

  // Re-init reads back the versioned blob (simulates relaunch).
  settings_init();
  const AppSettings *s = settings_get();
  TEST_ASSERT_EQUAL_INT(UNITS_MI, s->units);
  TEST_ASSERT_EQUAL_INT32(360, s->target_pace_sec_per_km);
  TEST_ASSERT_EQUAL_UINT8(130, s->hr_zone_lo);
  TEST_ASSERT_EQUAL_UINT8(160, s->hr_zone_hi);
  TEST_ASSERT_FALSE(s->pace_alerts_enabled);
  TEST_ASSERT_EQUAL_INT(ACCENT_CYAN, s->accent);
}

void test_accent_defaults_to_theme(void) {
  settings_init();
  TEST_ASSERT_EQUAL_INT(ACCENT_THEME, settings_get()->accent);
}

void test_accent_rejects_out_of_range(void) {
  settings_init();
  settings_set_accent(ACCENT_GREEN);
  settings_set_accent((AccentColor)999); // ignored
  TEST_ASSERT_EQUAL_INT(ACCENT_GREEN, settings_get()->accent);
}

void test_legacy_unversioned_blob_is_rejected(void) {
  // Simulate an older build that persisted a bare AppSettings (no magic).
  AppSettings legacy;
  legacy.units = UNITS_MI;
  legacy.target_pace_sec_per_km = 815;
  legacy.hr_zone_lo = 99;
  legacy.hr_zone_hi = 188;
  legacy.pace_alerts_enabled = false;
  legacy.hr_alerts_enabled = false;
  persist_stub_write_raw(SETTINGS_PERSIST_KEY, &legacy, sizeof(legacy));

  settings_init();
  const AppSettings *s = settings_get();
  // Must ignore the unversioned data and use safe defaults instead.
  TEST_ASSERT_EQUAL_INT(UNITS_KM, s->units);
  TEST_ASSERT_EQUAL_INT32(DEFAULT_TARGET_PACE_SEC, s->target_pace_sec_per_km);
}

void test_garbage_blob_is_rejected(void) {
  uint8_t junk[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  persist_stub_write_raw(SETTINGS_PERSIST_KEY, junk, sizeof(junk));

  settings_init();
  const AppSettings *s = settings_get();
  TEST_ASSERT_EQUAL_INT(UNITS_KM, s->units);
  TEST_ASSERT_EQUAL_INT32(DEFAULT_TARGET_PACE_SEC, s->target_pace_sec_per_km);
}

void test_max_hr_round_trip_and_clamp(void) {
  settings_init();
  TEST_ASSERT_EQUAL_UINT8(DEFAULT_MAX_HR, settings_get()->max_hr);
  settings_set_max_hr(182);
  settings_init();
  TEST_ASSERT_EQUAL_UINT8(182, settings_get()->max_hr);
  settings_set_max_hr(100);
  TEST_ASSERT_EQUAL_UINT8(MAX_HR_MIN, settings_get()->max_hr);
  settings_set_max_hr(250);
  TEST_ASSERT_EQUAL_UINT8(MAX_HR_MAX, settings_get()->max_hr);
}

void test_max_hr_fits_in_what_was_padding(void) {
  // So a v2 blob (without max_hr) has exactly the v3 size and is kept.
  TEST_ASSERT_EQUAL(sizeof(AppSettings), (offsetof(AppSettings, max_hr) + 3) / 4 * 4);
}

void test_v2_blob_keeps_its_settings_and_gains_max_hr(void) {
  // The persisted format: magic 'OU', version, then AppSettings.
  struct {
    uint16_t magic;
    uint16_t version;
    AppSettings settings;
  } v2;
  memset(&v2, 0, sizeof(v2));
  v2.magic = 0x4F55;
  v2.version = 2;
  v2.settings.units = UNITS_MI;
  v2.settings.target_pace_sec_per_km = 360;
  v2.settings.hr_zone_lo = 130;
  v2.settings.hr_zone_hi = 160;
  v2.settings.pace_alerts_enabled = true;
  v2.settings.hr_alerts_enabled = false;
  v2.settings.accent = ACCENT_CYAN;
  v2.settings.max_hr = 0xAA; // padding garbage in a v2 blob
  persist_stub_write_raw(SETTINGS_PERSIST_KEY, &v2, sizeof(v2));

  settings_init();
  const AppSettings *s = settings_get();
  TEST_ASSERT_EQUAL_INT(UNITS_MI, s->units);
  TEST_ASSERT_EQUAL_INT32(360, s->target_pace_sec_per_km);
  TEST_ASSERT_EQUAL_UINT8(130, s->hr_zone_lo);
  TEST_ASSERT_FALSE(s->hr_alerts_enabled);
  TEST_ASSERT_EQUAL_INT(ACCENT_CYAN, s->accent);
  TEST_ASSERT_EQUAL_UINT8(DEFAULT_MAX_HR, s->max_hr);
  // Saved back as v3: a relaunch reads the same.
  settings_init();
  TEST_ASSERT_EQUAL_INT(UNITS_MI, settings_get()->units);
  TEST_ASSERT_EQUAL_UINT8(DEFAULT_MAX_HR, settings_get()->max_hr);
}

void test_unknown_units_fall_back_to_km(void) {
  // A blob of the right size, magic and version whose units mean nothing.
  struct {
    uint16_t magic;
    uint16_t version;
    AppSettings settings;
  } v3;
  memset(&v3, 0, sizeof(v3));
  v3.magic = 0x4F55;
  v3.version = 3;
  v3.settings.units = (DistanceUnits)2;
  v3.settings.target_pace_sec_per_km = 360;
  v3.settings.hr_zone_lo = 130;
  v3.settings.hr_zone_hi = 160;
  v3.settings.max_hr = 180;
  persist_stub_write_raw(SETTINGS_PERSIST_KEY, &v3, sizeof(v3));

  settings_init();
  TEST_ASSERT_EQUAL_INT(UNITS_KM, settings_get()->units);
  TEST_ASSERT_EQUAL_INT32(360, settings_get()->target_pace_sec_per_km); // the rest stands
  TEST_ASSERT_EQUAL_UINT8(180, settings_get()->max_hr);
}

// --- HR-zone clamping ------------------------------------------------------

void test_hr_zone_preserves_width_at_high_clamp(void) {
  settings_init();
  // Step the band past the ceiling; width (30) must be kept, not shrunk.
  settings_set_hr_zone(210, 240);
  const AppSettings *s = settings_get();
  TEST_ASSERT_EQUAL_UINT8(HR_ZONE_MAX, s->hr_zone_hi);
  TEST_ASSERT_EQUAL_UINT8(HR_ZONE_MAX - 30, s->hr_zone_lo);
}

void test_hr_zone_preserves_width_at_low_clamp(void) {
  settings_init();
  settings_set_hr_zone(50, 80); // lo below the floor, width 30
  const AppSettings *s = settings_get();
  TEST_ASSERT_EQUAL_UINT8(HR_ZONE_MIN, s->hr_zone_lo);
  TEST_ASSERT_EQUAL_UINT8(HR_ZONE_MIN + 30, s->hr_zone_hi);
}

void test_hr_zone_rejects_inverted_band(void) {
  settings_init();
  settings_set_hr_zone(160, 130); // hi <= lo: ignored
  const AppSettings *s = settings_get();
  TEST_ASSERT_EQUAL_UINT8(DEFAULT_HR_ZONE_LO, s->hr_zone_lo);
  TEST_ASSERT_EQUAL_UINT8(DEFAULT_HR_ZONE_HI, s->hr_zone_hi);
}

// --- Unit-aware pace stepping ---------------------------------------------

void test_pace_step_km_is_full_seconds(void) {
  settings_init();
  settings_set_units(UNITS_KM);
  TEST_ASSERT_EQUAL_INT32(PACE_ADJUST_STEP_SEC,
                          settings_pace_step_to_sec_per_km(PACE_ADJUST_STEP_SEC));
  TEST_ASSERT_EQUAL_INT32(-PACE_ADJUST_STEP_SEC,
                          settings_pace_step_to_sec_per_km(-PACE_ADJUST_STEP_SEC));
}

void test_pace_step_mi_is_smaller_and_symmetric(void) {
  settings_init();
  settings_set_units(UNITS_MI);
  int32_t up = settings_pace_step_to_sec_per_km(PACE_ADJUST_STEP_SEC);
  int32_t down = settings_pace_step_to_sec_per_km(-PACE_ADJUST_STEP_SEC);
  // 15s/mile is a smaller sec/km change, and up/down are exact inverses.
  TEST_ASSERT_TRUE(up > 0 && up < PACE_ADJUST_STEP_SEC);
  TEST_ASSERT_EQUAL_INT32(up, -down);
}

void test_pace_step_mi_moves_display_by_about_one_step(void) {
  settings_init();
  settings_set_units(UNITS_MI);
  int32_t before = settings_display_pace(300);
  int32_t after =
      settings_display_pace(300 + settings_pace_step_to_sec_per_km(PACE_ADJUST_STEP_SEC));
  // The displayed min/mile value should move by ~15s, not ~24s as before.
  TEST_ASSERT_INT_WITHIN(2, PACE_ADJUST_STEP_SEC, after - before);
}

void test_step_target_pace_km_moves_display_exactly(void) {
  settings_init();
  settings_set_units(UNITS_KM);
  int32_t stepped = settings_step_target_pace(300, +1);
  TEST_ASSERT_EQUAL_INT32(315, stepped);
  TEST_ASSERT_EQUAL_INT32(15, settings_display_pace(stepped) -
                                    settings_display_pace(300));
  stepped = settings_step_target_pace(300, -1);
  TEST_ASSERT_EQUAL_INT32(285, stepped);
  TEST_ASSERT_EQUAL_INT32(-15, settings_display_pace(stepped) -
                                     settings_display_pace(300));
}

void test_step_target_pace_mi_moves_display_exactly(void) {
  settings_init();
  settings_set_units(UNITS_MI);
  // 300 up is reachable: 8:02 -> 8:17 exactly.
  int32_t up = settings_step_target_pace(300, +1);
  TEST_ASSERT_EQUAL_INT32(15, settings_display_pace(up) - settings_display_pace(300));
  // Down from the stepped value returns (no drift like the old 9s/km step).
  TEST_ASSERT_EQUAL_INT32(300, settings_step_target_pace(up, -1));
  // A pace whose -15 display is reachable moves down by exactly 15.
  int32_t down = settings_step_target_pace(360, -1);
  TEST_ASSERT_EQUAL_INT32(-15, settings_display_pace(down) - settings_display_pace(360));
}

// --- Run-screen formatting ---------------------------------------------------

void test_precise_distance_in_km_shows_hundredths(void) {
  settings_init();
  char buf[16];
  settings_format_distance_precise(buf, sizeof(buf), 3426);
  TEST_ASSERT_EQUAL_STRING("3.42 km", buf);
  settings_format_distance_precise(buf, sizeof(buf), 0);
  TEST_ASSERT_EQUAL_STRING("0.00 km", buf);
  settings_format_distance_precise(buf, sizeof(buf), 10009);
  TEST_ASSERT_EQUAL_STRING("10.00 km", buf);
}

void test_precise_distance_in_miles_truncates(void) {
  settings_init();
  settings_set_units(UNITS_MI);
  char buf[16];
  settings_format_distance_precise(buf, sizeof(buf), METERS_PER_MILE);
  TEST_ASSERT_EQUAL_STRING("1.00 mi", buf);
  // 5000 m = 3.107 mi: shows 3.10 until the next hundredth is reached.
  settings_format_distance_precise(buf, sizeof(buf), 5000);
  TEST_ASSERT_EQUAL_STRING("3.10 mi", buf);
}

void test_unit_suffix_follows_units(void) {
  settings_init();
  TEST_ASSERT_EQUAL_STRING("/km", settings_unit_suffix());
  settings_set_units(UNITS_MI);
  TEST_ASSERT_EQUAL_STRING("/mi", settings_unit_suffix());
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_precise_distance_in_km_shows_hundredths);
  RUN_TEST(test_precise_distance_in_miles_truncates);
  RUN_TEST(test_unit_suffix_follows_units);
  RUN_TEST(test_defaults_when_storage_empty);
  RUN_TEST(test_persist_round_trip);
  RUN_TEST(test_accent_defaults_to_theme);
  RUN_TEST(test_accent_rejects_out_of_range);
  RUN_TEST(test_legacy_unversioned_blob_is_rejected);
  RUN_TEST(test_garbage_blob_is_rejected);
  RUN_TEST(test_max_hr_round_trip_and_clamp);
  RUN_TEST(test_max_hr_fits_in_what_was_padding);
  RUN_TEST(test_v2_blob_keeps_its_settings_and_gains_max_hr);
  RUN_TEST(test_unknown_units_fall_back_to_km);
  RUN_TEST(test_hr_zone_preserves_width_at_high_clamp);
  RUN_TEST(test_hr_zone_preserves_width_at_low_clamp);
  RUN_TEST(test_hr_zone_rejects_inverted_band);
  RUN_TEST(test_pace_step_km_is_full_seconds);
  RUN_TEST(test_pace_step_mi_is_smaller_and_symmetric);
  RUN_TEST(test_pace_step_mi_moves_display_by_about_one_step);
  RUN_TEST(test_step_target_pace_km_moves_display_exactly);
  RUN_TEST(test_step_target_pace_mi_moves_display_exactly);
  return UNITY_END();
}
