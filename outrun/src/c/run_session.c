/**
 * run_session.c - Coordinates quick runs and planned runs
 */

#include "run_session.h"
#include "auto_pause.h"
#include "comm.h"
#include "feedback.h"
#include "hr_stats.h"
#include "pace_engine.h"
#include "run_state.h"
#include "run_summary.h"
#include "settings.h"
#include "steps.h"
#include "watch_interface.h"

// Auto-pause after this many consecutive stopped seconds (phone-reported).
#define AUTO_PAUSE_STOPPED_SEC 5
// A phone drop of at most this many meters is a probation clawback (the phone
// took back a provisional credit of at most ~15 m): hold the run until the
// phone catches up. A bigger drop is an app restart counting from 0 again.
#define PHONE_CLAWBACK_M 20

#if !defined(PBL_PLATFORM_APLITE)
// The phone sends a GPS_STATE every 5 s when it has no report to send, so
// this long without a word means its GPS isn't running at all.
#define PHONE_GPS_SILENT_SEC 15
static uint32_t s_phone_gps_sec;  // run time of the phone's last GPS word
static uint8_t s_phone_gps_state; // its last GPS_STATE (0: a report)
// The watch's pedometer: good GPS teaches the stride, a GPS gap spends it.
// After this many seconds without a phone report the distance moves with the
// steps (a report a second is normal).
#define BRIDGE_AFTER_SEC 3
static Steps s_steps;
static uint32_t s_bridge_mm;     // steps' distance through the current GPS gap
static uint32_t s_seen_pace_sec; // the last phone report the pedometer saw
static uint32_t s_quiet_sec;     // run seconds since the phone last reported
static uint32_t s_pending_steps; // steps since then
static uint32_t s_cal_distance;  // run distance at the last report
static bool s_cal_valid;
#endif

static SessionType s_session_type;
static uint8_t s_pending_plan_index;
static PlanProgress s_plan_progress;
static AlertState s_alert_state;
static uint32_t s_segment_start_elapsed;
static uint32_t s_segment_start_distance;
static HrStats s_hr_stats;
static AutoPauseState s_auto_pause;
// Latest movement state reported by the phone. Defaults to moving so a run with
// no movement feed (offline / older phone) never auto-pauses.
static bool s_moving = true;
// Phone distance mapping: run = offset + phone, so the run never goes
// backwards. peak is the highest phone reading under this offset.
static uint32_t s_phone_offset;
static uint32_t s_phone_peak;

static void apply_segment_targets(const PlanSegment *segment) {
  if (!segment) {
    return;
  }

  if (segment->target_type == SEG_TARGET_PACE) {
    int32_t mid = ((int32_t)segment->target_lo + (int32_t)segment->target_hi) / 2;
    pace_engine_set_target(mid);
  }
}

static void build_alert_input(AlertInput *input, int32_t current_pace) {
  const AppSettings *settings = settings_get();
  const PlanSegment *segment = plan_progress_current_segment(&s_plan_progress);

  input->current_pace_sec_per_km = current_pace;
  input->current_hr = watch_heart_rate();
  input->hr_available = watch_heart_rate_available();
  input->pace_alerts_enabled = settings->pace_alerts_enabled;
  input->hr_alerts_enabled = settings->hr_alerts_enabled;

  if (s_session_type == SESSION_PLANNED && segment) {
    if (segment->target_type == SEG_TARGET_PACE) {
      input->pace_lo_sec_per_km = (int32_t)segment->target_lo;
      input->pace_hi_sec_per_km = (int32_t)segment->target_hi;
    } else {
      input->pace_lo_sec_per_km = 0;
      input->pace_hi_sec_per_km = 9999;
      input->pace_alerts_enabled = false;
    }

    if (segment->target_type == SEG_TARGET_HR) {
      input->hr_lo = (uint8_t)segment->target_lo;
      input->hr_hi = (uint8_t)segment->target_hi;
    } else {
      input->hr_lo = settings->hr_zone_lo;
      input->hr_hi = settings->hr_zone_hi;
      input->hr_alerts_enabled = false;
    }
  } else {
    int32_t target = pace_engine_get_data()->target_pace_sec_per_km;
    input->pace_lo_sec_per_km = target - PACE_TOLERANCE_SOFT;
    input->pace_hi_sec_per_km = target + PACE_TOLERANCE_SOFT;
    input->hr_lo = settings->hr_zone_lo;
    input->hr_hi = settings->hr_zone_hi;
  }
}

