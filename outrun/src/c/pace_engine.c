/**
 * pace_engine.c - Pace calculation and "Distance from Killer" logic
 */

#include "pace_engine.h"

// Static pace data
static PaceData s_pace_data;
// The lead in millimeters, so sub-meter changes per second accumulate.
static int32_t s_lead_mm;
// Last accounted data time and distance. The chase is accounted at the run
// time of the latest pace update (distance arrives in the same message), so
// ticks with no new pace hold. While not chasing last tracks the latest pace;
// a backwards time or distance (phone restart) or a gap over
// PACE_GAP_FORGIVE_SEC rebases with no gain or loss (reset parks last_sec at
// UINT32_MAX so the first pace takes that branch).
static uint32_t s_last_dist_m;
static uint32_t s_last_sec;
// The stalker's speed in mm/s, cached when the target changes (one division
// per target change, none per tick).
static uint16_t s_stalker_mms;
// Smoothed speed in mm/s (EMA 1/16, 0 = none yet) and the pace from it.
static int32_t s_speed_ema_mms;
static int32_t s_smoothed_pace;
// A catch counts only after you've got KILLER_REARM_M clear since the last.
static bool s_catch_armed;

// Pure function - calculates state from delta
PaceState pace_calculate_state(int32_t delta) {
  if (delta < -PACE_TOLERANCE_SOFT) {
    // Running faster than target (negative delta = ahead)
    return PACE_AHEAD;
  } else if (delta <= PACE_TOLERANCE_SOFT) {
    // Within tolerance
    return PACE_ON_TARGET;
  } else if (delta <= PACE_TOLERANCE_DANGER) {
    // Behind but not critical
    return PACE_BEHIND;
  } else {
    // Way behind - danger zone!
    return PACE_DANGER;
  }
}

bool pace_stalker_close(int32_t lead_m) {
  return lead_m >= 0 && lead_m < KILLER_CLOSE_CALL_M;
}

static int32_t clamp_target(int32_t target_pace_sec_per_km) {
  // Reasonable values: 3:00 to 15:00 per km
  if (target_pace_sec_per_km < 180) {
    return 180;
  }
  if (target_pace_sec_per_km > 900) {
    return 900;
  }
  return target_pace_sec_per_km;
}

void pace_engine_init(int32_t target_pace_sec_per_km) {
  int32_t clamped = clamp_target(target_pace_sec_per_km);
  s_pace_data.target_pace_sec_per_km = clamped;
  s_pace_data.current_pace_sec_per_km = clamped;
  pace_engine_reset();
  s_stalker_mms = (uint16_t)(1000000 / clamped);
}

void pace_engine_set_target(int32_t target_pace_sec_per_km) {
  int32_t clamped = clamp_target(target_pace_sec_per_km);
  if (clamped != s_pace_data.target_pace_sec_per_km) {
    s_pace_data.target_pace_sec_per_km = clamped;
    // Takes effect from the next advance without jumping the shown lead.
    s_stalker_mms = (uint16_t)(1000000 / clamped);
  }
}

PaceState pace_engine_update(int32_t current_pace_sec_per_km, uint32_t now_sec) {
  if (current_pace_sec_per_km <= 0) {
    return s_pace_data.state;
  }
  // Re-init the EMA from the first fresh pace after start or a stale gap, so
  // old speed doesn't drag across the gap (ema 0 = none yet). A backwards
  // clock wraps unsigned, so the gap check covers it.
  bool need_init = s_speed_ema_mms == 0 ||
                   now_sec - s_pace_data.last_pace_sec > PACE_STALE_SEC;
  int32_t speed_mms = 1000000 / current_pace_sec_per_km;
  if (speed_mms < 1) {
    speed_mms = 1; // a huge pace still moves the EMA, never divides by zero
  }
  if (need_init) {
    s_speed_ema_mms = speed_mms;
  } else {
    // Weight 1/16 on the new sample, integer shift.
    s_speed_ema_mms = (s_speed_ema_mms * 15 + speed_mms) / 16;
  }
  s_smoothed_pace = 1000000 / s_speed_ema_mms;
  s_pace_data.current_pace_sec_per_km = current_pace_sec_per_km;
  s_pace_data.has_pace = true;
  s_pace_data.last_pace_sec = now_sec;

  // State follows the smoothed pace; the hero number keeps the raw pace.
  int32_t delta = s_smoothed_pace - s_pace_data.target_pace_sec_per_km;
  s_pace_data.state = pace_calculate_state(delta);
  return s_pace_data.state;
}

