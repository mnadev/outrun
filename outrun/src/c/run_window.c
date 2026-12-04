/**
 * run_window.c - The run screen: live pace, the chase, and the summary.
 *
 * One canvas layer draws everything from the current run state, laid out per
 * screen shape. Top to bottom:
 *   elapsed time / distance
 *   hero number (current pace, or heart rate on a heart-rate step)
 *   target line
 *   chase meter: the stalker closing in on you, gap in meters
 *   context row (plan step, ghost rival, average pace, heart rate)
 *   status band in the stalker's voice
 */

#include "run_window.h"
#include "comm.h"
#include "haptic_feedback.h"
#include "pace_engine.h"
#include "plan.h"
#include "hr_monitor.h"
#include "hr_stats.h"
#include "readiness.h"
#include "run_session.h"
#include "run_state.h"
#include "settings.h"
#include "stalker_themes.h"
#include "ui.h"
#include "watch_interface.h"

#include <string.h>

// After this long with no pace ever, "Acquiring GPS" becomes "No GPS signal".
#define GPS_ACQUIRE_GRACE_SEC 30
// With the stalker close (or on you) the chase meter pulses at the
// rapid-heartbeat beat, so it reads as danger in motion: with a red accent, and
// on black-and-white screens.
#define METER_PULSE_MS 500
// How long the target line stays highlighted after UP/DOWN.
#define TARGET_FLASH_SEC 2

static Window *s_window;
static Layer *s_canvas;
static bool s_show_summary;
static bool s_tick_subscribed;
static uint32_t s_target_flash_until; // run-elapsed second the highlight ends
static char s_plan_name[PLAN_NAME_MAX];

typedef enum { HB_OFF, HB_SOFT, HB_RAPID } HbMode;
static HbMode s_hb_mode;
#if !defined(PBL_PLATFORM_APLITE)
// The picked plan can't start (it was re-sent and isn't there any more).
static bool s_plan_missing;
#endif
#if !defined(PBL_PLATFORM_APLITE)
// The mode we're waiting to enter, and the run time it first appeared. A mode
// switch only happens after the want has held for HB_HOLD_SEC of run time, so
// a noisy pace at the edge doesn't flap the heartbeat. Compiled out on
// aplite (immediate switching) to save RAM; the hold is UI polish, no host
// test covers it.
#define HB_HOLD_SEC 3
static HbMode s_hb_hold_want;
static uint32_t s_hb_hold_since;
#endif

static AppTimer *s_pulse_timer;
static bool s_pulse_dim; // in the pulse's dark half

static bool s_rival_active;
static char s_rival_buffer[32]; // as long as the info line it shows in

typedef struct {
  GRect top;   // elapsed + distance
  GRect hero;  // big number
  GRect sub;   // target line
  GRect meter; // chase meter
  GRect info;  // context row
  GRect band;  // status band
  int16_t pad; // side padding for left/right aligned text
  const char *top_font;
  const char *hero_font;
  const char *sub_font;
  const char *meter_font;
  const char *info_font;
  const char *band_font;
  int16_t band_px;
  int16_t heart_px;
} RunLayout;

static RunLayout layout_for(GRect b) {
  RunLayout l;
  l.hero_font = FONT_KEY_LECO_42_NUMBERS;
  l.meter_font = FONT_KEY_GOTHIC_14_BOLD;
#if defined(PBL_ROUND)
  // Everything stays inside the circle: the narrow top and bottom rows carry
  // the shortest text, and the band's words sit in its upper part.
  l.pad = 0;
  l.top = GRect(0, 14, b.size.w, 24);
  l.hero = GRect(0, 34, b.size.w, 48);
  l.sub = GRect(0, 82, b.size.w, 18);
  l.meter = GRect(26, 102, b.size.w - 52, 18);
  l.info = GRect(24, 122, b.size.w - 48, 22);
  l.band = GRect(0, 146, b.size.w, b.size.h - 146);
  l.top_font = FONT_KEY_GOTHIC_18_BOLD;
  l.sub_font = FONT_KEY_GOTHIC_14_BOLD;
  l.info_font = FONT_KEY_GOTHIC_18_BOLD;
  l.band_font = FONT_KEY_GOTHIC_14_BOLD;
  l.band_px = 14;
  l.heart_px = 9;
#elif PBL_DISPLAY_WIDTH >= 200
  l.pad = 8;
  l.top = GRect(0, 0, b.size.w, 30);
  l.hero = GRect(0, 34, b.size.w, 52);
  l.sub = GRect(0, 88, b.size.w, 24);
  l.meter = GRect(8, 118, b.size.w - 16, 26);
  l.info = GRect(0, 152, b.size.w, 32);
  l.band = GRect(0, 192, b.size.w, b.size.h - 192);
  l.top_font = FONT_KEY_GOTHIC_24_BOLD;
  l.sub_font = FONT_KEY_GOTHIC_18_BOLD;
  l.meter_font = FONT_KEY_GOTHIC_18_BOLD;
  l.info_font = FONT_KEY_GOTHIC_24_BOLD;
  l.band_font = FONT_KEY_GOTHIC_24_BOLD;
  l.band_px = 24;
  l.heart_px = 13;
#else
  l.pad = 5;
  l.top = GRect(0, 0, b.size.w, 22);
  l.hero = GRect(0, 22, b.size.w, 48);
  l.sub = GRect(0, 70, b.size.w, 18);
  l.meter = GRect(5, 92, b.size.w - 10, 20);
  l.info = GRect(0, 116, b.size.w, 24);
  l.band = GRect(0, b.size.h - 24, b.size.w, 24);
  l.top_font = FONT_KEY_GOTHIC_18_BOLD;
  l.sub_font = FONT_KEY_GOTHIC_14_BOLD;
  l.info_font = FONT_KEY_GOTHIC_18_BOLD;
  l.band_font = FONT_KEY_GOTHIC_18_BOLD;
  l.band_px = 18;
  l.heart_px = 9;
#endif
  return l;
}

