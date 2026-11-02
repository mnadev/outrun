/**
 * pace_engine.h - Pace calculation and "Distance from Killer" logic
 * 
 * Pure functions with no SDK dependencies for testability.
 * All times are in seconds, distances in meters.
 *
 * The chase: the stalker runs at your target pace and starts
 * KILLER_START_LEAD_M behind you. Every second of running with a live pace,
 * your lead changes by the difference between your speed and its speed, so the
 * gap on screen is a real distance and doesn't depend on how often the phone
 * sends GPS updates. Within PACE_TOLERANCE_SOFT of target the lead holds.
 */

#pragma once

#include <stdint.h>
#include <stdbool.h>

// Pace thresholds (in seconds tolerance from target)
#define PACE_TOLERANCE_SOFT 10   // Within ±10 sec = on target
#define PACE_TOLERANCE_DANGER 30 // Beyond 30 sec behind = danger zone

// A pace older than this (seconds of run time) is no longer live.
#define PACE_STALE_SEC 10

// The stalker's head start, and the most lead you can build.
#define KILLER_START_LEAD_M 100
#define KILLER_MAX_LEAD_M 200
// Closer than this is a close call: the chase meter pulses.
#define KILLER_CLOSE_CALL_M 30
// After a catch you have to get this far clear before another one counts, so
// a wobble at the edge isn't caught-free-caught over and over.
#define KILLER_REARM_M 10

// Pace state relative to target
typedef enum {
    PACE_ON_TARGET,  // Within tolerance - you're safe (for now)
    PACE_AHEAD,      // Faster than target - outrunning the killer
    PACE_BEHIND,     // Slower than target - the killer is gaining
    PACE_DANGER      // Way behind - about to be caught!
} PaceState;

// Pace data structure
typedef struct {
    int32_t target_pace_sec_per_km;   // User's target pace
    int32_t current_pace_sec_per_km;  // Latest pace from GPS
    int32_t distance_from_killer;     // Your lead in meters (0 = caught)
    int32_t closest_call;             // Smallest lead so far this run
    PaceState state;                  // Current pace state
    bool has_pace;                    // A live pace has arrived this run
    bool chased;                      // The stalker has run at all this run
    uint8_t catches;                  // Times it caught you this run
    uint32_t last_pace_sec;           // Run time of the latest pace
} PaceData;

/**
 * Initialize the pace engine with a target pace.
 * @param target_pace_sec_per_km Target pace in seconds per kilometer
 */
void pace_engine_init(int32_t target_pace_sec_per_km);

/**
 * Set target pace without resetting current pace.
 */
void pace_engine_set_target(int32_t target_pace_sec_per_km);

/**
 * Record a live pace from GPS. Non-positive paces are ignored.
 * @param current_pace_sec_per_km Current pace from GPS
 * @param now_sec Run time (elapsed seconds) the pace arrived at
 * @return Updated PaceState
 */
PaceState pace_engine_update(int32_t current_pace_sec_per_km, uint32_t now_sec);

/**
 * Whether the latest pace is still live at run time now_sec.
 */
bool pace_engine_is_fresh(uint32_t now_sec);

/**
 * Advance the chase clock to run time now_sec. The stalker only moves while
 * chasing (there is a pace target) and the pace is live; otherwise it holds.
 * @return true if the stalker caught you just now
 */
bool pace_engine_advance(uint32_t now_sec, bool chasing);

/**
 * Get the current pace data.
 * @return Pointer to current PaceData (do not free)
 */
const PaceData* pace_engine_get_data(void);

/**
 * Adjust the target pace.
 * @param delta_sec Amount to adjust (positive = slower, negative = faster)
 */
void pace_engine_adjust_target(int32_t delta_sec);

/**
 * Start a fresh chase: head start restored, no live pace yet.
 */
void pace_engine_reset(void);

/**
 * Whether the stalker is close: within KILLER_CLOSE_CALL_M, or has you.
 */
bool pace_stalker_close(int32_t lead_m);

/**
 * Calculate pace state from delta (pure function for testing).
 * @param delta Difference between current and target pace (current - target)
 * @return The corresponding PaceState
 */
PaceState pace_calculate_state(int32_t delta);
