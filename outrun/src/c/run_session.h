/**
 * run_session.h - Coordinates quick runs and planned runs
 */

#pragma once

#include "alert_engine.h"
#include "plan.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum {
  SESSION_NONE = 0,
  SESSION_QUICK,
  SESSION_PLANNED
} SessionType;

void run_session_init(void);

/**
 * Get ready for a quick run: the saved target pace and a fresh chase, shown
 * on the ready screen until SELECT starts it.
 */
void run_session_prepare_quick(void);

/** Get ready for a planned run (shown on the ready screen, not started). */
void run_session_prepare_planned(uint8_t plan_index);

uint8_t run_session_pending_plan_index(void);
/** First step of the plan being prepared, or NULL. */
const PlanSegment *run_session_first_segment(void);
SessionType run_session_get_type(void);
bool run_session_start_quick(void);
bool run_session_start_planned(uint8_t plan_index);
void run_session_stop(void);

/** Pause / resume from a button press: tells the phone and buzzes. */
void run_session_pause(void);
void run_session_resume(void);

void run_session_tick(void);
void run_session_on_segment_change(void);
const PlanProgress *run_session_get_progress(void);
bool run_session_is_planned(void);
bool run_session_is_active(void);

/**
 * Whether there's a pace to chase you at: always on a quick run, and only on
 * plan steps with a pace target (not warmups, cooldowns or heart-rate steps).
 */
bool run_session_has_pace_target(void);

/** Phone-reported movement state, used for GPS auto-pause/resume. */
void run_session_set_moving(bool moving);
/**
 * Phone distance feed: the phone's cumulative GPS meters. The run distance
 * never goes backwards: run = offset + phone, where a small drop holds
 * (clawback) and a big drop re-anchors the offset (phone restart).
 */
void run_session_set_phone_distance(uint32_t phone_m);
/** True while the run is paused by auto-pause (vs. a manual pause). */
bool run_session_is_auto_paused(void);
/** Clear auto-pause bookkeeping on a manual pause/resume/stop. */
void run_session_reset_auto_pause(void);