#if !defined(PBL_PLATFORM_APLITE)
// A start or resume: count steps from here on. A gap's bridged distance
// stays until the phone's next report settles it.
static void restart_steps(void) {
  steps_rebase(&s_steps);
  s_quiet_sec = 0;
  s_pending_steps = 0;
  s_cal_valid = false;
}
#endif

// The phone keeps the target for the run it saves and judges (0 for a plan
// step without one, so a recovery jog isn't judged against the last pace).
static void send_target_to_phone(void) {
  comm_send_target_pace(run_session_has_pace_target()
                            ? pace_engine_get_data()->target_pace_sec_per_km
                            : 0);
}

// Shared by every way a run begins: clean alert, HR and auto-pause state.
static void begin_run(void) {
  alert_engine_reset(&s_alert_state);
  hr_stats_reset(&s_hr_stats);
  auto_pause_reset(&s_auto_pause);
  s_moving = true;
  s_phone_offset = 0;
  s_phone_peak = 0;
  watch_heart_rate_start();
  comm_send_command(CMD_START);
  send_target_to_phone();
#if !defined(PBL_PLATFORM_APLITE)
  s_phone_gps_sec = 0;
  s_phone_gps_state = 0;
  steps_reset(&s_steps);
  s_bridge_mm = 0;
  s_seen_pace_sec = UINT32_MAX; // pace times start at 0: none seen yet
  restart_steps();
#endif
}

void run_session_init(void) {
  s_session_type = SESSION_NONE;
  s_pending_plan_index = 0;
  plan_progress_init(&s_plan_progress);
  alert_engine_init(&s_alert_state);
  s_segment_start_elapsed = 0;
  s_segment_start_distance = 0;
  hr_stats_reset(&s_hr_stats);
  auto_pause_init(&s_auto_pause);
  s_moving = true;
  s_phone_offset = 0;
  s_phone_peak = 0;
}

void run_session_prepare_quick(void) {
  run_session_init();
  pace_engine_init(settings_get()->target_pace_sec_per_km);
}

void run_session_prepare_planned(uint8_t plan_index) {
  run_session_init();
  s_session_type = SESSION_PLANNED;
  s_pending_plan_index = plan_index;
  pace_engine_init(settings_get()->target_pace_sec_per_km);
  apply_segment_targets(run_session_first_segment());
}

uint8_t run_session_pending_plan_index(void) { return s_pending_plan_index; }

const PlanSegment *run_session_first_segment(void) {
  const RunPlan *plan = plan_store_get(s_pending_plan_index);
  if (s_session_type != SESSION_PLANNED || !plan || plan->segment_count == 0) {
    return NULL;
  }
  return &plan->segments[0];
}

SessionType run_session_get_type(void) { return s_session_type; }

bool run_session_start_quick(void) {
  if (!run_state_start()) {
    return false;
  }

  s_session_type = SESSION_QUICK;
  pace_engine_init(settings_get()->target_pace_sec_per_km);
  begin_run();
  return true;
}

bool run_session_start_planned(uint8_t plan_index) {
  if (!plan_progress_start(&s_plan_progress, plan_index)) {
    return false;
  }
  if (!run_state_start()) {
    plan_progress_init(&s_plan_progress);
    return false;
  }

  s_session_type = SESSION_PLANNED;
  s_pending_plan_index = plan_index;
  s_segment_start_elapsed = 0;
  s_segment_start_distance = 0;
  apply_segment_targets(plan_progress_current_segment(&s_plan_progress));
  pace_engine_reset();
  begin_run();
  return true;
}

