/**
 * run_summary.c - The watch's record of a finished run, for the phone.
 */

#include "run_summary.h"

// aplite (24KB in all) doesn't send it: the phone uses its own numbers there.
#if !defined(PBL_PLATFORM_APLITE)

static void put_u16(uint8_t *out, uint32_t value) {
  out[0] = (uint8_t)value;
  out[1] = (uint8_t)(value >> 8);
}

static void put_u32(uint8_t *out, uint32_t value) {
  put_u16(out, value);
  put_u16(out + 2, value >> 16);
}

void run_summary_pack(uint8_t out[RUN_SUMMARY_LEN], const RunStats *stats,
                      const PaceData *pace, bool planned, bool plan_completed,
                      uint8_t plan_index, const uint16_t *zone_sec,
                      uint8_t avg_cadence) {
  out[0] = RUN_SUMMARY_VERSION;
  put_u32(out + 1, stats->elapsed_seconds);
  put_u32(out + 5, stats->distance_meters);
  put_u16(out + 9, pace->chased ? (uint32_t)pace->target_pace_sec_per_km : 0);
  out[11] = stats->avg_hr_bpm > UINT8_MAX ? UINT8_MAX : (uint8_t)stats->avg_hr_bpm;
  out[12] = pace->catches;
  put_u16(out + 13, pace->closest_call > 0 ? (uint32_t)pace->closest_call : 0);
  out[15] = (uint8_t)((pace->chased ? 1 : 0) | (planned ? 2 : 0) |
                      (plan_completed ? 4 : 0));
  out[16] = planned ? plan_index : RUN_SUMMARY_NO_PLAN;
  out[17] = pace->distance_from_killer > 0
                ? (uint8_t)pace->distance_from_killer
                : 0; // at most KILLER_MAX_LEAD_M
  for (int i = 0; i < 5; i++) {
    put_u16(out + 18 + 2 * i, zone_sec ? zone_sec[i] : 0);
  }
  out[28] = avg_cadence;
}

#endif
