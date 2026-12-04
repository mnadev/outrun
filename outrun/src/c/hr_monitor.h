/**
 * hr_monitor.h - Heart rate monitoring via Pebble Health Service
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#if defined(PBL_HEALTH)
void hr_monitor_init(void);
void hr_monitor_deinit(void);
void hr_monitor_start(void);
void hr_monitor_stop(void);
bool hr_monitor_is_available(void);
uint8_t hr_monitor_get_bpm(void);

/**
 * Inject a phone-supplied heart rate (companion HEART_RATE message). Used in
 * place of the on-watch sensor until cleared on the next hr_monitor_stop().
 */
void hr_monitor_set_phone_bpm(uint8_t bpm);

/**
 * Sample heart-rate variability (beat-to-beat intervals, SDK 4.44) for the
 * ready screen's check (readiness.h), until hr_monitor_hrv_stop().
 * @return false where the watch can't
 */
bool hr_monitor_hrv_start(void);
void hr_monitor_hrv_stop(void);
#else
// No Pebble Health (aplite): no heart rate at all, and every heart-rate
// readout is compiled out (UI_HAS_HR), so the whole module folds away and
// its RAM goes to the heap.
static inline void hr_monitor_init(void) {}
static inline void hr_monitor_deinit(void) {}
static inline void hr_monitor_start(void) {}
static inline void hr_monitor_stop(void) {}
static inline bool hr_monitor_is_available(void) { return false; }
static inline uint8_t hr_monitor_get_bpm(void) { return 0; }
static inline void hr_monitor_set_phone_bpm(uint8_t bpm) { (void)bpm; }
static inline bool hr_monitor_hrv_start(void) { return false; }
static inline void hr_monitor_hrv_stop(void) {}
#endif
