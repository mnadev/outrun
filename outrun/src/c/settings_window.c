/**
 * settings_window.c - Stalker, units, pace target, HR zone, alerts, accent.
 */

#include "settings_window.h"
#include "accent.h"
#include "hr_zone_window.h"
#include "pace_window.h"
#include "settings.h"
#include "stalker_themes.h"
#include "ui.h"

static Window *s_window;
static Layer *s_title_bar;
static MenuLayer *s_menu;

typedef enum {
  SETTING_THEME = 0,
  SETTING_UNITS,
  SETTING_TARGET_PACE,
  SETTING_HR_ZONE,
  SETTING_PACE_ALERTS,
  SETTING_HR_ALERTS,
  SETTING_ACCENT,
  SETTING_MAX_HR,
} SettingItem;

// Only rows that do something on this watch: heart-rate rows need Pebble
// Health, and an accent color needs a color screen.
static const uint8_t ROWS[] = {
    SETTING_THEME,       SETTING_UNITS, SETTING_TARGET_PACE,
#if defined(PBL_HEALTH)
    SETTING_HR_ZONE, SETTING_MAX_HR,
#endif
    SETTING_PACE_ALERTS,
#if defined(PBL_HEALTH)
    SETTING_HR_ALERTS,
#endif
#if defined(PBL_COLOR)
    SETTING_ACCENT,
#endif
};

static uint16_t menu_get_num_rows(MenuLayer *menu, uint16_t section_index, void *data) {
  return ARRAY_LENGTH(ROWS);
}

#if UI_FRILLS
#define SWITCH_W (UI_LARGE ? 32 : 24)
#define SWITCH_H (UI_LARGE ? 18 : 14)
#define MARK_R (UI_LARGE ? 10 : 8)

// Some rows show their value at the right edge, where a picture says it
// better than words: a switch for the alerts, the stalker itself, the
// accent's swatch. Width of that picture, 0 for none.
static int16_t extra_width(SettingItem item) {
  switch (item) {
  case SETTING_PACE_ALERTS:
  case SETTING_HR_ALERTS:
    return SWITCH_W;
  case SETTING_THEME:
  case SETTING_ACCENT:
    return 2 * MARK_R + 1;
  default:
    return 0;
  }
}

static void draw_extra(GContext *ctx, const Layer *cell_layer, SettingItem item, bool on,
                       GColor fg, GColor bg) {
  if (item == SETTING_PACE_ALERTS || item == SETTING_HR_ALERTS) {
    ui_draw_switch(ctx, ui_menu_row_extra(cell_layer, SWITCH_W, SWITCH_H), on, fg, bg);
    return;
  }
  GRect box = ui_menu_row_extra(cell_layer, 2 * MARK_R + 1, 2 * MARK_R + 1);
  GPoint c = GPoint(box.origin.x + MARK_R, box.origin.y + MARK_R);
  if (item == SETTING_THEME) {
    ui_draw_stalker(ctx, c, MARK_R, GColorBlack, ui_stalker());
  } else {
    // A swatch of the color itself, ringed so it shows on its own highlight.
    graphics_context_set_fill_color(ctx, accent_get_color());
    graphics_fill_circle(ctx, c, MARK_R - 2);
    graphics_context_set_stroke_color(ctx, fg);
    graphics_draw_circle(ctx, c, MARK_R - 1);
  }
}
#endif

