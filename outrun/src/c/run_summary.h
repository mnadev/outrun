/**
 * run_summary.h - The watch's record of a finished run, for the phone.
 *
 * Sent with CMD_STOP (KEY_RUN_SUMMARY) so the phone saves what the runner saw
 * on the wrist: moving time with pauses taken out, the distance the watch
 * accepted, average heart rate, catches and the closest call. Without it (an
 * older watch, a lost message, aplite) the phone falls back to its own
 * numbers. Little-endian; later versions only append.
 *
 * Pure: no SDK dependencies, host-tested.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pace_engine.h"
#include "run_state.h"

#define RUN_SUMMARY_VERSION 3
#define RUN_SUMMARY_LEN 29
#define RUN_SUMMARY_NO_PLAN 0xFF

/**
 * Pack the record. Layout (v1):
 *   [0] version | [1-4] elapsed s | [5-8] distance m | [9-10] chase target
 *   s/km (0 = never chased) | [11] avg HR (0 = none) | [12] catches |
 *   [13-14] closest call m | [15] flags: bit0 chased, bit1 planned, bit2 plan
 *   completed | [16] plan index (RUN_SUMMARY_NO_PLAN) | [17] final lead m
 *   (the wrist's verdict: escaped when > 0)
 * v2 appends: [18-27] seconds in heart-rate zones Z1..Z5, u16 each.
 * zone_sec may be NULL (no heart rate): zeros.
 * v3 appends: [28] average cadence, steps a minute (0 = no pedometer).
 */
void run_summary_pack(uint8_t out[RUN_SUMMARY_LEN], const RunStats *stats,
                      const PaceData *pace, bool planned, bool plan_completed,
                      uint8_t plan_index, const uint16_t *zone_sec,
                      uint8_t avg_cadence);