void run_session_stop(void) {
  watch_heart_rate_stop();
#if !defined(PBL_PLATFORM_APLITE)
  // The phone saves what the wrist showed; snapshot it before the reset.
  uint8_t summary[RUN_SUMMARY_LEN];
  const RunStats *stats = run_state_get_stats();
  uint32_t cadence = stats->elapsed_seconds
                         ? s_steps.total * 60 / stats->elapsed_seconds : 0;
  run_summary_pack(summary, stats, pace_engine_get_data(),
                   s_session_type == SESSION_PLANNED, s_plan_progress.completed,
                   s_plan_progress.plan_index, s_hr_stats.zone_sec,
                   cadence > UINT8_MAX ? UINT8_MAX : (uint8_t)cadence);
  comm_send_stop(summary);
#else
  comm_send_stop(NULL);
#endif
  s_session_type = SESSION_NONE;
  plan_progress_init(&s_plan_progress);
  alert_engine_reset(&s_alert_state);
  auto_pause_reset(&s_auto_pause);
  s_moving = true;
}

void run_session_pause(void) {
  // Pausing during an auto-pause takes it over: the run stays paused, won't
  // auto-resume, and the phone is told to stop tracking.
  bool take_over = run_state_get() == RUN_PAUSED && s_auto_pause.active;
  if (!take_over && !run_state_pause()) {
    return;
  }
  watch_heart_rate_stop();
  run_session_reset_auto_pause(); // manual pause overrides auto-pause
  comm_send_command(CMD_PAUSE);
  feedback_fire(HAPTIC_RUN_PAUSED);
}

void run_session_resume(void) {
  if (!run_state_resume()) {
    return;
  }
  watch_heart_rate_start();
  run_session_reset_auto_pause(); // manual resume clears any auto-pause
  pace_engine_rebase();
#if !defined(PBL_PLATFORM_APLITE)
  restart_steps(); // steps taken while paused don't count
#endif
  comm_send_command(CMD_RESUME);
  feedback_fire(HAPTIC_RUN_RESUMED);
}

// Phone-reported movement. Drives GPS auto-pause: when paired, the watch pauses
// the run after a sustained stop and resumes the moment movement returns. The
// auto-pause deliberately does NOT tell the phone to stop tracking, so the phone
// keeps reporting movement and can trigger the resume.
void run_session_set_moving(bool moving) {
  s_moving = moving;
  if (auto_pause_on_moving(&s_auto_pause, moving)) {
    run_state_resume();
    pace_engine_rebase();
#if !defined(PBL_PLATFORM_APLITE)
    restart_steps();
#endif
    watch_heart_rate_start();
    feedback_fire(HAPTIC_RUN_RESUMED);
  }
}

bool run_session_is_auto_paused(void) { return s_auto_pause.active; }

// Manual pause/resume/stop overrides auto-pause so it won't auto-resume a run
// the user deliberately paused, or keep a stale stopped-counter.
void run_session_reset_auto_pause(void) {
  auto_pause_reset(&s_auto_pause);
  s_moving = true;
}

// The phone's cumulative meters only grow, except a probation clawback (at
// most ~15 m, when the phone reverts a false moving entry) and an app
// restart (which counts from 0 again). The run is offset + phone so it never
// goes backwards: a clawback-sized drop holds until the phone catches up
// (the credit gets paid back), a bigger drop re-anchors the offset so the
// run carries on from where it was, and the restart gap costs nothing.
void run_session_set_phone_distance(uint32_t phone_m) {
#if !defined(PBL_PLATFORM_APLITE)
  if (s_bridge_mm) {
    // Back from a GPS gap: keep the longer of the steps' distance and the
    // phone's straight line across it (both start where the gap began).
    // To the nearest meter: never less than the whole meters shown.
    uint32_t bridge_m = (s_bridge_mm + 500) / 1000;
    uint32_t line_m = phone_m > s_phone_peak ? phone_m - s_phone_peak : 0;
    if (bridge_m > line_m) {
      s_phone_offset += bridge_m - line_m;
    }
    s_bridge_mm = 0;
  }
  // A restart or a clawback: the distance doesn't move with you on this
  // report, so it teaches the stride nothing (the next report starts over).
  if (phone_m < s_phone_peak) {
    s_cal_valid = false;
  }
#endif
  // (A restart within PHONE_CLAWBACK_M of the peak, i.e. in a run's first
  // ~20 m, reads as a clawback: it holds briefly instead of rebasing.)
  if (phone_m < s_phone_peak && s_phone_peak - phone_m > PHONE_CLAWBACK_M) {
    // Restart: fold the run so far (offset + peak) into the offset.
    s_phone_offset += s_phone_peak - phone_m;
    s_phone_peak = phone_m;
    pace_engine_rebase();
  }
  if (phone_m >= s_phone_peak) {
    s_phone_peak = phone_m;
    run_state_set_distance(s_phone_offset + phone_m);
  }
  // Otherwise a clawback: hold; the phone pays the credit back as it climbs.
}

