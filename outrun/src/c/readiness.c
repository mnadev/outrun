/**
 * readiness.c - The ready screen's heart-rate variability (HRV) check.
 */

#include "readiness.h"

#if !defined(PBL_PLATFORM_APLITE)

#include <pebble.h>

static ReadinessState s_state;
static uint16_t s_last_ppi; // previous accepted interval, 0 = none
static uint16_t s_diffs;    // successive differences counted
static uint32_t s_sum_sq;   // their squares, ms^2 (60 x 2000^2 fits)
static uint16_t s_usual;    // persisted running average, 0 = none yet
static uint16_t s_baseline; // the usual when this check began: compared against

// No reading gets above this: a difference over a fifth of the last beat is
// an artifact, and no beat is longer than READINESS_PPI_MAX_MS.
#define RMSSD_MAX (READINESS_PPI_MAX_MS / 5)

static uint16_t isqrt(uint32_t n) {
  uint32_t root = 0;
  uint32_t bit = 1UL << 30;
  while (bit > n) {
    bit >>= 2;
  }
  while (bit) {
    if (n >= root + bit) {
      n -= root + bit;
      root = (root >> 1) + bit;
    } else {
      root >>= 1;
    }
    bit >>= 2;
  }
  return (uint16_t)root;
}

static void load_usual(void) {
  s_usual = 0;
  if (persist_exists(READINESS_PERSIST_KEY)) {
    uint16_t stored;
    // Anything above RMSSD_MAX is no usual of ours: start a new one.
    if (persist_read_data(READINESS_PERSIST_KEY, &stored, sizeof(stored)) ==
            (int)sizeof(stored) &&
        stored <= RMSSD_MAX) {
      s_usual = stored;
    }
  }
}

// A full or long-enough reading joins the usual: the first one sets it,
// later ones move it a quarter of the way (about the last week of checks).
static void finish(void) {
  uint16_t reading = readiness_rmssd();
  s_state = READINESS_DONE;
  int32_t usual = s_usual ? s_usual + ((int32_t)reading - s_usual) / 4 : reading;
  s_usual = (uint16_t)usual; // the next check's baseline; this one keeps its own
  persist_write_data(READINESS_PERSIST_KEY, &s_usual, sizeof(s_usual));
}

void readiness_begin(void) {
  load_usual();
  s_baseline = s_usual;
  s_state = READINESS_READING;
  s_last_ppi = 0;
  s_diffs = 0;
  s_sum_sq = 0;
}

bool readiness_add_ppi(uint16_t ppi_ms) {
  if (s_state != READINESS_READING) {
    return false;
  }
  if (ppi_ms < READINESS_PPI_MIN_MS || ppi_ms > READINESS_PPI_MAX_MS) {
    s_last_ppi = 0; // the next good beat starts afresh
    return false;
  }
  uint16_t last = s_last_ppi;
  s_last_ppi = ppi_ms;
  if (last == 0) {
    return false;
  }
  uint32_t diff = ppi_ms > last ? ppi_ms - last : last - ppi_ms;
  if (diff * 5 > last) {
    // A missed or extra beat, not variability: the next good beat starts
    // afresh too, or its difference from this one would count.
    s_last_ppi = 0;
    return false;
  }
  s_sum_sq += diff * diff;
  if (++s_diffs >= READINESS_BEATS) {
    finish();
    return true;
  }
  return false;
}

void readiness_end(void) {
  if (s_state == READINESS_READING) {
    if (s_diffs >= READINESS_MIN_BEATS) {
      finish();
    } else {
      s_state = READINESS_OFF;
    }
  }
}

ReadinessState readiness_state(void) { return s_state; }

uint16_t readiness_beats(void) { return s_diffs; }

uint16_t readiness_rmssd(void) {
  return s_diffs >= READINESS_MIN_BEATS ? isqrt(s_sum_sq / s_diffs) : 0;
}

uint16_t readiness_usual(void) { return s_baseline; }

bool readiness_low(void) {
  uint16_t reading = readiness_rmssd();
  return reading > 0 && s_baseline > 0 &&
         (uint32_t)reading * 100 < (uint32_t)s_baseline * 85;
}

#endif
