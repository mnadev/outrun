/**
 * ui.c - Shared palette, text and glyph helpers for every Outrun screen.
 */

#include "ui.h"

#include "accent.h"
#include "stalker_themes.h"

#include <string.h>

GColor ui_accent(void) { return accent_get_color(); }

GColor ui_dim(void) { return PBL_IF_COLOR_ELSE(GColorLightGray, GColorWhite); }

GColor ui_faint(void) { return PBL_IF_COLOR_ELSE(GColorDarkGray, GColorWhite); }

GColor ui_stalker(void) {
#if defined(PBL_COLOR)
  return themes_get_eye_color(themes_get_current());
#else
  return GColorWhite;
#endif
}

GColor ui_pace_color(PaceState state) {
#if defined(PBL_COLOR)
  switch (state) {
  case PACE_AHEAD:
    return GColorGreen;
  case PACE_BEHIND:
    return GColorYellow;
  case PACE_DANGER:
    return GColorRed;
  default:
    return GColorWhite;
  }
#else
  (void)state;
  return GColorWhite;
#endif
}

GColor ui_text_on(GColor background) {
#if defined(PBL_COLOR)
  // Perceived brightness from the 2-bit channels (0..30).
  int lum = background.r * 3 + background.g * 6 + background.b;
  return lum >= 12 ? GColorBlack : GColorWhite;
#else
  return gcolor_equal(background, GColorWhite) ? GColorBlack : GColorWhite;
#endif
}

void ui_text(GContext *ctx, const char *text, const char *font_key, GRect box,
             GTextAlignment align, GColor color) {
  if (!text || !text[0]) {
    return;
  }
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, fonts_get_system_font(font_key), box,
                     GTextOverflowModeTrailingEllipsis, align, NULL);
}

int16_t ui_text_width(const char *text, const char *font_key, int16_t max_w) {
  if (!text || !text[0]) {
    return 0;
  }
  GSize size = graphics_text_layout_get_content_size(
      text, fonts_get_system_font(font_key), GRect(0, 0, max_w, 64),
      GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft);
  return size.w;
}

void ui_band(GContext *ctx, GRect box, GColor background, const char *text,
             const char *font_key, int16_t font_px) {
  graphics_context_set_fill_color(ctx, background);
  graphics_fill_rect(ctx, box, 0, GCornerNone);
  // System fonts carry roughly a quarter of their size as top padding.
  int16_t y = box.origin.y + (box.size.h - font_px) / 2 - font_px / 4;
  ui_text(ctx, text, font_key, GRect(box.origin.x + 2, y, box.size.w - 4, font_px + 8),
          GTextAlignmentCenter, ui_text_on(background));
}

void ui_draw_stalker(GContext *ctx, GPoint c, int16_t radius, GColor body,
                     GColor eyes) {
  graphics_context_set_fill_color(ctx, body);
  graphics_fill_circle(ctx, c, radius);
  // A faint outline so the silhouette shows against the dark.
  graphics_context_set_stroke_color(ctx, ui_faint());
  graphics_draw_circle(ctx, c, radius);

  // Two slit eyes, mirrored about the center, a touch above it.
  int16_t ew = radius / 2 - 1 > 2 ? radius / 2 - 1 : 2;
  int16_t eh = radius / 3 > 2 ? radius / 3 : 2;
  int16_t gap = radius / 6 > 1 ? radius / 6 : 1;
  int16_t ey = c.y - eh / 2 - radius / 6;
  graphics_context_set_fill_color(ctx, eyes);
  graphics_fill_rect(ctx, GRect(c.x - gap - ew, ey, ew, eh), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(c.x + gap + 1, ey, ew, eh), 0, GCornerNone);
}

void ui_draw_eyes(GContext *ctx, GPoint c, int16_t eye_r, int16_t spacing,
                  GColor color) {
  graphics_context_set_fill_color(ctx, color);
  graphics_fill_circle(ctx, GPoint(c.x - spacing / 2, c.y), eye_r);
  graphics_fill_circle(ctx, GPoint(c.x + spacing / 2, c.y), eye_r);
}

void ui_draw_heart(GContext *ctx, GPoint origin, int16_t size, GColor color) {
  int16_t r = size / 4 > 1 ? size / 4 : 1;
  graphics_context_set_fill_color(ctx, color);
  graphics_context_set_stroke_color(ctx, color);
  graphics_fill_circle(ctx, GPoint(origin.x + r, origin.y + r), r);
  graphics_fill_circle(ctx, GPoint(origin.x + size - 1 - r, origin.y + r), r);
  // The point: rows narrowing from the full width down to one pixel.
  int16_t top = origin.y + r;
  int16_t rows = size - r;
  for (int16_t i = 0; i < rows; i++) {
    int16_t inset = (int16_t)((i * (size / 2)) / rows);
    graphics_draw_line(ctx, GPoint(origin.x + inset, top + i),
                       GPoint(origin.x + size - 1 - inset, top + i));
  }
}

void ui_draw_chevron(GContext *ctx, GPoint c, int16_t half_w, bool up,
                     GColor color) {
  graphics_context_set_stroke_color(ctx, color);
  int16_t h = half_w;
  for (int16_t i = 0; i <= h; i++) {
    // Row i is i pixels from the tip.
    int16_t y = up ? (c.y - h / 2 + i) : (c.y + h / 2 - i);
    graphics_draw_line(ctx, GPoint(c.x - i, y), GPoint(c.x + i, y));
  }
}

void ui_format_elapsed(char *buffer, size_t size, uint32_t seconds) {
  uint32_t hours = seconds / 3600;
  uint32_t mins = (seconds % 3600) / 60;
  uint32_t secs = seconds % 60;
  if (hours > 0) {
    snprintf(buffer, size, "%lu:%02lu:%02lu", (unsigned long)hours,
             (unsigned long)mins, (unsigned long)secs);
  } else {
    snprintf(buffer, size, "%lu:%02lu", (unsigned long)mins, (unsigned long)secs);
  }
}