void run_session_on_segment_change(void) {
  feedback_fire(HAPTIC_SEGMENT_CHANGE);
  const PlanSegment *segment = plan_progress_current_segment(&s_plan_progress);
  apply_segment_targets(segment);
  alert_engine_reset(&s_alert_state);
  send_target_to_phone();
}

#if !defined(PBL_PLATFORM_APLITE)
const uint16_t *run_session_zone_seconds(void) { return s_hr_stats.zone_sec; }

void run_session_note_phone_gps(uint8_t gps_state) {
  s_phone_gps_sec = run_state_get_stats()->elapsed_seconds;
  s_phone_gps_state = gps_state;
}

PhoneGps run_session_phone_gps(void) {
  if (run_state_get_stats()->elapsed_seconds - s_phone_gps_sec >=
      PHONE_GPS_SILENT_SEC) {
    return PHONE_GPS_SILENT;
  }
  return s_phone_gps_state == GPS_STATE_OFF ? PHONE_GPS_OFF : PHONE_GPS_OK;
}
#endif

void run_session_phone_ready(void) {
  // A phone app that started mid-run (the OS killed it and it came back)
  // isn't tracking: tell it the run goes on. Harmless if it already was; a
  // manual pause stays a pause.
  RunState state = run_state_get();
  if (state == RUN_ACTIVE || (state == RUN_PAUSED && s_auto_pause.active)) {
    comm_send_command(CMD_RESUME);
    send_target_to_phone();
  }
}

#if !defined(PBL_PLATFORM_APLITE)
// Good GPS teaches the stride: the distance between two close phone reports
// over the steps taken meanwhile. A GPS gap spends it, the distance moving
// with every step since the last report, until the phone's distance comes
// back (run_session_set_phone_distance keeps the longer of the two).
static void track_steps(uint16_t stepped, uint32_t distance) {
  const PaceData *pace = pace_engine_get_data();
  bool reported = pace->has_pace && pace->last_pace_sec != s_seen_pace_sec;
  s_seen_pace_sec = pace->last_pace_sec;
  s_pending_steps += stepped;
  if (reported) {
    if (s_cal_valid && s_quiet_sec <= BRIDGE_AFTER_SEC && distance >= s_cal_distance) {
      steps_calibrate(&s_steps, (uint16_t)s_pending_steps, distance - s_cal_distance);
    } else {
      // A start, a resume or the end of a gap: the distance since the last
      // report is none or a straight line, and teaches nothing.
      steps_calibrate_restart(&s_steps);
    }
    s_cal_distance = distance;
    s_cal_valid = true;
    s_pending_steps = 0;
    s_quiet_sec = 0;
    return;
  }
  if (++s_quiet_sec > BRIDGE_AFTER_SEC && s_steps.stride_mm) {
    // As the gap opens, every step since the last report; then each second's.
    s_bridge_mm += steps_mm(&s_steps, s_quiet_sec == BRIDGE_AFTER_SEC + 1
                                          ? s_pending_steps : stepped);
    run_state_set_distance(s_phone_offset + s_phone_peak + s_bridge_mm / 1000);
  }
}
#endif

