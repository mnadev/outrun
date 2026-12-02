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

// Aplite has 24KB for code, data and heap together, and scrolling a list
// already took it near the bottom of its heap. So the touches that are only
// there to delight (blinking eyes, row icons, the pace stepper, drawn list
// rows with switches) compile out there, the same way heart-rate UI does.
#if defined(PBL_PLATFORM_APLITE)
#define UI_FRILLS 0
#else
#define UI_FRILLS 1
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
/** A deeper shade of a color, for a fill with text on it (black-and-white
 *  watches keep the color as it is). */
GColor ui_shade(GColor color);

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

/**
 * The stalker's eyes, as in the logo: two angry slits, `rows` tall and `w`
 * wide, each row a pixel nearer the middle. `left_x` and `right_x` are where
 * the left and right eye start on the top row `y`.
 */
void ui_draw_slit_eyes(GContext *ctx, int16_t left_x, int16_t right_x, int16_t y,
                       int16_t w, int16_t rows, GColor color);

/** A dark round head with two glowing eyes (the stalker), centered on c. */
void ui_draw_stalker(GContext *ctx, GPoint c, int16_t radius, GColor body,
                     GColor eyes);

/** A small filled heart whose top-left is at origin, size px wide. */
void ui_draw_heart(GContext *ctx, GPoint origin, int16_t size, GColor color);

/** A filled chevron (triangle) pointing up or down, centered on c. */
void ui_draw_chevron(GContext *ctx, GPoint c, int16_t half_w, bool up,
                     GColor color);

#if UI_FRILLS
/** An on/off switch filling box, for a list row drawn in fg on bg. */
void ui_draw_switch(GContext *ctx, GRect box, bool on, GColor fg, GColor bg);
#endif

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
 *  round watches, for rows drawn with ui_menu_row (which size themselves
 *  unless the callbacks give a height). The caller still sets the click
 *  config onto its window. */
MenuLayer *ui_menu_create(Layer *root, Layer *title_bar, MenuLayerCallbacks callbacks);

/**
 * One list row: title over subtitle, the selected row an accent pill like the
 * home screen's (aplite: the system's row). `right_w` keeps room at the right
 * edge for a switch or swatch. Returns the row's text color; *bg (if given)
 * gets what's behind it.
 */
GColor ui_menu_row(GContext *ctx, const Layer *cell_layer, const char *title,
                   const char *subtitle, int16_t right_w, GColor *bg);

#if UI_FRILLS
/** Where a row's right-edge extra (switch, swatch) goes, w wide, h tall. */
GRect ui_menu_row_extra(const Layer *cell_layer, int16_t w, int16_t h);
#endif
