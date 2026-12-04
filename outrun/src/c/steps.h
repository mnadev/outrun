/**
 * steps.h - The watch's own pedometer, for the run.
 *
 * Polled once a run second with Pebble Health's step count for the day
 * (PebbleOS updates it with each batch of accelerometer samples). It gives
 * the cadence (steps a minute over the last few seconds) and a stride
 * calibrated against good GPS, so the watch can keep the distance moving
 * through a GPS gap and can tell you're running when the phone thinks you've
 * stopped.
 *
 * Portable (no SDK), host-tested. Not on aplite (no Pebble Health).
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#if !defined(PBL_PLATFORM_APLITE)

#define STEPS_WINDOW_SEC 10
// A cadence this high is running, whatever the phone says.
#define STEPS_RUNNING_SPM 130
// Steps to a calibration, and the strides worth believing (mm).
#define STEPS_CALIBRATE 60
#define STEPS_STRIDE_MIN_MM 300
#define STEPS_STRIDE_MAX_MM 2500

typedef struct {
  uint32_t last_day_steps;         // the day's count at the last tick
  bool have_last;                  // false: the next tick only rebases
  uint8_t window[STEPS_WINDOW_SEC]; // steps in each of the last seconds
  uint8_t slot;
  uint32_t total;     // steps this run
  uint16_t stride_mm; // calibrated stride, 0 until good GPS
  uint32_t cal_steps; // the calibration stretch so far
  uint32_t cal_m;
} Steps;

void steps_reset(Steps *s);

/** After a pause: steps taken meanwhile don't count (the next tick rebases). */
void steps_rebase(Steps *s);

/**
 * One run second with the day's count. A count that goes backwards (the day
 * rolled over) rebases.
 * @return steps taken since the last tick
 */
uint16_t steps_tick(Steps *s, uint32_t day_steps);

/** Steps a minute over the last STEPS_WINDOW_SEC seconds. */
uint16_t steps_cadence(const Steps *s);

/**
 * A second of good GPS: the steps and the meters it covered. Every
 * STEPS_CALIBRATE steps the stride follows (a quarter of the way after the
 * first); a stretch that gives an unbelievable stride is dropped.
 */
void steps_calibrate(Steps *s, uint16_t steps, uint32_t meters);

/**
 * Millimeters for these steps at the calibrated stride (0 before
 * calibration). Millimeters, so a second's few steps don't round away.
 */
uint32_t steps_mm(const Steps *s, uint32_t steps);

#endif
