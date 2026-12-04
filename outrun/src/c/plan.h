/**
 * plan.h - Running plan model, store, and progression engine
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(PBL_PLATFORM_APLITE)
// aplite has 24KB in all. The phone sends exactly 4 presets, so 4 slots, and
// their names are at most 11 letters ("Zone 2 Base"), so 15 + NUL.
#define MAX_PLANS 4
#define MAX_SEGMENTS 12
#define PLAN_NAME_MAX 16
#else
#define MAX_PLANS 8
#define MAX_SEGMENTS 16
#define PLAN_NAME_MAX 24
#endif
#define SEGMENT_PACKED_SIZE 7

typedef enum {
  SEG_LABEL_WARMUP = 0,
  SEG_LABEL_RUN = 1,
  SEG_LABEL_RECOVER = 2,
  SEG_LABEL_COOLDOWN = 3
} SegmentLabel;

typedef enum {
  SEG_END_DURATION = 0,
  SEG_END_DISTANCE = 1
} SegmentEndType;

typedef enum {
  SEG_TARGET_NONE = 0,
  SEG_TARGET_PACE = 1,
  SEG_TARGET_HR = 2
} SegmentTargetType;

// Enum fields are stored as bytes: the plan store holds MAX_PLANS *
// MAX_SEGMENTS of these, which matters on aplite's 24KB.
typedef struct {
  uint8_t label;       // SegmentLabel
  uint8_t end_type;    // SegmentEndType
  uint8_t target_type; // SegmentTargetType
  uint16_t end_value;
  uint16_t target_lo;
  uint16_t target_hi;
} PlanSegment;

typedef struct {
  char name[PLAN_NAME_MAX];
  uint8_t segment_count;
  PlanSegment segments[MAX_SEGMENTS];
} RunPlan;

typedef struct {
  bool active;
  uint8_t plan_index;
  uint8_t segment_index;
  uint32_t segment_elapsed_sec;
  uint32_t segment_distance_m;
  bool completed;
} PlanProgress;

void plan_store_init(void);
bool plan_store_add(uint8_t index, const char *name, uint8_t seg_count,
                    const uint8_t *packed_data, size_t data_len);
void plan_store_clear(void);
void plan_store_set_expected_total(uint8_t total);
uint8_t plan_store_expected_total(void);
uint8_t plan_store_count(void);
const RunPlan *plan_store_get(uint8_t index);

// The plans menu lists only the plans that arrived: a slot whose send failed
// is skipped. plan_store_listed() gives the store index of a menu row
// (PLAN_STORE_NONE past the end). aplite (24KB in all) lists slots as they are.
#define PLAN_STORE_NONE 0xFF
#if defined(PBL_PLATFORM_APLITE)
static inline uint8_t plan_store_listed_count(void) { return plan_store_count(); }
static inline uint8_t plan_store_listed(uint8_t row) { return row; }
#else
uint8_t plan_store_listed_count(void);
uint8_t plan_store_listed(uint8_t row);
/** Some plans the phone announced never arrived, or none did: ask again. */
bool plan_store_incomplete(void);
#endif

bool plan_parse_segment(const uint8_t *data, PlanSegment *segment);
/** Step name for the run screen: "WARMUP", "RUN", "RECOVER", "COOLDOWN". */
const char *plan_segment_label_caps(SegmentLabel label);

/** Sum of the plan's timed steps, in seconds. */
uint32_t plan_total_duration_sec(const RunPlan *plan);
/** Sum of the plan's distance steps, in meters. */
uint32_t plan_total_distance_m(const RunPlan *plan);

void plan_progress_init(PlanProgress *progress);
bool plan_progress_start(PlanProgress *progress, uint8_t plan_index);
void plan_progress_tick(PlanProgress *progress, uint32_t elapsed_sec,
                        uint32_t distance_m);
bool plan_progress_advance(PlanProgress *progress);
const PlanSegment *plan_progress_current_segment(const PlanProgress *progress);
uint32_t plan_progress_remaining(const PlanProgress *progress);

/** Load compiled-in default plans when phone is unreachable. */
void plan_store_load_defaults(void);
