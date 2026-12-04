/**
 * plans_window.c - Pick a structured workout; each row says what it involves.
 */

#include "plans_window.h"
#include "comm.h"
#include "plan.h"
#include "run_window.h"
#include "settings.h"
#include "ui.h"

static Window *s_window;
static Layer *s_title_bar;
static MenuLayer *s_menu;

#if !defined(PBL_PLATFORM_APLITE)
// Ask the phone to send its plans again when some never arrived, at most this
// often; the menu reloads as they come in.
#define PLANS_REQUEST_SEC 30
static time_t s_last_request;

static void request_missing_plans(void) {
  time_t now = time(NULL);
  if (plan_store_incomplete() && connection_service_peek_pebble_app_connection() &&
      now - s_last_request >= PLANS_REQUEST_SEC) {
    s_last_request = now;
    comm_send_command(CMD_REQUEST_PLANS);
  }
}
#endif

static uint16_t menu_get_num_rows(MenuLayer *menu, uint16_t section_index, void *data) {
  uint8_t count = plan_store_listed_count();
  return count > 0 ? count : 1;
}

// "3 steps · 25 min", "6 steps · 4.0 km", or "4.0 km + 10 min" when mixed.
static void describe(const RunPlan *plan, char *buffer, size_t size) {
  uint32_t seconds = plan_total_duration_sec(plan);
  uint32_t meters = plan_total_distance_m(plan);
  char dist[16] = "";
  if (meters > 0) {
    settings_format_distance(dist, sizeof(dist), meters);
  }
  uint32_t minutes = (seconds + 59) / 60;
  if (seconds > 0 && meters > 0) {
    snprintf(buffer, size, "%s + %lu min", dist, (unsigned long)minutes);
    return;
  }
  const char *steps = plan->segment_count == 1 ? "step" : "steps";
  if (meters > 0) {
    snprintf(buffer, size, "%u %s · %s", plan->segment_count, steps, dist);
  } else {
    snprintf(buffer, size, "%u %s · %lu min", plan->segment_count, steps,
             (unsigned long)minutes);
  }
}

static void menu_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index,
                          void *data) {
  const RunPlan *plan = plan_store_get(plan_store_listed(cell_index->row));
  if (!plan) {
    ui_menu_row(ctx, cell_layer, "No plans yet", "Open the phone app", 0, NULL);
    return;
  }
  char subtitle[32];
  describe(plan, subtitle, sizeof(subtitle));
  ui_menu_row(ctx, cell_layer, plan->name, subtitle, 0, NULL);
}

static void menu_select_click(MenuLayer *menu, MenuIndex *cell_index, void *data) {
  uint8_t index = plan_store_listed(cell_index->row);
  if (plan_store_get(index)) {
    run_window_push_planned(index);
  }
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  window_set_background_color(window, GColorBlack);
  s_title_bar = ui_title_bar_create(root, "PLANS");
  s_menu = ui_menu_create(root, s_title_bar,
                          (MenuLayerCallbacks){
                              .get_num_rows = menu_get_num_rows,
                              .draw_row = menu_draw_row,
                              .select_click = menu_select_click,
                          });
  menu_layer_set_click_config_onto_window(s_menu, window);
#if !defined(PBL_PLATFORM_APLITE)
  request_missing_plans();
#endif
}

static void window_unload(Window *window) {
  menu_layer_destroy(s_menu);
  s_menu = NULL;
  if (s_title_bar) {
    layer_destroy(s_title_bar);
    s_title_bar = NULL;
  }
  window_destroy(s_window);
  s_window = NULL;
}

void plans_window_push(void) {
  s_window = window_create();
  window_set_window_handlers(s_window,
                             (WindowHandlers){.load = window_load, .unload = window_unload});
  window_stack_push(s_window, true);
}

void plans_window_reload(void) {
  if (s_menu) {
    menu_layer_reload_data(s_menu);
  }
}
