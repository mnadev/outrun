/**
 * ui.h - Shared look for every Outrun screen.
 *
 * One palette, one set of fonts, and the few drawing primitives the screens
 * share (bands, chevrons, the stalker's eyes, the heart glyph), so the run
 * screen, menus and pickers read as one app on every watch shape.
 */

#pragma once

#include <pebble.h>

#include "pace_engine.h"

// Screen classes. Layouts branch on these rather than on platform names.
typedef enum {
  UI_SHAPE_RECT = 0, // 144x168 (aplite, basalt, diorite, flint)
  UI_SHAPE_ROUND,    // 180x180 (chalk)
  UI_SHAPE_LARGE     // 200x228 (emery)
} UiShape;

// Each watch model is its own build, so the shape is a compile-time constant
// and every other layout compiles away (aplite has little room to spare).
#if defined(PBL_ROUND)
#define UI_SHAPE UI_SHAPE_ROUND
#elif PBL_DISPLAY_WIDTH >= 200
#define UI_SHAPE UI_SHAPE_LARGE
#else
#define UI_SHAPE UI_SHAPE_RECT
#endif
#define UI_ROUND (UI_SHAPE == UI_SHAPE_ROUND)
#define UI_LARGE (UI_SHAPE == UI_SHAPE_LARGE)

// Heart rate needs Pebble Health. Without it (aplite) every heart-rate readout
// and setting compiles away instead of showing something that can't work.
#if defined(PBL_HEALTH)
#define UI_HAS_HR 1
#else
#define UI_HAS_HR 0
#endif

// --- Palette -------------------------------------------------------------
// Everything sits on black. On black-and-white watches every "color" is white
// and emphasis comes from inverting (white band, black text) instead of hue.

/** Highlight color: the user's accent (theme primary by default). */
GColor ui_accent(void);
/** Secondary text (labels, units, hints). */
GColor ui_dim(void);
/** Outlines and inactive marks. */
GColor ui_faint(void);
/** The stalker's color (theme danger hue; white on B&W). */
GColor ui_stalker(void);
/** Traffic-light color for a pace state (white when on target). */
GColor ui_pace_color(PaceState state);
/** Black or white, whichever reads on the given background. */
GColor ui_text_on(GColor background);

// --- Text ----------------------------------------------------------------

void ui_text(GContext *ctx, const char *text, const char *font_key, GRect box,
             GTextAlignment align, GColor color);

/** Width the text would take in a single line of the given font. */
int16_t ui_text_width(const char *text, const char *font_key, int16_t max_w);

/**
 * A full-width colored band with centered text, vertically centered for the
 * font. Used for the run status line, verdicts and the selected menu row.
 */
void ui_band(GContext *ctx, GRect box, GColor background, const char *text,
             const char *font_key, int16_t font_px);

// --- Glyphs --------------------------------------------------------------

/** A dark silhouette with two glowing eyes (the stalker), centered on c. */
void ui_draw_stalker(GContext *ctx, GPoint c, int16_t radius, GColor body,
                     GColor eyes);

/** Two glowing eyes only, centered on c (the wordmark/home mark). */
void ui_draw_eyes(GContext *ctx, GPoint c, int16_t eye_r, int16_t spacing,
                  GColor color);

/** A small filled heart whose top-left is at origin, size px wide. */
void ui_draw_heart(GContext *ctx, GPoint origin, int16_t size, GColor color);

/** A filled chevron (triangle) pointing up or down, centered on c. */
void ui_draw_chevron(GContext *ctx, GPoint c, int16_t half_w, bool up,
                     GColor color);

// --- Formatting ----------------------------------------------------------

/** Elapsed time as M:SS, or H:MM:SS past an hour. */
void ui_format_elapsed(char *buffer, size_t size, uint32_t seconds);

// --- Pickers ---------------------------------------------------------------

/** A two-dial picker screen (pace MM:SS, heart-rate zone LO-HI). */
typedef struct {
  const char *title;     // "TARGET PACE"
  const char *left;      // left dial text
  const char *separator; // ":" or "-"
  const char *right;     // right dial text
  const char *unit;      // "min / km"
  const char *hint;      // "SELECT: next"
  int selected;          // 0 = left dial, 1 = right dial
} UiPicker;

void ui_draw_picker(GContext *ctx, GRect bounds, const UiPicker *picker);

// --- Menus -----------------------------------------------------------------

/**
 * A small title bar across the top of a list screen. Returns NULL on round
 * watches, where the list uses the whole circle instead.
 */
Layer *ui_title_bar_create(Layer *root, const char *title);

/** A dark MenuLayer under the title bar (or full screen), center-focused on
 *  round watches. The caller still sets the click config onto its window. */
MenuLayer *ui_menu_create(Layer *root, Layer *title_bar, MenuLayerCallbacks callbacks);

/** Re-apply the dark palette and accent highlight (after an accent change). */
void ui_menu_style(MenuLayer *menu);