void run_session_tick(void) {
  RunState state = run_state_get();
  if (state != RUN_ACTIVE) {
    return;
  }

  bool moving = s_moving;
#if !defined(PBL_PLATFORM_APLITE)
  uint16_t stepped = steps_tick(&s_steps, watch_step_count());
  // The watch's own pedometer: a running cadence is moving, whatever the
  // phone's GPS makes of it.
  if (steps_cadence(&s_steps) >= STEPS_RUNNING_SPM) {
    moving = true;
  }
#endif

  // Auto-pause if the phone has reported the runner stopped for long enough.
  // No CMD_PAUSE is sent: the phone keeps GPS on so it can report the resume.
  if (auto_pause_tick(&s_auto_pause, moving, AUTO_PAUSE_STOPPED_SEC)) {
    run_state_pause();
    watch_heart_rate_stop();
    feedback_fire(HAPTIC_RUN_PAUSED);
    return;
  }

  const RunStats *stats = run_state_get_stats();
  uint32_t now = stats->elapsed_seconds;
  uint8_t bpm = watch_heart_rate();
  hr_stats_add(&s_hr_stats, bpm);
  run_state_set_avg_hr(hr_stats_average(&s_hr_stats));
#if !defined(PBL_PLATFORM_APLITE)
  hr_stats_count_zone(&s_hr_stats, bpm, settings_get()->max_hr);
#endif

  if (s_session_type == SESSION_PLANNED && s_plan_progress.active) {
    uint32_t seg_elapsed = now - s_segment_start_elapsed;
    // The run distance never goes backwards (the phone feed holds or carries
    // on across clawbacks and restarts), and segment starts are snapshots of
    // it, so this subtraction can't wrap.
    uint32_t seg_distance = stats->distance_meters - s_segment_start_distance;

    uint8_t before = s_plan_progress.segment_index;
    plan_progress_tick(&s_plan_progress, seg_elapsed, seg_distance);

    if (s_plan_progress.completed) {
      // Workout done: say so on the wrist, then end the run.
      feedback_fire(HAPTIC_PLAN_COMPLETE);
      run_state_stop();
      run_session_stop();
      return;
    }

    if (s_plan_progress.segment_index != before) {
      // Steps crossed this tick may leave some over (plan_progress_tick
      // carries it): the new step started that much earlier.
      s_segment_start_elapsed = now - s_plan_progress.segment_elapsed_sec;
      s_segment_start_distance =
          stats->distance_meters - s_plan_progress.segment_distance_m;
      run_session_on_segment_change();
    }
  }

  // The stalker only runs when there's a pace to hold, and only on live pace.
  if (pace_engine_advance(now, run_session_has_pace_target(),
                          stats->distance_meters)) {
    feedback_fire(HAPTIC_CAUGHT);
  }

  bool fresh = pace_engine_is_fresh(now);
#if !defined(PBL_PLATFORM_APLITE)
  track_steps(stepped, stats->distance_meters);
#endif
  AlertInput input;
  // Alerts and state follow the smoothed pace; the hero keeps the raw pace.
  build_alert_input(&input, fresh ? pace_engine_smoothed_pace() : 0);

  AlertType alert = alert_engine_tick(&s_alert_state, &input);
  if (alert != ALERT_NONE) {
    feedback_fire(haptic_event_for_alert(alert));
  }
}

const PlanProgress *run_session_get_progress(void) { return &s_plan_progress; }

bool run_session_is_planned(void) {
  return s_session_type == SESSION_PLANNED;
}

bool run_session_is_active(void) {
  RunState state = run_state_get();
  return state == RUN_ACTIVE || state == RUN_PAUSED;
}

bool run_session_has_pace_target(void) {
  if (s_session_type != SESSION_PLANNED) {
    return true;
  }
  const PlanSegment *segment = s_plan_progress.active
                                   ? plan_progress_current_segment(&s_plan_progress)
                                   : run_session_first_segment();
  return segment && segment->target_type == SEG_TARGET_PACE;
}