// --- Run facts the screen is drawn from ------------------------------------

typedef struct {
  RunState state;
  const RunStats *stats;
  const PaceData *pace;
  const ThemeConfig *theme;
  const PlanSegment *segment; // current plan step, NULL on a quick run
  bool planned;
  bool fresh;       // live pace is current
  bool chasing;     // the stalker is running (there's a pace target)
  bool hr_hero;     // heart rate is the hero number (HR-target step + HR)
  uint8_t bpm;      // 0 when unknown
  uint8_t hr_lo;
  uint8_t hr_hi;
} RunView;

static RunView view_now(void) {
  RunView v;
  v.state = run_state_get();
  v.stats = run_state_get_stats();
  v.pace = pace_engine_get_data();
  v.theme = themes_get_current_config();
  v.planned = run_session_is_planned();
  v.segment = v.planned ? plan_progress_current_segment(run_session_get_progress())
                        : NULL;
  if (v.planned && !v.segment && v.state == RUN_IDLE) {
    v.segment = run_session_first_segment();
  }
  v.fresh = pace_engine_is_fresh(v.stats->elapsed_seconds);
  v.chasing = run_session_has_pace_target();

  const AppSettings *settings = settings_get();
  v.hr_lo = settings->hr_zone_lo;
  v.hr_hi = settings->hr_zone_hi;
  if (v.segment && v.segment->target_type == SEG_TARGET_HR) {
    v.hr_lo = (uint8_t)v.segment->target_lo;
    v.hr_hi = (uint8_t)v.segment->target_hi;
  }
  v.bpm = UI_HAS_HR && watch_heart_rate_available() ? watch_heart_rate() : 0;
  v.hr_hero = UI_HAS_HR && v.segment && v.segment->target_type == SEG_TARGET_HR &&
              v.bpm > 0 && v.state != RUN_IDLE;
  return v;
}

static GColor hr_color(const RunView *v) {
#if defined(PBL_COLOR)
  if (v->bpm > v->hr_hi) {
    return GColorRed;
  }
  if (v->bpm < v->hr_lo) {
    return GColorCyan;
  }
#endif
  (void)v;
  return GColorWhite;
}

static void format_distance(char *buffer, size_t size, uint32_t meters) {
  settings_format_distance_precise(buffer, size, meters);
}

static void format_remaining(char *buffer, size_t size, const PlanSegment *seg,
                             uint32_t remaining) {
  if (seg->end_type == SEG_END_DURATION) {
    ui_format_elapsed(buffer, size, remaining);
  } else {
    settings_format_distance_precise(buffer, size, remaining);
  }
}

// --- Regions -------------------------------------------------------------

static void draw_top(GContext *ctx, const RunLayout *l, const char *left,
                     const char *right, GColor color) {
  if (UI_ROUND) {
    char both[48]; // room for both callers' longest strings
    if (right && right[0]) {
      snprintf(both, sizeof(both), "%s  %s", left, right);
    } else {
      snprintf(both, sizeof(both), "%s", left);
    }
    ui_text(ctx, both, l->top_font, l->top, GTextAlignmentCenter, color);
    return;
  }
  GRect box = GRect(l->top.origin.x + l->pad, l->top.origin.y,
                    l->top.size.w - 2 * l->pad, l->top.size.h);
  if (!right || !right[0]) {
    ui_text(ctx, left, l->top_font, box, GTextAlignmentCenter, color);
    return;
  }
  ui_text(ctx, left, l->top_font, box, GTextAlignmentLeft, color);
  ui_text(ctx, right, l->top_font, box, GTextAlignmentRight, color);
}

// The chase: a track from the stalker's furthest point to you. The gap
// between you is lit; the stalker is a silhouette with glowing eyes that
// slides toward you as your lead shrinks. Frozen (dimmed) without live pace;
// pulsing while it's close or has you.
static void draw_meter(GContext *ctx, const RunLayout *l, int32_t lead_m,
                       bool live) {
  GRect r = l->meter;
  int16_t h = r.size.h;
  int16_t cy = r.origin.y + h / 2;
  int16_t you_r = h / 2 - 2;
  int16_t you_x = r.origin.x + r.size.w - h / 2;
  int16_t far_x = r.origin.x + h / 2;

  int32_t lead = lead_m;
  if (lead < 0) {
    lead = 0;
  }
  if (lead > KILLER_MAX_LEAD_M) {
    lead = KILLER_MAX_LEAD_M;
  }
  int16_t k_x = you_x - (int16_t)(((int32_t)(you_x - far_x) * lead) / KILLER_MAX_LEAD_M);

  // Close or caught: the gap is too small (or gone) to carry the pulse, so the
  // whole meter flashes a frame on the bright beat.
  bool close = live && pace_stalker_close(lead);
  bool bright = close && !s_pulse_dim;
  GColor alarm = PBL_IF_COLOR_ELSE(GColorRed, GColorWhite);
  if (bright) {
    graphics_context_set_stroke_color(ctx, alarm);
    graphics_draw_round_rect(ctx, r, h / 2 < 8 ? h / 2 : 8);
  }

  // Track.
  graphics_context_set_stroke_color(ctx, ui_faint());
  for (int16_t x = r.origin.x; x < k_x; x += 4) {
    graphics_draw_pixel(ctx, GPoint(x, cy));
    graphics_draw_pixel(ctx, GPoint(x + 1, cy));
  }

  // The lit gap, in a deep shade of the stalker's own color so the meters
  // read on it: throbs red to deep red on a close call (on black-and-white
  // screens it flashes between solid and outline).
  GColor fill = ui_shade(ui_stalker());
  bool hollow = false;
#if defined(PBL_COLOR)
  if (!live) {
    fill = GColorDarkGray;
  } else if (close) {
    fill = bright ? GColorRed : GColorBulgarianRose;
  }
#else
  hollow = close && !bright;
#endif
  int16_t inset = h / 5;
  if (you_x > k_x) {
    GRect gap = GRect(k_x, r.origin.y + inset, you_x - k_x, h - 2 * inset);
    if (hollow) {
      graphics_context_set_stroke_color(ctx, GColorWhite);
      graphics_draw_round_rect(ctx, gap, 2);
    } else {
      graphics_context_set_fill_color(ctx, fill);
      graphics_fill_rect(ctx, gap, 2, GCornersAll);
    }
  }

  // You.
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_circle(ctx, GPoint(you_x, cy), you_r);
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_draw_circle(ctx, GPoint(you_x, cy), you_r + 1);

  // The stalker, drawn last so a catch covers you.
  ui_draw_stalker(ctx, GPoint(k_x, cy), h / 2, GColorBlack,
                  live ? ui_stalker() : ui_faint());

  // Gap in meters: inside the lit gap when it fits, else in the dark behind.
  char label[8];
  snprintf(label, sizeof(label), "%ldm", (long)lead);
  int16_t label_w = ui_text_width(label, l->meter_font, r.size.w);
  int16_t gap_left = k_x + h / 2 + 1;
  int16_t gap_right = you_x - you_r - 2;
  int16_t text_y = cy - (UI_LARGE ? 13 : 10);
  if (gap_right - gap_left >= label_w + 2) {
    ui_text(ctx, label, l->meter_font,
            GRect(gap_left, text_y, gap_right - gap_left, h + 4),
            GTextAlignmentCenter, ui_text_on(hollow ? GColorBlack : fill));
  } else if (k_x - h / 2 - r.origin.x >= label_w + 2) {
    // Clear the track under the label so the dots don't strike through it.
    int16_t label_right = k_x - h / 2 - 2;
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, GRect(label_right - label_w - 2, cy - 1, label_w + 2, 3), 0,
                       GCornerNone);
    ui_text(ctx, label, l->meter_font,
            GRect(r.origin.x, text_y, label_right - r.origin.x, h + 4),
            GTextAlignmentRight, bright ? alarm : ui_dim());
  }
}

