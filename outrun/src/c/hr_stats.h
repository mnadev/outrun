/**
 * hr_stats.h - Portable heart-rate average accumulator (no SDK).
 *
 * Averaging is plain math, so it lives in the portable core rather than in a
 * platform HR driver. Feed it one sample per run tick; zero samples are
 * ignored so "no reading" never drags the average down.
 */

#pragma once

#include <stdint.h>

// Intensity zones Z1-Z5 by share of max heart rate.
#define HR_ZONE_COUNT 5

typedef struct {
  uint32_t sum;
  uint32_t count;
#if !defined(PBL_PLATFORM_APLITE)
  uint16_t zone_sec[HR_ZONE_COUNT]; // seconds in Z1..Z5 (saturating)
#endif
} HrStats;

/** Clear the accumulator. */
void hr_stats_reset(HrStats *stats);

/** Add one BPM sample. Samples of 0 (no reading) are ignored. */
void hr_stats_add(HrStats *stats, uint8_t bpm);

/** Average BPM so far, or 0 when there are no samples. */
uint32_t hr_stats_average(const HrStats *stats);

#if !defined(PBL_PLATFORM_APLITE)
/**
 * Intensity zone of a heart rate against max HR: 1-5 for 50-60, 60-70,
 * 70-80, 80-90 and 90%+ of max; 0 below half of max or without a reading.
 */
uint8_t hr_zone_of(uint8_t bpm, uint8_t max_hr);

/** Count one run second in bpm's zone (none below Z1 or without a reading). */
void hr_stats_count_zone(HrStats *stats, uint8_t bpm, uint8_t max_hr);
#endif
