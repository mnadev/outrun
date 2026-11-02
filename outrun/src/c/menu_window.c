/**
 * menu_window.c - Home: the Outrun mark, then Quick Run / Plans / Settings.
 *
 * Drawn by hand rather than with a MenuLayer: three fixed rows fit every
 * screen without scrolling, and each row carries a live subtitle (your target
 * pace, how many plans, which stalker).
 */

#include "menu_window.h"
#include "plan.h"
#include "plans_window.h"
#include "run_window.h"
#include "settings.h"
#include "settings_window.h"
#include "stalker_themes.h"
#include "ui.h"

typedef enum {
  HOME_QUICK_RUN = 0,
  HOME_PLANS,
  HOME_SETTINGS,
  HOME_COUNT
} HomeItem;

static Window *s_window;
static Layer *s_canvas;
static int s_selected;

static void row_text(HomeItem item, const char **title, char *subtitle, size_t size) {
  switch (item) {
  case HOME_QUICK_RUN: {
    char pace[8];
    settings_format_pace(pace, sizeof(pace), settings_get()->target_pace_sec_per_km);
    *title = "Quick Run";
    snprintf(subtitle, size, "Target %s %s", pace, settings_unit_suffix());
    break;
  }
  case HOME_PLANS: {
    uint8_t count = plan_store_count();
    *title = "Plans";
    snprintf(subtitle, size, "%u workout%s", count, count == 1 ? "" : "s");
    break;
  }
  default:
    *title = "Settings";
    snprintf(subtitle, size, "%s", themes_get_current_config()->name);
    break;
  }
}

static void canvas_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  const bool round = UI_ROUND;
  const bool large = UI_LARGE;

  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, b, 0, GCornerNone);

  // The mark: the wordmark with glowing eyes lurking just behind it, then
  // who's hunting you.
  const char *mark_font = large ? FONT_KEY_BITHAM_30_BLACK : FONT_KEY_GOTHIC_28_BOLD;
  int16_t mark_y = round ? 14 : (large ? 10 : 4);
  int16_t mark_w = ui_text_width("OUTRUN", mark_font, b.size.w);
  ui_text(ctx, "OUTRUN", mark_font, GRect(0, mark_y, b.size.w, 36), GTextAlignmentCenter,
          ui_accent());
  ui_draw_eyes(ctx, GPoint((b.size.w - mark_w) / 2 - (large ? 14 : 11), mark_y + 19),
               large ? 3 : 2, large ? 10 : 8, ui_stalker());
  int16_t rows_y = mark_y + (large ? 46 : (round ? 34 : 36));
  if (!round) {
    char hunter[40];
    snprintf(hunter, sizeof(hunter), "%s is out there",
             themes_get_current_config()->stalker_name);
    ui_text(ctx, hunter, large ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14,
            GRect(0, rows_y - 2, b.size.w, 20), GTextAlignmentCenter, ui_dim());
    rows_y += large ? 24 : 18;
  }

  // On round watches the rows stop well short of the narrow bottom edge.
  int16_t row_h = round ? 36 : (b.size.h - rows_y - 2) / HOME_COUNT;
  int16_t inset = round ? 22 : 4;
  const char *title_font = large ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD;
  const char *sub_font = large ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14;
  int16_t title_h = large ? 28 : 22;
  GTextAlignment align = round ? GTextAlignmentCenter : GTextAlignmentLeft;

  for (int i = 0; i < HOME_COUNT; i++) {
    GRect row = GRect(inset, rows_y + i * row_h, b.size.w - 2 * inset, row_h - 2);
    bool selected = i == s_selected;
    GColor title_color = GColorWhite;
    GColor sub_color = ui_dim();
    if (selected) {
      GColor hi = ui_accent();
      graphics_context_set_fill_color(ctx, hi);
      graphics_fill_rect(ctx, row, 4, GCornersAll);
      title_color = ui_text_on(hi);
      sub_color = title_color;
    }
    const char *title;
    char subtitle[32];
    row_text((HomeItem)i, &title, subtitle, sizeof(subtitle));
    int16_t text_x = row.origin.x + (round ? 0 : 8);
    int16_t text_w = row.size.w - (round ? 0 : 12);
    int16_t sub_h = large ? 20 : 15;
    int16_t top = row.origin.y + (row.size.h - title_h - sub_h) / 2 - (large ? 4 : 3);
    ui_text(ctx, title, title_font, GRect(text_x, top, text_w, title_h), align, title_color);
    ui_text(ctx, subtitle, sub_font, GRect(text_x, top + title_h - 2, text_w, 20), align,
            sub_color);
  }
}

static void up_click(ClickRecognizerRef recognizer, void *context) {
  s_selected = (s_selected + HOME_COUNT - 1) % HOME_COUNT;
  layer_mark_dirty(s_canvas);
}

static void down_click(ClickRecognizerRef recognizer, void *context) {
  s_selected = (s_selected + 1) % HOME_COUNT;
  layer_mark_dirty(s_canvas);
}

static void select_click(ClickRecognizerRef recognizer, void *context) {
  switch (s_selected) {
  case HOME_QUICK_RUN:
    run_window_push_quick();
    break;
  case HOME_PLANS:
    plans_window_push();
    break;
  default:
    settings_window_push();
    break;
  }
}

static void click_config_provider(void *context) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 200, up_click);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 200, down_click);
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click);
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  window_set_background_color(window, GColorBlack);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, canvas_update);
  layer_add_child(root, s_canvas);
}

// Subtitles reflect settings changed in other windows.
static void window_appear(Window *window) { layer_mark_dirty(s_canvas); }

static void window_unload(Window *window) {
  layer_destroy(s_canvas);
  s_canvas = NULL;
  window_destroy(s_window);
  s_window = NULL;
}

void menu_window_push(void) {
  s_selected = HOME_QUICK_RUN;
  s_window = window_create();
  window_set_click_config_provider(s_window, click_config_provider);
  window_set_window_handlers(s_window, (WindowHandlers){
                                           .load = window_load,
                                           .appear = window_appear,
                                           .unload = window_unload,
                                       });
  window_stack_push(s_window, true);
}

void menu_window_refresh(void) {
  if (s_canvas) {
    layer_mark_dirty(s_canvas);
  }
}