// Context row: text, and the heart rate when there is one. Text and heart
// rate share the row (left / right) on rectangular screens and sit together,
// centered, on round ones.
static void draw_info(GContext *ctx, const RunLayout *l, const char *text,
                      GColor text_color, uint8_t bpm, GColor heart_color) {
  GRect box = GRect(l->info.origin.x + l->pad, l->info.origin.y,
                    l->info.size.w - 2 * l->pad, l->info.size.h);
#if UI_HAS_HR
  if (bpm > 0) {
    // The intensity zone rides with the number ("157 Z4") when the row has
    // room for it; the context text (ghost, plan step) comes first.
    char hr[12];
    uint8_t zone = hr_zone_of(bpm, settings_get()->max_hr);
    if (zone > 0) {
      snprintf(hr, sizeof(hr), "%u Z%u", bpm, zone);
    } else {
      snprintf(hr, sizeof(hr), "%u", bpm);
    }
    int16_t hr_w = ui_text_width(hr, l->info_font, box.size.w) + 2;
    int16_t heart_w = l->heart_px + 3;
    int16_t text_w = ui_text_width(text, l->info_font, box.size.w);
    if (zone > 0 && text_w && text_w + 8 + heart_w + hr_w > box.size.w) {
      snprintf(hr, sizeof(hr), "%u", bpm);
      hr_w = ui_text_width(hr, l->info_font, box.size.w) + 2;
    }
    int16_t x; // where the heart rate starts
    if (UI_ROUND || !text_w) {
      int16_t spacer = text_w ? 8 : 0;
      x = box.origin.x + (box.size.w - text_w - spacer - heart_w - hr_w) / 2;
      ui_text(ctx, text, l->info_font, GRect(x, box.origin.y, text_w + 2, box.size.h),
              GTextAlignmentLeft, text_color);
      x += text_w + spacer;
    } else {
      x = box.origin.x + box.size.w - hr_w - heart_w;
      ui_text(ctx, text, l->info_font,
              GRect(box.origin.x, box.origin.y, x - box.origin.x - 6, box.size.h),
              GTextAlignmentLeft, text_color);
    }
    ui_draw_heart(ctx, GPoint(x, box.origin.y + (UI_LARGE ? 11 : 8)), l->heart_px,
                  heart_color);
    ui_text(ctx, hr, l->info_font, GRect(x + heart_w, box.origin.y, hr_w, box.size.h),
            GTextAlignmentLeft, heart_color);
    return;
  }
#endif
  (void)bpm;
  (void)heart_color;
  ui_text(ctx, text, l->info_font, box, GTextAlignmentCenter, text_color);
}

static void draw_band(GContext *ctx, const RunLayout *l, GColor bg, const char *text) {
  GRect band = l->band;
  if (UI_ROUND) {
    // Keep the text in the visible top of the band; the circle clips below.
    ui_band(ctx, band, bg, NULL, l->band_font, l->band_px);
    ui_band(ctx, GRect(band.origin.x, band.origin.y, band.size.w, 20), bg, text,
            l->band_font, l->band_px);
  } else {
    ui_band(ctx, band, bg, text, l->band_font, l->band_px);
  }
  if (gcolor_equal(bg, GColorBlack)) {
    // A black band on a black screen still needs an edge.
    graphics_context_set_stroke_color(ctx, ui_faint());
    graphics_draw_line(ctx, band.origin,
                       GPoint(band.origin.x + band.size.w, band.origin.y));
  }
}

// --- Status --------------------------------------------------------------

// Band colors. On black-and-white watches calm states are black and anything
// that needs attention inverts to white.
#define BAND_CALM PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack)
#define BAND_GOOD PBL_IF_COLOR_ELSE(GColorGreen, GColorBlack)
#define BAND_WARN PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite)
#define BAND_BAD PBL_IF_COLOR_ELSE(GColorRed, GColorWhite)

