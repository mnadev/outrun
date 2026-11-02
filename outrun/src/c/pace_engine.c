/**
 * pace_engine.c - Pace calculation and "Distance from Killer" logic
 */

#include "pace_engine.h"

// Static pace data
static PaceData s_pace_data;
// The lead in millimeters, so sub-meter changes per second accumulate.
static int32_t s_lead_mm;
// Run time the chase has been advanced to.
static uint32_t s_advanced_to;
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
  s_pace_data.target_pace_sec_per_km = target_pace_sec_per_km;
  s_pace_data.current_pace_sec_per_km = target_pace_sec_per_km;
  pace_engine_reset();
}

void pace_engine_set_target(int32_t target_pace_sec_per_km) {
  s_pace_data.target_pace_sec_per_km = clamp_target(target_pace_sec_per_km);
}

PaceState pace_engine_update(int32_t current_pace_sec_per_km, uint32_t now_sec) {
  if (current_pace_sec_per_km <= 0) {
    return s_pace_data.state;
  }
  s_pace_data.current_pace_sec_per_km = current_pace_sec_per_km;
  s_pace_data.has_pace = true;
  s_pace_data.last_pace_sec = now_sec;

  // Calculate delta: positive means behind, negative means ahead
  int32_t delta = current_pace_sec_per_km - s_pace_data.target_pace_sec_per_km;
  s_pace_data.state = pace_calculate_state(delta);
  return s_pace_data.state;
}

bool pace_engine_is_fresh(uint32_t now_sec) {
  return s_pace_data.has_pace && now_sec >= s_pace_data.last_pace_sec &&
         now_sec - s_pace_data.last_pace_sec <= PACE_STALE_SEC;
}

bool pace_engine_advance(uint32_t now_sec, bool chasing) {
  uint32_t dt = now_sec > s_advanced_to ? now_sec - s_advanced_to : 0;
  s_advanced_to = now_sec;
  if (!chasing || dt == 0 || !pace_engine_is_fresh(now_sec)) {
    return false;
  }
  if (dt > PACE_STALE_SEC) {
    dt = PACE_STALE_SEC; // never stretch one pace across a long gap
  }
  s_pace_data.chased = true;

  int32_t current = s_pace_data.current_pace_sec_per_km;
  int32_t target = s_pace_data.target_pace_sec_per_km;
  int32_t delta = current - target;
  if (delta >= -PACE_TOLERANCE_SOFT && delta <= PACE_TOLERANCE_SOFT) {
    return false; // on target: hold the lead steady
  }

  // Gap change = (your speed - its speed) * time, speeds in mm/s.
  int32_t gap_mm_per_sec = 1000000 / current - 1000000 / target;
  s_lead_mm += gap_mm_per_sec * (int32_t)dt;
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
  s_pace_data.target_pace_sec_per_km =
      clamp_target(s_pace_data.target_pace_sec_per_km + delta_sec);
}

void pace_engine_reset(void) {
  s_lead_mm = KILLER_START_LEAD_M * 1000;
  s_advanced_to = 0;
  s_pace_data.distance_from_killer = KILLER_START_LEAD_M;
  s_pace_data.closest_call = KILLER_START_LEAD_M;
  s_pace_data.state = PACE_ON_TARGET;
  s_pace_data.has_pace = false;
  s_pace_data.chased = false;
  s_pace_data.catches = 0;
  s_catch_armed = true;
  s_pace_data.last_pace_sec = 0;
}
