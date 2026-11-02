/**
 * hr_zone_window.c - Heart-rate zone picker: two dials, low - high bpm.
 *
 * Same interaction as the pace picker: UP/DOWN change the highlighted dial
 * (hold to repeat), SELECT moves low -> high -> save, BACK steps back then
 * cancels. The band always keeps at least HR_ZONE_MIN_WIDTH between its ends.
 */

#include "hr_zone_window.h"

#include "settings.h"
#include "ui.h"

#include <pebble.h>

#define HR_ZONE_MIN_WIDTH 5

static Window *s_window;
static Layer *s_layer;
static int s_lo;
static int s_hi;
static int s_field; // 0 = low, 1 = high

static void adjust(int dir) {
  if (s_field == 0) {
    s_lo += dir;
    if (s_lo < HR_ZONE_MIN) {
      s_lo = HR_ZONE_MIN;
    }
    if (s_lo > s_hi - HR_ZONE_MIN_WIDTH) {
      s_lo = s_hi - HR_ZONE_MIN_WIDTH;
    }
  } else {
    s_hi += dir;
    if (s_hi > HR_ZONE_MAX) {
      s_hi = HR_ZONE_MAX;
    }
    if (s_hi < s_lo + HR_ZONE_MIN_WIDTH) {
      s_hi = s_lo + HR_ZONE_MIN_WIDTH;
    }
  }
  layer_mark_dirty(s_layer);
}

static void layer_update(Layer *layer, GContext *ctx) {
  char lo[4];
  char hi[4];
  snprintf(lo, sizeof(lo), "%d", s_lo);
  snprintf(hi, sizeof(hi), "%d", s_hi);
  UiPicker picker = {
      .title = "HR ZONE",
      .left = lo,
      .separator = "-",
      .right = hi,
      .unit = "beats per minute",
      .hint = s_field == 0 ? "SELECT: high end" : "SELECT: save",
      .selected = s_field,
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
  if (s_field == 0) {
    s_field = 1;
    layer_mark_dirty(s_layer);
    return;
  }
  settings_set_hr_zone((uint8_t)s_lo, (uint8_t)s_hi);
  window_stack_pop(true);
}

static void back_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (s_field == 1) {
    s_field = 0;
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

void hr_zone_window_push(void) {
  const AppSettings *settings = settings_get();
  s_lo = settings->hr_zone_lo;
  s_hi = settings->hr_zone_hi;
  s_field = 0;

  s_window = window_create();
  window_set_click_config_provider(s_window, click_config_provider);
  window_set_window_handlers(
      s_window, (WindowHandlers){.load = window_load, .unload = window_unload});
  window_stack_push(s_window, true);
}