static const char *status_for(const RunView *v, GColor *bg) {
  switch (v->state) {
  case RUN_IDLE:
#if !defined(PBL_PLATFORM_APLITE)
    if (s_plan_missing) {
      *bg = BAND_BAD;
      return "PLAN MISSING";
    }
#endif
    *bg = ui_accent();
    return "SELECT TO START";
  case RUN_PAUSED:
    *bg = GColorWhite;
    return run_session_is_auto_paused() ? "AUTO-PAUSED" : "PAUSED";
  case RUN_COMPLETE:
    *bg = BAND_CALM;
    return "FINISHED";
  case RUN_ACTIVE:
  default:
    break;
  }

#if !defined(PBL_PLATFORM_APLITE)
  if (!v->fresh) {
    // The phone, not the sky: it's out of reach, or its GPS stopped (a
    // locked iPhone stops the app's GPS for good). Only the runner can fix
    // either.
    if (!connection_service_peek_pebble_app_connection()) {
      *bg = BAND_WARN;
      return "NO PHONE";
    }
    PhoneGps gps = run_session_phone_gps();
    if (gps != PHONE_GPS_OK) {
      *bg = BAND_WARN;
      return gps == PHONE_GPS_OFF ? "PHONE GPS OFF" : "CHECK PHONE";
    }
  }
#endif

  if (!v->chasing) {
    // A plan step without a pace target: speak to the heart rate, if any.
    if (UI_HAS_HR && v->segment && v->segment->target_type == SEG_TARGET_HR &&
        v->bpm > 0) {
      if (v->bpm > v->hr_hi) {
        *bg = BAND_BAD;
        return "EASE OFF";
      }
      if (v->bpm < v->hr_lo) {
        *bg = BAND_WARN;
        return "PICK IT UP";
      }
      *bg = BAND_GOOD;
      return "IN THE ZONE";
    }
    // Nothing to chase: say where you are in the plan.
    static char step[20];
    const PlanProgress *progress = run_session_get_progress();
    const RunPlan *plan = plan_store_get(progress->plan_index);
    *bg = BAND_CALM;
    if (!plan) {
      return "RUNNING";
    }
    snprintf(step, sizeof(step), "STEP %u OF %u", progress->segment_index + 1,
             plan->segment_count);
    return step;
  }

  if (!v->fresh) {
    *bg = BAND_CALM;
    if (!v->pace->has_pace) {
      return v->stats->elapsed_seconds < GPS_ACQUIRE_GRACE_SEC ? "ACQUIRING GPS"
                                                               : "NO GPS SIGNAL";
    }
    return "GPS LOST";
  }

  if (v->pace->distance_from_killer <= 0) {
    *bg = BAND_BAD;
    return v->theme->caught_message;
  }

  switch (v->pace->state) {
  case PACE_AHEAD:
    *bg = BAND_GOOD;
    return v->theme->ahead_message;
  case PACE_BEHIND:
    *bg = BAND_WARN;
    return v->theme->behind_message;
  case PACE_DANGER:
    *bg = BAND_BAD;
    return v->theme->behind_message;
  default:
    *bg = BAND_CALM;
    return "ON PACE";
  }
}

// --- Screens -------------------------------------------------------------

static void target_text(const RunView *v, char *buffer, size_t size) {
  const char *unit = settings_unit_suffix();
  if (v->segment) {
    char lo[8], hi[8];
    switch (v->segment->target_type) {
    case SEG_TARGET_PACE:
      settings_format_pace(lo, sizeof(lo), (int32_t)v->segment->target_lo);
      settings_format_pace(hi, sizeof(hi), (int32_t)v->segment->target_hi);
      snprintf(buffer, size, "TARGET %s-%s", lo, hi);
      return;
    case SEG_TARGET_HR:
      snprintf(buffer, size, "ZONE %u-%u BPM", v->segment->target_lo,
               v->segment->target_hi);
      return;
    default:
      snprintf(buffer, size, "ANY PACE");
      return;
    }
  }
  char target[8];
  settings_format_pace(target, sizeof(target), v->pace->target_pace_sec_per_km);
  snprintf(buffer, size, "TARGET %s %s", target, unit);
}

// What one frame of the ready or live screen says, region by region.
typedef struct {
  char top_left[24];
  char top_right[16]; // empty: top_left is centered
  GColor top_color;
  char hero[8];
  GColor hero_color;
  char sub[32];
  GColor sub_color;
  bool meter_live;
  char info[32];
  GColor info_color;
  uint8_t bpm; // heart rate for the context row, 0 for none
} RunFrame;

// "RUN 4:05": the plan step and what's left of it.
static void step_text(char *buffer, size_t size, const PlanSegment *seg,
                      uint32_t remaining) {
  char left[12];
  format_remaining(left, sizeof(left), seg, remaining);
  snprintf(buffer, size, "%s %s", plan_segment_label_caps(seg->label), left);
}

#if defined(PBL_HEALTH)
// The ready screen's HRV check (readiness.h): beats are timed while you get
// ready, where the watch can (Pebble Time 2).
static void begin_hrv_check(void) {
  if (hr_monitor_hrv_start()) {
    readiness_begin();
  }
}

static void end_hrv_check(void) {
  readiness_end();
  hr_monitor_hrv_stop();
}

// The check's line, brief for a corner. Nothing until the sensor has sent a
// beat: a watch without HRV, or one worn loose, says nothing.
static bool hrv_text(char *buffer, size_t size, bool brief, GColor *color) {
  if (readiness_state() == READINESS_OFF || readiness_beats() == 0) {
    return false;
  }
  uint16_t rmssd = readiness_rmssd();
  uint16_t usual = readiness_usual();
  *color = ui_dim();
  if (rmssd == 0) {
    snprintf(buffer, size, "%s", brief ? "HRV..." : "READING HRV...");
  } else if (brief || usual == 0) {
    snprintf(buffer, size, "HRV %u", rmssd);
    *color = GColorWhite;
  } else {
    snprintf(buffer, size, "HRV %u · USUAL %u", rmssd, usual);
    // Well under your usual: a hint to take it easy today.
    *color = readiness_low() ? BAND_WARN : GColorWhite;
  }
  return true;
}
#endif

