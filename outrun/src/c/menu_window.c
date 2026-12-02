/**
 * menu_window.c - Home: the Outrun wordmark, then Quick Run / Plans / Settings.
 *
 * Drawn by hand rather than with a MenuLayer: three fixed rows fit every
 * screen without scrolling, and each row carries a live subtitle (your target
 * pace, how many plans, which stalker). The stalker's eyes in the wordmark's
 * O open as the screen appears and blink now and then.
 */

#include "menu_window.h"
#include "plan.h"
#include "plans_window.h"
#include "run_window.h"
#include "settings.h"
#include "settings_window.h"
#include "stalker_themes.h"
#include "ui.h"

// The eyes open a moment after the screen appears, then blink every few
// seconds (twice in a row now and then).
#define EYES_OPEN_DELAY_MS 450
#define BLINK_SHUT_MS 140
#define BLINK_EVERY_MS 3600
#define DOUBLE_BLINK_GAP_MS 260

typedef enum {
  HOME_QUICK_RUN = 0,
  HOME_PLANS,
  HOME_SETTINGS,
  HOME_COUNT
} HomeItem;

static Window *s_window;
static Layer *s_canvas;
static GBitmap *s_wordmark; // loaded only while home is on screen
static AppTimer *s_blink_timer;
static bool s_eyes_open;
static uint8_t s_blinks;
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

// Row icons, drawn into an s x s box (s even): play, a list, sliders.
static void draw_icon(GContext *ctx, HomeItem item, GPoint o, int16_t s, GColor color) {
  graphics_context_set_fill_color(ctx, color);
  graphics_context_set_stroke_color(ctx, color);
  int16_t t = s >= 18 ? 3 : 2; // stroke
  switch (item) {
  case HOME_QUICK_RUN: {
    // A play triangle, an odd number of rows tall so the tip is one row.
    int16_t h = s - 1;
    for (int16_t i = 0; i < h; i++) {
      int16_t d = i <= h / 2 ? i : h - 1 - i;
      graphics_draw_line(ctx, GPoint(o.x + 2, o.y + 1 + i),
                         GPoint(o.x + 2 + (d * 9) / 5, o.y + 1 + i));
    }
    break;
  }
  case HOME_PLANS:
    // Three bulleted lines.
    for (int16_t k = 0; k < 3; k++) {
      int16_t y = o.y + 1 + k * ((s - 2 - t) / 2);
      graphics_fill_rect(ctx, GRect(o.x, y, t, t), 0, GCornerNone);
      graphics_fill_rect(ctx, GRect(o.x + t + 2, y, s - t - 2, t), 0, GCornerNone);
    }
    break;
  default: {
    // Three sliders, each knob at a different setting (in 14ths of the box).
    static const uint8_t KNOB_AT[3] = {3, 9, 5};
    int16_t kh = t - 1; // knob half-size
    for (int16_t k = 0; k < 3; k++) {
      int16_t y = o.y + kh + 1 + k * ((s - 2 * kh - 2) / 2);
      graphics_fill_rect(ctx, GRect(o.x, y, s, 1), 0, GCornerNone);
      int16_t kx = o.x + (KNOB_AT[k] * s) / 14;
      graphics_fill_rect(ctx, GRect(kx - kh, y - kh, 2 * kh + 1, 2 * kh + 1), 0, GCornerNone);
    }
    break;
  }
  }
}

static void draw_wordmark(GContext *ctx, GRect b, int16_t y) {
  if (!s_wordmark) {
    return;
  }
  GRect frame = gbitmap_get_bounds(s_wordmark);
  GPoint o = GPoint((b.size.w - frame.size.w) / 2, y);
  frame.origin = o;
  graphics_context_set_compositing_mode(ctx, GCompOpAssign);
  graphics_draw_bitmap_in_rect(ctx, s_wordmark, frame);
  if (s_eyes_open) {
    // Where brand/build_brand.py puts the eyes in each wordmark's O.
    const bool large = UI_LARGE;
    ui_draw_slit_eyes(ctx, o.x + (large ? 12 : 9), o.x + (large ? 23 : 17),
                      o.y + (large ? 12 : 9), large ? 5 : 4, large ? 3 : 2, ui_stalker());
  }
}

// "THE KILLER is out there", the name in the stalker's color.
static void draw_tagline(GContext *ctx, GRect b, int16_t y, const char *font, int16_t h) {
  const char *name = themes_get_current_config()->stalker_name;
#if !defined(PBL_COLOR)
  // One color on black-and-white screens: one string.
  char line[40];
  snprintf(line, sizeof(line), "%s is out there", name);
  ui_text(ctx, line, font, GRect(0, y, b.size.w, h), GTextAlignmentCenter, GColorWhite);
#else
  const char *rest = "is out there";
  int16_t name_w = ui_text_width(name, font, b.size.w);
  int16_t rest_w = ui_text_width(rest, font, b.size.w);
  int16_t gap = 4;
  if (name_w + gap + rest_w > b.size.w - 4) {
    ui_text(ctx, name, font, GRect(0, y, b.size.w, h), GTextAlignmentCenter, ui_stalker());
    return;
  }
  int16_t x = (b.size.w - name_w - gap - rest_w) / 2;
  ui_text(ctx, name, font, GRect(x, y, name_w + 2, h), GTextAlignmentLeft, ui_stalker());
  ui_text(ctx, rest, font, GRect(x + name_w + gap, y, rest_w + 2, h), GTextAlignmentLeft,
          ui_dim());
#endif
}

