/**
 * hr_filter.h - Portable raw-HR smoothing filter (no SDK).
 *
 * Pebble's cooked HealthMetricHeartRateBPM is a minute-scale average that can
 * be several minutes old; the raw value jumps around instead. This filter
 * keeps the last 3 plausible raw readings and reports their median, so a
 * single spike can't move the needle, and goes to 0 once the newest reading
 * is older than HR_STALE_SEC, so a dead sensor reads 0 instead of freezing.
 *
 * With 1 reading held the output is that reading; with 2 it is their mean.
 */

#pragma once

#include <stdint.h>

// A reading older than this is stale (mirrors Pebble's own workout service).
#define HR_STALE_SEC 60
#define HR_FILTER_READINGS 3
// Resting hearts rarely dip below 30; optical spikes above 230 are junk.
#define HR_MIN_PLAUSIBLE_BPM 30
#define HR_MAX_PLAUSIBLE_BPM 230

typedef struct {
  uint8_t bpm[HR_FILTER_READINGS];
  uint32_t at_sec[HR_FILTER_READINGS];
  uint8_t count;
} HrFilter;

/** Drop all held readings. Call before first use. */
void hr_filter_reset(HrFilter *f);

/** Offer one raw reading; implausible values (incl. 0) are ignored. */
void hr_filter_add(HrFilter *f, uint8_t bpm, uint32_t now_sec);

/** Median of held readings, or 0 when empty or stale. */
uint8_t hr_filter_current(const HrFilter *f, uint32_t now_sec);