// Ready: who's hunting you, the pace to hold, and the head start (or, where
// the watch measures it, how your heart-rate variability compares).
static void compose_ready(const RunView *v, RunFrame *f) {
  snprintf(f->top_left, sizeof(f->top_left), "%s", v->theme->stalker_name);
  f->top_color = ui_accent();
  f->hero_color = GColorWhite;
  f->sub_color = ui_dim();
  f->meter_live = true;
  f->info_color = ui_dim();
  if (!v->planned) {
    settings_format_pace(f->hero, sizeof(f->hero), v->pace->target_pace_sec_per_km);
    snprintf(f->sub, sizeof(f->sub), "TARGET PACE %s", settings_unit_suffix());
#if UI_FRILLS
    // UP/DOWN show as a stepper beside the pace (draw_frame).
    snprintf(f->info, sizeof(f->info), "%ldm HEAD START",
             (long)v->pace->distance_from_killer);
#else
    snprintf(f->info, sizeof(f->info), "UP/DOWN to adjust");
#endif
#if defined(PBL_HEALTH)
    hrv_text(f->info, sizeof(f->info), false, &f->info_color);
#endif
    return;
  }
  if (v->chasing) {
    settings_format_pace(f->hero, sizeof(f->hero), v->pace->target_pace_sec_per_km);
  } else {
    snprintf(f->hero, sizeof(f->hero), "--:--");
  }
  snprintf(f->sub, sizeof(f->sub), "%s", s_plan_name);
  if (v->segment) {
    step_text(f->info, sizeof(f->info), v->segment, v->segment->end_value);
  }
#if defined(PBL_HEALTH)
  // The step stays on the info line; the check takes the free corner.
  GColor unused;
  hrv_text(f->top_right, sizeof(f->top_right), true, &unused);
#endif
}

// Live: time and distance, your pace (or heart rate on a heart-rate step),
// the target, then the plan step, ghost rival or average pace.
static void compose_running(const RunView *v, RunFrame *f) {
  ui_format_elapsed(f->top_left, sizeof(f->top_left), v->stats->elapsed_seconds);
  format_distance(f->top_right, sizeof(f->top_right), v->stats->distance_meters);
  f->top_color = GColorWhite;

  f->hero_color = GColorWhite;
  if (v->hr_hero) {
    snprintf(f->hero, sizeof(f->hero), "%u", v->bpm);
    f->hero_color = hr_color(v);
  } else if (v->fresh && v->state == RUN_ACTIVE) {
    settings_format_pace(f->hero, sizeof(f->hero), v->pace->current_pace_sec_per_km);
    if (v->chasing) {
      f->hero_color = ui_pace_color(v->pace->state);
    }
  } else {
    snprintf(f->hero, sizeof(f->hero), "--:--");
    f->hero_color = ui_faint();
  }

  f->sub_color = ui_dim();
  if (v->state == RUN_PAUSED) {
    snprintf(f->sub, sizeof(f->sub), "SELECT to resume");
  } else {
    target_text(v, f->sub, sizeof(f->sub));
    if (s_target_flash_until > v->stats->elapsed_seconds) {
      f->sub_color = ui_accent();
    }
  }

  f->meter_live = v->chasing && v->fresh && v->state == RUN_ACTIVE;

  f->info_color = GColorWhite;
  if (v->state == RUN_PAUSED) {
    snprintf(f->info, sizeof(f->info), "BACK to finish");
    f->info_color = ui_dim();
  } else if (v->planned && v->segment) {
    const PlanProgress *progress = run_session_get_progress();
    step_text(f->info, sizeof(f->info), v->segment, plan_progress_remaining(progress));
  } else if (s_rival_active) {
    snprintf(f->info, sizeof(f->info), "%s", s_rival_buffer);
    f->info_color = ui_accent();
  } else if (v->stats->avg_pace_sec_per_km > 0) {
    char avg[8];
    settings_format_pace(avg, sizeof(avg), (int32_t)v->stats->avg_pace_sec_per_km);
    snprintf(f->info, sizeof(f->info), "AVG %s", avg);
    f->info_color = ui_dim();
  }
  // Heart rate shares the row only on quick runs: on a plan the step
  // countdown needs the room (and on heart-rate steps it's the hero); paused,
  // the last reading is stale.
  f->bpm = (v->planned || v->state == RUN_PAUSED) ? 0 : v->bpm;
}

static void draw_frame(GContext *ctx, const RunLayout *l, const RunView *v) {
  RunFrame f;
  memset(&f, 0, sizeof(f));
  if (v->state == RUN_IDLE) {
    compose_ready(v, &f);
  } else {
    compose_running(v, &f);
  }
  draw_top(ctx, l, f.top_left, f.top_right, f.top_color);
  ui_text(ctx, f.hero, l->hero_font, l->hero, GTextAlignmentCenter, f.hero_color);
  if (UI_FRILLS && v->state == RUN_IDLE && !v->planned) {
    // A quick run's pace is UP/DOWN away: a stepper beside the number, on
    // the side the buttons are.
    int16_t text_w = ui_text_width(f.hero, l->hero_font, l->hero.size.w);
    int16_t half = UI_LARGE ? 6 : 5;
    int16_t cx = l->hero.origin.x + (l->hero.size.w + text_w) / 2 + half + 5;
    int16_t cy = l->hero.origin.y + 29; // middle of the digits
    ui_draw_chevron(ctx, GPoint(cx, cy - half - 2), half, true, ui_accent());
    ui_draw_chevron(ctx, GPoint(cx, cy + half + 2), half, false, ui_accent());
  }
  ui_text(ctx, f.sub, l->sub_font, l->sub, GTextAlignmentCenter, f.sub_color);
  draw_meter(ctx, l, v->pace->distance_from_killer, f.meter_live);
  draw_info(ctx, l, f.info, f.info_color, f.bpm, hr_color(v));
  GColor bg;
  const char *status = status_for(v, &bg);
  draw_band(ctx, l, bg, status);
}

