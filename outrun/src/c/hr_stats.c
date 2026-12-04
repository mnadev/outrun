/**
 * hr_stats.c - Portable heart-rate average accumulator.
 */

#include "hr_stats.h"

#include <stddef.h>

void hr_stats_reset(HrStats *stats) {
  if (!stats) {
    return;
  }
  stats->sum = 0;
  stats->count = 0;
#if !defined(PBL_PLATFORM_APLITE)
  for (int i = 0; i < HR_ZONE_COUNT; i++) {
    stats->zone_sec[i] = 0;
  }
#endif
}

void hr_stats_add(HrStats *stats, uint8_t bpm) {
  if (!stats || bpm == 0) {
    return;
  }
  stats->sum += bpm;
  stats->count++;
}

uint32_t hr_stats_average(const HrStats *stats) {
  if (!stats || stats->count == 0) {
    return 0;
  }
  return stats->sum / stats->count;
}

#if !defined(PBL_PLATFORM_APLITE)
uint8_t hr_zone_of(uint8_t bpm, uint8_t max_hr) {
  if (bpm == 0 || max_hr == 0) {
    return 0;
  }
  uint32_t percent = (uint32_t)bpm * 100 / max_hr;
  if (percent < 50) {
    return 0;
  }
  return percent >= 90 ? HR_ZONE_COUNT : (uint8_t)((percent - 40) / 10);
}

void hr_stats_count_zone(HrStats *stats, uint8_t bpm, uint8_t max_hr) {
  uint8_t zone = hr_zone_of(bpm, max_hr);
  if (stats && zone > 0 && stats->zone_sec[zone - 1] < UINT16_MAX) {
    stats->zone_sec[zone - 1]++;
  }
}
#endif