int32_t pace_engine_smoothed_pace(void) {
  return s_speed_ema_mms ? s_smoothed_pace : 0;
}

bool pace_engine_is_fresh(uint32_t now_sec) {
  // Unsigned: a backwards clock wraps huge, so not fresh.
  return s_pace_data.has_pace && now_sec - s_pace_data.last_pace_sec <= PACE_STALE_SEC;
}

bool pace_engine_advance(uint32_t now_sec, bool chasing, uint32_t distance_m) {
  (void)now_sec; // accounted at the pace's data time, not the tick
  if (!s_pace_data.has_pace) {
    return false; // no pace yet: the chase starts at the first pace
  }
  uint32_t data_sec = s_pace_data.last_pace_sec;
  if (data_sec == s_last_sec) {
    return false; // no new pace since the last accounting: hold
  }
  if (!chasing) {
    // No target: the stalker waits; track the latest pace for a clean resume.
    s_last_sec = data_sec;
    s_last_dist_m = distance_m;
    return false;
  }
  if (data_sec < s_last_sec || distance_m < s_last_dist_m) {
    // Phone restart (comm takes drops > 100 m); first pace lands here too
    // via the UINT32_MAX sentinel: rebase, never wipe.
    s_last_sec = data_sec;
    s_last_dist_m = distance_m;
    return false;
  }
  if (data_sec - s_last_sec > PACE_GAP_FORGIVE_SEC) {
    // Long gap: forgive it, continue from the held lead.
    s_last_sec = data_sec;
    s_last_dist_m = distance_m;
    return false;
  }
  s_pace_data.chased = true;
  uint32_t dt = data_sec - s_last_sec;
  uint32_t dd = distance_m - s_last_dist_m;
  s_last_dist_m = distance_m;
  s_last_sec = data_sec;
  // Incremental: your meters minus the stalker's (dt * cached speed). A new
  // target applies from the next tick; clamping banks nothing.
  s_lead_mm += (int32_t)dd * 1000 - (int32_t)dt * s_stalker_mms;
  if (s_lead_mm < 0) {
    s_lead_mm = 0;
  }
  if (s_lead_mm > KILLER_MAX_LEAD_M * 1000) {
    s_lead_mm = KILLER_MAX_LEAD_M * 1000;
  }

  s_pace_data.distance_from_killer = (s_lead_mm + 500) / 1000;
  if (s_pace_data.distance_from_killer < s_pace_data.closest_call) {
    s_pace_data.closest_call = s_pace_data.distance_from_killer;
  }

  if (s_pace_data.distance_from_killer == 0 && s_catch_armed) {
    s_catch_armed = false;
    if (s_pace_data.catches < UINT8_MAX) {
      s_pace_data.catches++;
    }
    return true;
  }
  if (s_pace_data.distance_from_killer >= KILLER_REARM_M) {
    s_catch_armed = true;
  }
  return false;
}

const PaceData *pace_engine_get_data(void) { return &s_pace_data; }

void pace_engine_adjust_target(int32_t delta_sec) {
  pace_engine_set_target(s_pace_data.target_pace_sec_per_km + delta_sec);
}

void pace_engine_rebase(void) {
  // The latest pace counts as accounted (hold until a new one), and the
  // distance sentinel sends the next one down the rebase branch.
  s_last_sec = s_pace_data.last_pace_sec;
  s_last_dist_m = UINT32_MAX;
}

void pace_engine_reset(void) {
  s_lead_mm = KILLER_START_LEAD_M * 1000;
  s_last_dist_m = 0;
  s_last_sec = UINT32_MAX; // first pace rebases via the backwards branch
  s_speed_ema_mms = 0;
  s_smoothed_pace = 0;
  s_pace_data.distance_from_killer = KILLER_START_LEAD_M;
  s_pace_data.closest_call = KILLER_START_LEAD_M;
  s_pace_data.state = PACE_ON_TARGET;
  s_pace_data.has_pace = false;
  s_pace_data.chased = false;
  s_pace_data.catches = 0;
  s_catch_armed = true;
  s_pace_data.last_pace_sec = 0;
}