static void draw_stat(GContext *ctx, GRect cell, const char *label, const char *value,
                      const char *label_font, const char *value_font,
                      int16_t label_h, GTextAlignment align) {
  ui_text(ctx, label, label_font, GRect(cell.origin.x, cell.origin.y, cell.size.w, label_h),
          align, ui_dim());
  ui_text(ctx, value, value_font,
          GRect(cell.origin.x, cell.origin.y + label_h - 4, cell.size.w,
                cell.size.h - label_h + 4),
          align, GColorWhite);
}

#if UI_HAS_HR && defined(PBL_COLOR)
// Time in heart-rate zones as one bar, Z1 (easy, gray) to Z5 (red).
static void draw_zone_bar(GContext *ctx, GRect bar, const uint16_t *zone_sec) {
  static const uint8_t colors[HR_ZONE_COUNT] = {
      GColorLightGrayARGB8, GColorVividCeruleanARGB8, GColorGreenARGB8,
      GColorOrangeARGB8,    GColorRedARGB8};
  uint32_t total = 0;
  for (int i = 0; i < HR_ZONE_COUNT; i++) {
    total += zone_sec[i];
  }
  if (total == 0) {
    return;
  }
  int16_t x = bar.origin.x;
  uint32_t done = 0;
  for (int i = 0; i < HR_ZONE_COUNT; i++) {
    done += zone_sec[i];
    // Cumulative edges, so the segments always add up to the whole bar.
    int16_t end = bar.origin.x + (int16_t)(bar.size.w * done / total);
    if (end > x) {
      graphics_context_set_fill_color(ctx, (GColor){.argb = colors[i]});
      graphics_fill_rect(ctx, GRect(x, bar.origin.y, end - x, bar.size.h), 0, GCornerNone);
      x = end;
    }
  }
}
#endif

static void draw_summary(GContext *ctx, GRect b, const RunLayout *l, const RunView *v) {
  const RunStats *stats = v->stats;
  // Only a run the stalker actually chased gets a verdict.
  bool has_pace = v->pace->has_pace && v->pace->chased;
  bool escaped = has_pace && v->pace->distance_from_killer > 0;

  bool round = UI_ROUND;
  bool large = UI_LARGE;

  GColor bg = ui_accent();
  const char *verdict = "FINISHED";
  if (has_pace) {
    bg = escaped ? BAND_GOOD : BAND_BAD;
    verdict = escaped ? v->theme->escape_message : v->theme->caught_message;
  }
#if !defined(PBL_COLOR)
  bg = GColorWhite;
#endif

  char line[40];
  if (!has_pace) {
    snprintf(line, sizeof(line), "%s",
             s_plan_name[0] ? s_plan_name : (v->pace->has_pace ? "Run complete" : "No GPS pace"));
  } else if (escaped && v->pace->catches > 0) {
    snprintf(line, sizeof(line), "%ldm lead · caught %ux",
             (long)v->pace->distance_from_killer, v->pace->catches);
  } else if (escaped) {
    snprintf(line, sizeof(line), "%ldm lead · closest %ldm",
             (long)v->pace->distance_from_killer, (long)v->pace->closest_call);
  } else {
    snprintf(line, sizeof(line), "%s got you", v->theme->stalker_name);
  }

  int16_t grid_y;
  if (round) {
    // The top of the circle is narrow: a smaller verdict, set low in the band,
    // and the story of the chase under it.
    ui_band(ctx, GRect(0, 0, b.size.w, 54), bg, NULL, FONT_KEY_GOTHIC_24_BOLD, 24);
    ui_band(ctx, GRect(0, 20, b.size.w, 34), bg, verdict, FONT_KEY_GOTHIC_24_BOLD, 24);
    ui_text(ctx, line, FONT_KEY_GOTHIC_14_BOLD, GRect(18, 54, b.size.w - 36, 20),
            GTextAlignmentCenter, ui_dim());
    grid_y = 74;
  } else {
    // The verdict and the story of the chase: one block in the verdict's color.
    int16_t block_h = large ? 62 : 50;
    GColor ink = ui_text_on(bg);
    graphics_context_set_fill_color(ctx, bg);
    graphics_fill_rect(ctx, GRect(0, 0, b.size.w, block_h), 0, GCornerNone);
    ui_text(ctx, verdict, FONT_KEY_GOTHIC_28_BOLD, GRect(2, large ? 1 : -1, b.size.w - 4, 34),
            GTextAlignmentCenter, ink);
    ui_text(ctx, line, large ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD,
            GRect(2, large ? 32 : 27, b.size.w - 4, 22), GTextAlignmentCenter, ink);
    grid_y = block_h + (large ? 8 : 6);
  }

  // Stats grid: time, distance, average pace, and average heart rate if known.
  char values[4][12];
  const char *labels[4] = {"TIME", "DISTANCE", "AVG PACE", "AVG HR"};
  ui_format_elapsed(values[0], sizeof(values[0]), stats->elapsed_seconds);
  format_distance(values[1], sizeof(values[1]), stats->distance_meters);
  if (stats->avg_pace_sec_per_km > 0) {
    settings_format_pace(values[2], sizeof(values[2]), (int32_t)stats->avg_pace_sec_per_km);
  } else {
    snprintf(values[2], sizeof(values[2]), "--:--");
  }
  int cells = 3;
  if (UI_HAS_HR && stats->avg_hr_bpm > 0) {
    snprintf(values[3], sizeof(values[3]), "%lu", (unsigned long)stats->avg_hr_bpm);
    cells = 4;
  }

  const char *label_font = large ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD;
  const char *value_font = large ? FONT_KEY_GOTHIC_28_BOLD : FONT_KEY_GOTHIC_24_BOLD;
  int16_t label_h = large ? 20 : 16;
  int16_t cell_h = large ? 52 : 42;
  int16_t inset = round ? 20 : 6;
  int16_t col_w = (b.size.w - 2 * inset) / 2;
  for (int i = 0; i < cells; i++) {
    GTextAlignment align = round ? GTextAlignmentCenter
                                 : (i % 2 ? GTextAlignmentRight : GTextAlignmentLeft);
    draw_stat(ctx, GRect(inset + (i % 2) * col_w, grid_y + (i / 2) * cell_h, col_w, cell_h),
              labels[i], values[i], label_font, value_font, label_h, align);
  }
#if UI_HAS_HR && defined(PBL_COLOR)
  if (cells == 4) {
    // Under the heart rate: where it spent the run, zone by zone.
    int16_t bar_inset = round ? 36 : inset;
    draw_zone_bar(ctx, GRect(bar_inset, grid_y + 2 * cell_h + (round ? 2 : 1),
                             b.size.w - 2 * bar_inset, large ? 6 : 4),
                  run_session_zone_seconds());
  }
#endif

  if (!round) {
    int16_t hint_h = large ? 26 : 20;
    ui_text(ctx, "SELECT to finish", large ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14,
            GRect(0, b.size.h - hint_h, b.size.w, hint_h), GTextAlignmentCenter,
            ui_dim());
  }
}

