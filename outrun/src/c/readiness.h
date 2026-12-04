/**
 * readiness.h - The ready screen's heart-rate variability (HRV) check.
 *
 * While you get ready, the watch (Pebble Time 2 and Pebble 2 Duo: SDK 4.44's
 * HRV peak-to-peak intervals) times about a minute of beats. Their RMSSD (root mean square of
 * successive differences, the usual short-term HRV figure) is shown against
 * your usual, a running average of past checks kept on the watch. A low
 * reading next to your usual hints at fatigue: an easy day.
 *
 * Portable (persists through persist_*), host-tested. Not on aplite.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#if !defined(PBL_PLATFORM_APLITE)

#define READINESS_PERSIST_KEY 3
// Successive intervals before a reading shows (~30 s), and a full reading
// (~1 min), which is folded into the usual.
#define READINESS_MIN_BEATS 30
#define READINESS_BEATS 60
// Beats outside 30-200 bpm, or a jump of more than a fifth from the last
// beat (a missed or extra beat), are artifacts and skipped.
#define READINESS_PPI_MIN_MS 300
#define READINESS_PPI_MAX_MS 2000

typedef enum { READINESS_OFF, READINESS_READING, READINESS_DONE } ReadinessState;

/** A fresh check starts (the caller has started HRV sampling). */
void readiness_begin(void);

/**
 * One beat-to-beat interval.
 * @return true when this beat completed the reading (stop sampling)
 */
bool readiness_add_ppi(uint16_t ppi_ms);

/** The run starts or the screen closes: a reading long enough still counts. */
void readiness_end(void);

ReadinessState readiness_state(void);

/**
 * Intervals counted in this check. 0 means the sensor hasn't sent a usable
 * beat (a watch without HRV, or worn loose): show nothing about HRV then.
 */
uint16_t readiness_beats(void);

/** RMSSD in ms, 0 until READINESS_MIN_BEATS intervals are in. */
uint16_t readiness_rmssd(void);

/**
 * Your usual RMSSD in ms as this check began (0 before a first reading):
 * what this reading is compared against.
 */
uint16_t readiness_usual(void);

/** Below 85% of the usual: take it easy. */
bool readiness_low(void);

#endif
