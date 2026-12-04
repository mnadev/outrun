/**
 * hr_monitor.c - Heart rate sampling via Pebble Health Service.
 *
 * Pebble-side HR source, reached only through the WatchInterface
 * (pebble_watch.c). Smoothing and expiry live in hr_filter; the run's average
 * in hr_stats.
 */

#include "hr_monitor.h"

// Without Pebble Health (aplite) the header's inline stubs stand in.
#if defined(PBL_HEALTH)

#include <pebble.h>
#include <time.h>
#include "hr_filter.h"
#include "readiness.h"
#include "run_window.h"

static bool s_available;
// Phone-supplied HR override: when the companion sends HEART_RATE it is injected
// here and used in place of the on-watch sensor (e.g. on watches without a
// health sensor). Cleared on stop so a stale value can't shadow the real sensor
// in a later, possibly unpaired, run.
static bool s_phone_hr_active;
static uint8_t s_phone_bpm;

// Median of the last 3 raw readings; the cooked BPM value is a minute-scale
// average that can be several minutes old.
static HrFilter s_filter;

static void hr_handler(HealthEventType event, void *context) {
  HealthValue bpm;
  (void)context;
  if (event == HealthEventHRVUpdate) {
    uint16_t ppi = health_service_peek_hrv_ppi_ms();
    if (ppi > 0) {
      if (readiness_add_ppi(ppi)) {
        hr_monitor_hrv_stop(); // the reading is complete
      }
      run_window_update();
    }
    return;
  }
  if (event != HealthEventHeartRateUpdate) {
    return;
  }

  // Raw is what the Pebble Workout app shows; the filter drops junk and
  // expires stale readings so a dead sensor reads 0 instead of freezing.
  bpm = health_service_peek_current_value(HealthMetricHeartRateRawBPM);
  if (bpm > 0 && bpm < 255) {
    hr_filter_add(&s_filter, (uint8_t)bpm, (uint32_t)time(NULL));
  }
}

void hr_monitor_init(void) {
  s_phone_hr_active = false;
  s_phone_bpm = 0;
  s_available = false;
  hr_filter_reset(&s_filter);
  if (health_service_events_subscribe(hr_handler, NULL)) {
    s_available = true;
  }
}

void hr_monitor_deinit(void) {
  hr_monitor_stop();
  health_service_events_unsubscribe();
}

void hr_monitor_start(void) {
  // Fresh window: a pre-pause reading must not survive the pause.
  hr_filter_reset(&s_filter);
  if (s_available) {
    health_service_set_heart_rate_sample_period(1);
  }
}

void hr_monitor_stop(void) {
  health_service_set_heart_rate_sample_period(0);
  hr_filter_reset(&s_filter);
  // Drop the phone-supplied HR override so a stale value can't keep shadowing
  // the real sensor across runs. The next phone HR message re-arms it.
  s_phone_hr_active = false;
  s_phone_bpm = 0;
}

bool hr_monitor_is_available(void) { return s_available || s_phone_hr_active; }

bool hr_monitor_hrv_start(void) {
  return s_available && health_service_set_hrv_sample_period(1);
}

// (Watches without the sensor get the SDK's no-op macros, so the result is
// ignored explicitly.)
void hr_monitor_hrv_stop(void) { (void)health_service_set_hrv_sample_period(0); }

uint8_t hr_monitor_get_bpm(void) {
  if (s_phone_hr_active && s_phone_bpm > 0) {
    return s_phone_bpm;
  }
  return hr_filter_current(&s_filter, (uint32_t)time(NULL));
}

void hr_monitor_set_phone_bpm(uint8_t bpm) {
  if (bpm > 0) {
    s_phone_hr_active = true;
    s_phone_bpm = bpm;
  }
}

#endif // PBL_HEALTH
