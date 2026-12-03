/**
 * hr_filter.c - Portable raw-HR smoothing filter (no SDK).
 */

#include "hr_filter.h"

void hr_filter_reset(HrFilter *f) { f->count = 0; }

void hr_filter_add(HrFilter *f, uint8_t bpm, uint32_t now_sec) {
  if (bpm < HR_MIN_PLAUSIBLE_BPM || bpm > HR_MAX_PLAUSIBLE_BPM) {
    return; // 0 and junk spikes never enter the window
  }
  if (f->count < HR_FILTER_READINGS) {
    f->bpm[f->count] = bpm;
    f->at_sec[f->count] = now_sec;
    f->count++;
    return;
  }
  // Window full: drop the oldest, keep the newest two.
  f->bpm[0] = f->bpm[1];
  f->bpm[1] = f->bpm[2];
  f->at_sec[0] = f->at_sec[1];
  f->at_sec[1] = f->at_sec[2];
  f->bpm[2] = bpm;
  f->at_sec[2] = now_sec;
}

// Middle of three via a 3-compare sorting network.
static uint8_t median3(uint8_t a, uint8_t b, uint8_t c) {
  uint8_t t;
  if (a > b) {
    t = a;
    a = b;
    b = t;
  }
  if (b > c) {
    t = b;
    b = c;
    c = t;
  }
  if (a > b) {
    t = a;
    a = b;
    b = t;
  }
  return b;
}

uint8_t hr_filter_current(const HrFilter *f, uint32_t now_sec) {
  uint32_t newest;
  if (f->count == 0) {
    return 0;
  }
  newest = f->at_sec[f->count - 1];
  // Clock moved backwards (phone time sync): the reading isn't old, keep it.
  if (now_sec >= newest && now_sec - newest > HR_STALE_SEC) {
    return 0;
  }
  if (f->count == 1) {
    return f->bpm[0];
  }
  if (f->count == 2) {
    return (uint8_t)((f->bpm[0] + f->bpm[1]) / 2);
  }
  return median3(f->bpm[0], f->bpm[1], f->bpm[2]);
}