static void canvas_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, b, 0, GCornerNone);

  RunLayout l = layout_for(b);
  RunView v = view_now();

  if (s_show_summary && v.state == RUN_COMPLETE) {
    draw_summary(ctx, b, &l, &v);
  } else {
    draw_frame(ctx, &l, &v);
  }
}

// --- Lifecycle -------------------------------------------------------------

// The chase heartbeat: silent when safe, the stalker's pulse when you fall
// behind, its frantic beat when it's about to catch you. Only while there is a
// live pace to judge, and re-armed only when the level changes.
static void update_heartbeat(const RunView *v) {
  HbMode want = HB_OFF;
  if (v->state == RUN_ACTIVE && v->chasing && v->fresh) {
    if (v->pace->state == PACE_DANGER) {
      want = HB_RAPID;
    } else if (v->pace->state == PACE_BEHIND) {
      want = HB_SOFT;
    }
  }
#if defined(PBL_PLATFORM_APLITE)
  // aplite: immediate switching (no hold) to save RAM.
  if (want == s_hb_mode) {
    return;
  }
  s_hb_mode = want;
  if (want == HB_OFF) {
    haptic_stop_heartbeat();
  } else {
    haptic_start_heartbeat(want == HB_RAPID);
  }
#else
  uint32_t now = v->stats->elapsed_seconds;
  if (want == HB_OFF) {
    // Off is immediate: a pause, plan step or GPS loss silences it at once.
    s_hb_hold_want = HB_OFF;
    if (want != s_hb_mode) {
      s_hb_mode = want;
      haptic_stop_heartbeat();
    }
    return;
  }
  if (want == s_hb_mode) {
    s_hb_hold_want = want;
    return;
  }
  if (want != s_hb_hold_want || now < s_hb_hold_since) {
    s_hb_hold_want = want;
    s_hb_hold_since = now;
    return;
  }
  if (now - s_hb_hold_since >= HB_HOLD_SEC) {
    s_hb_mode = want;
    haptic_start_heartbeat(want == HB_RAPID);
  }
#endif
}

static void pulse_timer_callback(void *data) {
  (void)data;
  s_pulse_timer = NULL;
  if (!s_canvas) {
    return;
  }
  s_pulse_dim = !s_pulse_dim;
  s_pulse_timer = app_timer_register(METER_PULSE_MS, pulse_timer_callback, NULL);
  layer_mark_dirty(s_canvas);
}

static void stop_pulse(void) {
  if (s_pulse_timer) {
    app_timer_cancel(s_pulse_timer);
    s_pulse_timer = NULL;
  }
  s_pulse_dim = false;
}

// The meter pulses only while there's a live chase and the stalker is close
// or has you.
static void update_pulse(const RunView *v) {
  bool want = v->state == RUN_ACTIVE && v->chasing && v->fresh &&
              pace_stalker_close(v->pace->distance_from_killer);
  if (want && !s_pulse_timer) {
    s_pulse_dim = false;
    s_pulse_timer = app_timer_register(METER_PULSE_MS, pulse_timer_callback, NULL);
  } else if (!want) {
    stop_pulse();
  }
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed);

static void subscribe_tick(void) {
  if (!s_tick_subscribed) {
    tick_timer_service_subscribe(SECOND_UNIT, tick_handler);
    s_tick_subscribed = true;
  }
}

static void unsubscribe_tick(void) {
  if (s_tick_subscribed) {
    tick_timer_service_unsubscribe();
    s_tick_subscribed = false;
  }
}

void run_window_update(void) {
  if (!s_window || !s_canvas) {
    return;
  }
  RunView v = view_now();
  update_heartbeat(&v);
  update_pulse(&v);
  layer_mark_dirty(s_canvas);
}

void run_window_show_summary(void) {
  s_show_summary = true;
  unsubscribe_tick();
  run_window_update();
}

void run_window_show_segment_alert(const char *rival_name) {
  bool was_active = s_rival_active;
  s_rival_active = true;
  // The phone sends display-ready text ("vs Your PR", "ghost +12m").
  snprintf(s_rival_buffer, sizeof(s_rival_buffer), "%s",
           rival_name ? rival_name : "Rival");
  // Jump scare only when the rival first appears during a live run here.
  if (!was_active && s_window && run_session_is_active()) {
    haptic_jump_scare();
  }
  run_window_update();
}