void ui_draw_picker(GContext *ctx, GRect b, const UiPicker *p) {
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, b, 0, GCornerNone);

  const bool large = UI_LARGE;
  // Three-digit dials (heart rate) need a narrower face to fit side by side
  // on a 144px screen; their separator is drawn as a dash.
  bool wide = strlen(p->left) > 2 || strlen(p->right) > 2;
  const char *font = wide ? FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM : FONT_KEY_LECO_42_NUMBERS;
  int16_t glyph_h = wide ? 26 : 42;
  int16_t box_h = wide ? 38 : 50;

  int16_t field_w = ui_text_width(p->left, font, b.size.w);
  int16_t right_w = ui_text_width(p->right, font, b.size.w);
  if (right_w > field_w) {
    field_w = right_w;
  }
  field_w += wide ? 10 : 12;
  int16_t sep_w = wide ? 16 : ui_text_width(p->separator, font, b.size.w) + 6;
  int16_t x0 = (b.size.w - (2 * field_w + sep_w)) / 2;
  int16_t row_y = b.size.h / 2 - box_h / 2 - (large ? 8 : 4);

  GRect fields[2] = {GRect(x0, row_y, field_w, box_h),
                     GRect(x0 + field_w + sep_w, row_y, field_w, box_h)};
  const char *texts[2] = {p->left, p->right};
  GColor hi = ui_accent();

  ui_text(ctx, p->title, large ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD,
          GRect(0, row_y - (large ? 50 : 42), b.size.w, 28), GTextAlignmentCenter,
          GColorWhite);

  // Text sits glyph_h tall; system fonts pad roughly a fifth above the digits.
  int16_t text_dy = (box_h - glyph_h) / 2 - glyph_h / 5;
  for (int i = 0; i < 2; i++) {
    GColor color = GColorWhite;
    if (i == p->selected) {
      graphics_context_set_fill_color(ctx, hi);
      graphics_fill_rect(ctx, fields[i], 6, GCornersAll);
      color = ui_text_on(hi);
    } else {
      graphics_context_set_stroke_color(ctx, ui_faint());
      graphics_draw_round_rect(ctx, fields[i], 6);
    }
    ui_text(ctx, texts[i], font,
            GRect(fields[i].origin.x, row_y + text_dy, field_w, glyph_h + 8),
            GTextAlignmentCenter, color);
  }
  if (wide) {
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_rect(ctx, GRect(x0 + field_w + 4, row_y + box_h / 2 - 1, sep_w - 8, 3), 0,
                       GCornerNone);
  } else {
    ui_text(ctx, p->separator, font, GRect(x0 + field_w, row_y + text_dy, sep_w, glyph_h + 8),
            GTextAlignmentCenter, GColorWhite);
  }

  GRect sel = fields[p->selected ? 1 : 0];
  int16_t cx = sel.origin.x + sel.size.w / 2;
  ui_draw_chevron(ctx, GPoint(cx, row_y - 9), 7, true, hi);
  ui_draw_chevron(ctx, GPoint(cx, row_y + box_h + 9), 7, false, hi);

  const char *small = large ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14;
  int16_t line = large ? 22 : 17;
  ui_text(ctx, p->unit, small, GRect(0, row_y + box_h + 18, b.size.w, line + 2),
          GTextAlignmentCenter, ui_dim());
  ui_text(ctx, p->hint, small, GRect(0, row_y + box_h + 18 + line, b.size.w, line + 2),
          GTextAlignmentCenter, ui_dim());
}

#if !defined(PBL_ROUND)
static void title_bar_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  const char *title = *(const char **)layer_get_data(layer);
  bool large = b.size.h > 24;
  ui_text(ctx, title, large ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD,
          GRect(0, large ? 2 : 1, b.size.w, b.size.h), GTextAlignmentCenter,
          ui_accent());
  graphics_context_set_stroke_color(ctx, ui_faint());
  graphics_draw_line(ctx, GPoint(0, b.size.h - 1), GPoint(b.size.w, b.size.h - 1));
}
#endif

Layer *ui_title_bar_create(Layer *root, const char *title) {
#if defined(PBL_ROUND)
  (void)root;
  (void)title;
  return NULL;
#else
  GRect b = layer_get_bounds(root);
  int16_t h = UI_LARGE ? 28 : 20;
  Layer *bar = layer_create_with_data(GRect(0, 0, b.size.w, h), sizeof(const char *));
  *(const char **)layer_get_data(bar) = title;
  layer_set_update_proc(bar, title_bar_update);
  layer_add_child(root, bar);
  return bar;
#endif
}

void ui_menu_style(MenuLayer *menu) {
  if (!menu) {
    return;
  }
  GColor hi = ui_accent();
  menu_layer_set_normal_colors(menu, GColorBlack, GColorWhite);
  menu_layer_set_highlight_colors(menu, hi, ui_text_on(hi));
}

MenuLayer *ui_menu_create(Layer *root, Layer *title_bar, MenuLayerCallbacks callbacks) {
  GRect b = layer_get_bounds(root);
  if (title_bar) {
    int16_t h = layer_get_frame(title_bar).size.h;
    b = GRect(0, h, b.size.w, b.size.h - h);
  }
  MenuLayer *menu = menu_layer_create(b);
  menu_layer_set_callbacks(menu, NULL, callbacks);
#if defined(PBL_ROUND)
  menu_layer_set_center_focused(menu, true);
#endif
  ui_menu_style(menu);
  layer_add_child(root, menu_layer_get_layer(menu));
  return menu;
}
