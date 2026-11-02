/**
 * plans_window.c - Pick a structured workout; each row says what it involves.
 */

#include "plans_window.h"
#include "plan.h"
#include "run_window.h"
#include "settings.h"
#include "ui.h"

static Window *s_window;
static Layer *s_title_bar;
static MenuLayer *s_menu;

static uint16_t menu_get_num_rows(MenuLayer *menu, uint16_t section_index, void *data) {
  uint8_t count = plan_store_count();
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
  const RunPlan *plan = plan_store_get(cell_index->row);
  if (!plan) {
    menu_cell_basic_draw(ctx, cell_layer, "No plans yet", "Open the phone app", NULL);
    return;
  }
  char subtitle[32];
  describe(plan, subtitle, sizeof(subtitle));
  menu_cell_basic_draw(ctx, cell_layer, plan->name, subtitle, NULL);
}

static void menu_select_click(MenuLayer *menu, MenuIndex *cell_index, void *data) {
  if (plan_store_get(cell_index->row)) {
    run_window_push_planned((uint8_t)cell_index->row);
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