void run_window_hide_segment_alert(void) {
  s_rival_active = false;
  run_window_update();
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  (void)tick_time;
  if (!(units_changed & SECOND_UNIT) || run_state_get() != RUN_ACTIVE) {
    return;
  }
  run_state_tick();
  run_session_tick();
  if (run_state_get() == RUN_COMPLETE) {
    run_window_show_summary(); // a plan just finished
    return;
  }
  run_window_update();
}

static void start_run(void) {
#if defined(PBL_HEALTH)
  end_hrv_check();
#endif
  bool started = run_session_get_type() == SESSION_PLANNED
                     ? run_session_start_planned(run_session_pending_plan_index())
                     : run_session_start_quick();
  if (started) {
    s_show_summary = false;
    s_rival_active = false;
    subscribe_tick();
  }
#if !defined(PBL_PLATFORM_APLITE)
  // Show "PLAN MISSING" when the picked plan can't start, clear it when it can.
  s_plan_missing = !started && run_session_get_type() == SESSION_PLANNED;
  run_window_update();
#endif
}

static void pause_run(void) {
  run_session_pause();
  run_window_update();
}

static void resume_run(void) {
  run_session_resume();
  run_window_update();
}

static void finish_run(void) {
  run_state_stop();
  run_session_stop();
  run_window_show_summary();
}

// Leave the run screen from the ready or summary state.
static void close_window(void) {
  run_state_reset();
  run_session_init();
  s_show_summary = false;
  window_stack_pop(true);
}

static void select_click_handler(ClickRecognizerRef recognizer, void *context) {
  switch (run_state_get()) {
  case RUN_IDLE:
    start_run();
    break;
  case RUN_ACTIVE:
    pause_run();
    break;
  case RUN_PAUSED:
    resume_run();
    break;
  case RUN_COMPLETE:
    close_window();
    return;
  }
  run_window_update();
}

static void select_long_click_handler(ClickRecognizerRef recognizer, void *context) {
  RunState state = run_state_get();
  if (state == RUN_ACTIVE || state == RUN_PAUSED) {
    finish_run();
  }
}

// BACK never ends a live run by accident: the first press pauses (or holds an
// auto-pause), a press while paused finishes. From the ready and summary
// screens it leaves.
static void back_click_handler(ClickRecognizerRef recognizer, void *context) {
  switch (run_state_get()) {
  case RUN_ACTIVE:
    pause_run();
    return;
  case RUN_PAUSED:
    if (run_session_is_auto_paused()) {
      pause_run();
    } else {
      finish_run();
    }
    return;
  default:
    close_window();
    return;
  }
}

static void adjust_target(int direction) {
  if (run_session_is_planned() || run_state_get() == RUN_COMPLETE) {
    return;
  }
  // Step the displayed pace, so UP/DOWN moves the shown number by exactly one
  // step in either unit.
  int32_t stepped =
      settings_step_target_pace(pace_engine_get_data()->target_pace_sec_per_km,
                                direction);
  pace_engine_set_target(stepped);
  int32_t target = pace_engine_get_data()->target_pace_sec_per_km;
  if (run_state_get() == RUN_IDLE) {
    // Picking today's pace on the ready screen keeps it for next time too.
    settings_set_target_pace(target);
  } else {
    comm_send_target_pace(target);
    s_target_flash_until = run_state_get_stats()->elapsed_seconds + TARGET_FLASH_SEC;
  }
  run_window_update();
}

static void up_click_handler(ClickRecognizerRef recognizer, void *context) {
  adjust_target(-1); // faster
}

static void down_click_handler(ClickRecognizerRef recognizer, void *context) {
  adjust_target(+1); // slower
}

static void click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click_handler);
  window_long_click_subscribe(BUTTON_ID_SELECT, 700, select_long_click_handler, NULL);
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 300, up_click_handler);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 300, down_click_handler);
  window_single_click_subscribe(BUTTON_ID_BACK, back_click_handler);
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  window_set_background_color(window, GColorBlack);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, canvas_update);
  layer_add_child(root, s_canvas);

  RunState state = run_state_get();
  if (state == RUN_ACTIVE || state == RUN_PAUSED) {
    subscribe_tick();
  }
  run_window_update();
}

static void window_unload(Window *window) {
#if defined(PBL_HEALTH)
  end_hrv_check();
#endif
  unsubscribe_tick();
  haptic_stop_heartbeat();
  s_hb_mode = HB_OFF;
#if !defined(PBL_PLATFORM_APLITE)
  s_hb_hold_want = HB_OFF;
  s_hb_hold_since = 0;
#endif
  stop_pulse();
  layer_destroy(s_canvas);
  s_canvas = NULL;
  window_destroy(s_window);
  s_window = NULL;
}

static void push_window(void) {
  s_window = window_create();
  s_show_summary = false;
  s_hb_mode = HB_OFF;
#if !defined(PBL_PLATFORM_APLITE)
  s_plan_missing = false;
  s_hb_hold_want = HB_OFF;
  s_hb_hold_since = 0;
#endif
  s_rival_active = false;
  s_target_flash_until = 0;
  window_set_click_config_provider(s_window, click_config_provider);
  window_set_window_handlers(s_window,
                             (WindowHandlers){.load = window_load, .unload = window_unload});
  window_stack_push(s_window, true);
}

void run_window_push_quick(void) {
  run_session_prepare_quick();
  s_plan_name[0] = '\0';
  push_window();
#if defined(PBL_HEALTH)
  begin_hrv_check();
#endif
}

void run_window_push_planned(uint8_t plan_index) {
  run_session_prepare_planned(plan_index);
  const RunPlan *plan = plan_store_get(plan_index);
  snprintf(s_plan_name, sizeof(s_plan_name), "%s", plan ? plan->name : "Plan");
  push_window();
#if defined(PBL_HEALTH)
  begin_hrv_check();
#endif
}
