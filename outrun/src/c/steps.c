/**
 * steps.c - The watch's own pedometer, for the run.
 */

#include "steps.h"

#if !defined(PBL_PLATFORM_APLITE)

#include <string.h>

void steps_reset(Steps *s) { memset(s, 0, sizeof(*s)); }

void steps_rebase(Steps *s) { s->have_last = false; }

uint16_t steps_tick(Steps *s, uint32_t day_steps) {
  uint32_t taken = 0;
  if (s->have_last && day_steps >= s->last_day_steps) {
    taken = day_steps - s->last_day_steps;
  }
  s->last_day_steps = day_steps;
  s->have_last = true;
  // A batch can carry a few seconds of steps; a byte per second holds them.
  s->window[s->slot] = taken > UINT8_MAX ? UINT8_MAX : (uint8_t)taken;
  s->slot = (uint8_t)((s->slot + 1) % STEPS_WINDOW_SEC);
  s->total += taken;
  return taken > UINT16_MAX ? UINT16_MAX : (uint16_t)taken;
}

uint16_t steps_cadence(const Steps *s) {
  uint32_t sum = 0;
  for (int i = 0; i < STEPS_WINDOW_SEC; i++) {
    sum += s->window[i];
  }
  return (uint16_t)(sum * 60 / STEPS_WINDOW_SEC);
}

void steps_calibrate(Steps *s, uint16_t steps, uint32_t meters) {
  s->cal_steps += steps;
  s->cal_m += meters;
  if (s->cal_steps < STEPS_CALIBRATE) {
    return;
  }
  uint32_t stride = s->cal_m * 1000 / s->cal_steps;
  if (stride >= STEPS_STRIDE_MIN_MM && stride <= STEPS_STRIDE_MAX_MM) {
    s->stride_mm = (uint16_t)(s->stride_mm ? (s->stride_mm * 3u + stride) / 4 : stride);
  }
  s->cal_steps = 0;
  s->cal_m = 0;
}

uint32_t steps_mm(const Steps *s, uint32_t steps) { return steps * s->stride_mm; }

#endif
