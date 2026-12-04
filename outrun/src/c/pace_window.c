/**
 * pace_window.c - Target-pace picker styled after the Pebble alarm screen.
 *
 * Two dials (minutes : seconds) shown in the user's display unit. UP/DOWN spin
 * the highlighted dial (hold to repeat), SELECT advances minutes -> seconds ->
 * save, BACK cancels. The edited value is kept in display seconds and clamped
 * to the valid pace range, then converted back to sec/km on save.
 */

#include "pace_window.h"

#include "settings.h"
#include "ui.h"

#include <pebble.h>

#define SEC_STEP 5

typedef enum { FIELD_MIN = 0, FIELD_SEC = 1 } PaceField;

static Window *s_window;
static Layer *s_layer;

static int32_t s_total;     // edited value, seconds in the display unit
static int32_t s_min_total; // clamp bounds (display seconds)
static int32_t s_max_total;
static PaceField s_field;

static int32_t round_to_step(int32_t value, int32_t step) {
  return ((value + step / 2) / step) * step;
}

static void clamp_total(void) {
  if (s_total < s_min_total) {
    s_total = s_min_total;
  }
  if (s_total > s_max_total) {
    s_total = s_max_total;
  }
}

static void adjust(int dir) {
  s_total += dir * (s_field == FIELD_MIN ? 60 : SEC_STEP);
  clamp_total();
  layer_mark_dirty(s_layer);
}

static void layer_update(Layer *layer, GContext *ctx) {
  char mm[12]; // any int, though the picker clamps to two digits
  char ss[4];
  snprintf(mm, sizeof(mm), "%d", (int)(s_total / 60));
  snprintf(ss, sizeof(ss), "%02d", (int)(s_total % 60));
  char unit[16];
  snprintf(unit, sizeof(unit), "min %s", settings_unit_suffix());

  UiPicker picker = {
      .title = "TARGET PACE",
      .left = mm,
      .separator = ":",
      .right = ss,
      .unit = unit,
      .hint = s_field == FIELD_MIN ? "SELECT: seconds" : "SELECT: save",
      .selected = s_field == FIELD_MIN ? 0 : 1,
  };
  ui_draw_picker(ctx, layer_get_bounds(layer), &picker);
}

static void up_click_handler(ClickRecognizerRef recognizer, void *context) {
  adjust(+1);
}

static void down_click_handler(ClickRecognizerRef recognizer, void *context) {
  adjust(-1);
}

static void select_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (s_field == FIELD_MIN) {
    s_field = FIELD_SEC;
    layer_mark_dirty(s_layer);
    return;
  }
  settings_set_target_pace(settings_pace_from_display(s_total));
  window_stack_pop(true);
}

// BACK steps back to the minutes dial before cancelling, like the alarm app.
static void back_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (s_field == FIELD_SEC) {
    s_field = FIELD_MIN;
    layer_mark_dirty(s_layer);
    return;
  }
  window_stack_pop(true);
}

static void click_config_provider(void *context) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 100, up_click_handler);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 100, down_click_handler);
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click_handler);
  window_single_click_subscribe(BUTTON_ID_BACK, back_click_handler);
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  window_set_background_color(window, GColorBlack);
  s_layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_layer, layer_update);
  layer_add_child(root, s_layer);
}

static void window_unload(Window *window) {
  layer_destroy(s_layer);
  s_layer = NULL;
  window_destroy(s_window);
  s_window = NULL;
}

void pace_window_push(void) {
  // Valid pace range in display seconds, snapped to the dial step.
  s_min_total = round_to_step(settings_display_pace(180) + SEC_STEP - 1, SEC_STEP);
  s_max_total = (settings_display_pace(900) / SEC_STEP) * SEC_STEP;

  int32_t current = settings_display_pace(settings_get()->target_pace_sec_per_km);
  s_total = round_to_step(current, SEC_STEP);
  clamp_total();
  s_field = FIELD_MIN;

  s_window = window_create();
  window_set_click_config_provider(s_window, click_config_provider);
  window_set_window_handlers(
      s_window, (WindowHandlers){.load = window_load, .unload = window_unload});
  window_stack_push(s_window, true);
}