static void canvas_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  const bool round = UI_ROUND;
  const bool large = UI_LARGE;

  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, b, 0, GCornerNone);

  // The mark, then who's hunting you (no room for that inside the circle).
  draw_wordmark(ctx, b, round ? 27 : (large ? 16 : 10));
  int16_t rows_y = round ? 58 : (large ? 78 : 56);
  if (!round) {
    draw_tagline(ctx, b, large ? 50 : 36, large ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14,
                 large ? 22 : 17);
  }

  // On round watches the rows stop well short of the narrow bottom edge.
  int16_t row_h = round ? 35 : (b.size.h - rows_y - 2) / HOME_COUNT;
  int16_t inset = round ? 22 : 4;
  const char *title_font = large ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD;
  const char *sub_font = large ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14;
  int16_t title_h = large ? 28 : 22;
  int16_t sub_h = large ? 20 : 15;
  int16_t icon = large ? 18 : 14;
  GTextAlignment align = round ? GTextAlignmentCenter : GTextAlignmentLeft;

  for (int i = 0; i < HOME_COUNT; i++) {
    GRect row = GRect(inset, rows_y + i * row_h, b.size.w - 2 * inset, row_h - 2);
    bool selected = i == s_selected;
    GColor title_color = GColorWhite;
    GColor sub_color = ui_dim();
    GColor icon_color = ui_dim();
    if (selected) {
      GColor hi = ui_accent();
      graphics_context_set_fill_color(ctx, hi);
      graphics_fill_rect(ctx, row, large ? 8 : 6, GCornersAll);
      title_color = ui_text_on(hi);
      sub_color = title_color;
      icon_color = title_color;
    }
    const char *title;
    char subtitle[32];
    row_text((HomeItem)i, &title, subtitle, sizeof(subtitle));
    int16_t text_x = row.origin.x + (round ? 0 : 8);
    if (UI_FRILLS && !round) {
      draw_icon(ctx, (HomeItem)i,
                GPoint(text_x, row.origin.y + (row.size.h - icon) / 2), icon, icon_color);
      text_x += icon + (large ? 12 : 9);
    }
    int16_t text_w = row.origin.x + row.size.w - text_x - (round ? 0 : 4);
    int16_t top = row.origin.y + (row.size.h - title_h - sub_h) / 2 - (large ? 4 : 3);
    ui_text(ctx, title, title_font, GRect(text_x, top, text_w, title_h), align, title_color);
    ui_text(ctx, subtitle, sub_font, GRect(text_x, top + title_h - 2, text_w, sub_h + 5),
            align, sub_color);
  }
}

static void blink_timer_callback(void *data) {
  (void)data;
  s_blink_timer = NULL;
  s_eyes_open = !s_eyes_open;
  uint32_t next = BLINK_SHUT_MS;
  if (s_eyes_open) {
    s_blinks++;
    next = (s_blinks % 4 == 0) ? DOUBLE_BLINK_GAP_MS : BLINK_EVERY_MS + (s_blinks % 3) * 700;
  }
  s_blink_timer = app_timer_register(next, blink_timer_callback, NULL);
  layer_mark_dirty(s_canvas);
}

static void stop_blinking(void) {
  if (s_blink_timer) {
    app_timer_cancel(s_blink_timer);
    s_blink_timer = NULL;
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

// Subtitles reflect settings changed in other windows. Each time home comes
// back, the eyes in the O open again.
static void window_appear(Window *window) {
  if (!s_wordmark) {
    s_wordmark = gbitmap_create_with_resource(RESOURCE_ID_WORDMARK);
  }
  stop_blinking();
  s_eyes_open = !UI_FRILLS;
  if (UI_FRILLS) {
    s_blink_timer = app_timer_register(EYES_OPEN_DELAY_MS, blink_timer_callback, NULL);
  }
  layer_mark_dirty(s_canvas);
}

// A run or a list on top doesn't need the wordmark in memory (aplite has
// little to spare).
static void window_disappear(Window *window) {
  stop_blinking();
  if (s_wordmark) {
    gbitmap_destroy(s_wordmark);
    s_wordmark = NULL;
  }
}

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
                                           .disappear = window_disappear,
                                           .unload = window_unload,
                                       });
  window_stack_push(s_window, true);
}

void menu_window_refresh(void) {
  if (s_canvas) {
    layer_mark_dirty(s_canvas);
  }
}