static void menu_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index,
                          void *data) {
  const AppSettings *settings = settings_get();
  char subtitle[24];
  const char *title = "";
  bool on = false; // an alert's switch

  SettingItem item = (SettingItem)ROWS[cell_index->row];
  switch (item) {
  case SETTING_THEME:
    title = "Stalker";
    snprintf(subtitle, sizeof(subtitle), "%s", themes_get_current_config()->name);
    break;
  case SETTING_UNITS:
    title = "Units";
    snprintf(subtitle, sizeof(subtitle), "%s",
             settings->units == UNITS_KM ? "Kilometers" : "Miles");
    break;
  case SETTING_TARGET_PACE: {
    char pace[8];
    title = "Target Pace";
    settings_format_pace(pace, sizeof(pace), settings->target_pace_sec_per_km);
    snprintf(subtitle, sizeof(subtitle), "%s %s", pace, settings_unit_suffix());
    break;
  }
#if defined(PBL_HEALTH)
  case SETTING_HR_ZONE:
    title = "HR Zone";
    snprintf(subtitle, sizeof(subtitle), "%u-%u bpm", settings->hr_zone_lo,
             settings->hr_zone_hi);
    break;
  case SETTING_MAX_HR:
    title = "Max Heart Rate";
    snprintf(subtitle, sizeof(subtitle), "%u bpm · sets Z1-Z5", settings->max_hr);
    break;
#endif
  case SETTING_PACE_ALERTS:
    title = "Pace Alerts";
    on = settings->pace_alerts_enabled;
    snprintf(subtitle, sizeof(subtitle), "%s", on ? "When off pace" : "Off");
    break;
#if defined(PBL_HEALTH)
  case SETTING_HR_ALERTS:
    title = "HR Alerts";
    on = settings->hr_alerts_enabled;
    snprintf(subtitle, sizeof(subtitle), "%s", on ? "When out of zone" : "Off");
    break;
#endif
  case SETTING_ACCENT:
    title = "Accent";
    snprintf(subtitle, sizeof(subtitle), "%s",
             settings_accent_name((AccentColor)settings->accent));
    break;
  default:
    subtitle[0] = '\0';
    break;
  }

#if UI_FRILLS
  int16_t extra_w = extra_width(item);
  GColor bg;
  GColor fg = ui_menu_row(ctx, cell_layer, title, subtitle, extra_w ? extra_w + 6 : 0, &bg);
  // Round lists only have room for it on the focused row.
  if (extra_w && (!UI_ROUND || menu_cell_layer_is_highlighted(cell_layer))) {
    draw_extra(ctx, cell_layer, item, on, fg, bg);
  }
#else
  // Words only: the subtitle already says on or off.
  (void)on;
  ui_menu_row(ctx, cell_layer, title, subtitle, 0, NULL);
#endif
}

static void menu_select_click(MenuLayer *menu, MenuIndex *cell_index, void *data) {
  const AppSettings *settings = settings_get();

  switch ((SettingItem)ROWS[cell_index->row]) {
  case SETTING_THEME:
    themes_set_current((StalkerTheme)((themes_get_current() + 1) % THEME_COUNT));
    break;
  case SETTING_UNITS:
    settings_set_units(settings->units == UNITS_KM ? UNITS_MI : UNITS_KM);
    break;
  case SETTING_TARGET_PACE:
    pace_window_push();
    break;
#if defined(PBL_HEALTH)
  case SETTING_HR_ZONE:
    hr_zone_window_push();
    break;
  case SETTING_MAX_HR:
    hr_zone_window_push_max();
    break;
#endif
  case SETTING_PACE_ALERTS:
    settings_set_pace_alerts(!settings->pace_alerts_enabled);
    break;
#if defined(PBL_HEALTH)
  case SETTING_HR_ALERTS:
    settings_set_hr_alerts(!settings->hr_alerts_enabled);
    break;
#endif
  case SETTING_ACCENT:
    settings_set_accent((AccentColor)((settings->accent + 1) % ACCENT_COUNT));
    break;
  default:
    break;
  }

  // Redrawn rows also pick up a new accent (the theme's, or the one just
  // chosen) on their highlight: a live preview.
  menu_layer_reload_data(s_menu);
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  window_set_background_color(window, GColorBlack);
  s_title_bar = ui_title_bar_create(root, "SETTINGS");
  s_menu = ui_menu_create(root, s_title_bar,
                          (MenuLayerCallbacks){
                              .get_num_rows = menu_get_num_rows,
                              .draw_row = menu_draw_row,
                              .select_click = menu_select_click,
                          });
  menu_layer_set_click_config_onto_window(s_menu, window);
}

// Values edited in the pickers show up when we come back.
static void window_appear(Window *window) { menu_layer_reload_data(s_menu); }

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

void settings_window_push(void) {
  s_window = window_create();
  window_set_window_handlers(s_window, (WindowHandlers){
                                           .load = window_load,
                                           .appear = window_appear,
                                           .unload = window_unload,
                                       });
  window_stack_push(s_window, true);
}
