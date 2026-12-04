/**
 * hr_zone_window.h - Full-screen heart-rate zone picker (low - high bpm).
 */

#pragma once

/** Push the HR zone picker, initialized from the saved zone. */
void hr_zone_window_push(void);

/** The same picker with one dial: max heart rate, for intensity zones. */
void hr_zone_window_push_max(void);
