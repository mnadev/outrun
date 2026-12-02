/**
 * stalker_themes.c - Custom stalker themes implementation
 */

#include "stalker_themes.h"
#include "features.h"
#include "watch_interface.h"

// Persistent storage key (settings uses key 1).
#define THEME_PERSIST_KEY 2

// Current theme
static StalkerTheme s_current_theme = THEME_CLASSIC;

// Theme configurations (without colors - those are handled by functions)
static const ThemeConfig THEMES[THEME_COUNT] = {
    // THEME_CLASSIC - Slasher movie
    {.id = THEME_CLASSIC,
     .name = "Classic Slasher",
     .stalker_name = "THE KILLER",
     .escape_message = "ESCAPED!",
     .caught_message = "CAUGHT!",
     .behind_message = "IT'S GAINING!",
     .ahead_message = "OUTRUNNING!"},
    // THEME_PARANORMAL - Ghost/supernatural
    {.id = THEME_PARANORMAL,
     .name = "Paranormal",
     .stalker_name = "THE SPIRIT",
     .escape_message = "BANISHED!",
     .caught_message = "POSSESSED!",
     .behind_message = "IT'S HAUNTING!",
     .ahead_message = "OUTRUNNING!"},
    // THEME_ZOMBIE - Zombie apocalypse
    {.id = THEME_ZOMBIE,
     .name = "Zombie Horde",
     .stalker_name = "THE HORDE",
     .escape_message = "SURVIVED!",
     .caught_message = "INFECTED!",
     .behind_message = "THEY'RE CLOSE!",
     .ahead_message = "BREAKING FREE!"},
    // THEME_ALIEN - Sci-fi
    {.id = THEME_ALIEN,
     .name = "Alien Pursuit",
     .stalker_name = "THE XENOMORPH",
     .escape_message = "ESCAPED POD!",
     .caught_message = "CAPTURED!",
     .behind_message = "CLOSING IN!",
     .ahead_message = "EVADING!"},
    // THEME_WEREWOLF - Full moon chase
    {.id = THEME_WEREWOLF,
     .name = "Full Moon",
     .stalker_name = "THE BEAST",
     .escape_message = "DAWN BREAKS!",
     .caught_message = "MAULED!",
     .behind_message = "IT HOWLS!",
     .ahead_message = "AHEAD OF IT!"}};

// Color getters (can't use GColor in static init). The classic slasher's
// blood red is Outrun's own color, the one in the logo.
GColor themes_get_primary_color(StalkerTheme theme) {
  switch (theme) {
  case THEME_PARANORMAL:
    return GColorCyan;
  case THEME_ZOMBIE:
    return GColorGreen;
  case THEME_ALIEN:
    return GColorYellow;
  case THEME_WEREWOLF:
    return GColorLightGray;
  default:
    return GColorRed;
  }
}

// Bright enough to glow on black: red slasher, ghostly cyan, zombie green,
// alien orange, yellow wolf eyes.
GColor themes_get_eye_color(StalkerTheme theme) {
  switch (theme) {
  case THEME_PARANORMAL:
    return GColorCyan;
  case THEME_ZOMBIE:
    return GColorGreen;
  case THEME_ALIEN:
    return GColorOrange;
  case THEME_WEREWOLF:
    return GColorChromeYellow;
  default:
    return GColorRed;
  }
}

// Theme-specific vibration patterns
static const uint32_t CLASSIC_PULSE[] = {50, 100, 50};
static const uint32_t PARANORMAL_PULSE[] = {100, 200, 100, 200, 100};
static const uint32_t ZOMBIE_PULSE[] = {30, 50, 30, 50, 30, 50, 30};
static const uint32_t ALIEN_PULSE[] = {150, 75, 150};
static const uint32_t WEREWOLF_PULSE[] = {200, 100, 50, 100, 200};

static const uint32_t CLASSIC_DANGER[] = {100, 50, 100, 50, 100, 50, 100};
static const uint32_t PARANORMAL_DANGER[] = {300, 100, 300, 100, 300};
static const uint32_t ZOMBIE_DANGER[] = {50, 25, 50, 25, 50, 25, 50, 25, 50};
static const uint32_t ALIEN_DANGER[] = {200, 50, 200, 50, 200, 50, 200};
static const uint32_t WEREWOLF_DANGER[] = {400, 200, 400};

static const uint32_t CLASSIC_SCARE[] = {500};
static const uint32_t PARANORMAL_SCARE[] = {100, 50, 100, 50, 500};
static const uint32_t ZOMBIE_SCARE[] = {100, 50, 100, 50, 100, 50, 300};
static const uint32_t ALIEN_SCARE[] = {300, 100, 300, 100, 300};
static const uint32_t WEREWOLF_SCARE[] = {800};

void themes_init(void) {
  s_current_theme = THEME_CLASSIC;
  if (persist_exists(THEME_PERSIST_KEY)) {
    int32_t saved = persist_read_int(THEME_PERSIST_KEY);
    if (saved >= 0 && saved < THEME_COUNT) {
      s_current_theme = (StalkerTheme)saved;
    }
  }
}

StalkerTheme themes_get_current(void) { return s_current_theme; }

bool themes_set_current(StalkerTheme theme) {
  if (theme >= THEME_COUNT) {
    return false;
  }

  s_current_theme = theme;
  persist_write_int(THEME_PERSIST_KEY, (int32_t)theme);
  return true;
}

const ThemeConfig *themes_get_config(StalkerTheme theme) {
  if (theme >= THEME_COUNT) {
    return &THEMES[THEME_CLASSIC];
  }
  return &THEMES[theme];
}

const ThemeConfig *themes_get_current_config(void) {
  return &THEMES[s_current_theme];
}

#define PAT(arr) {.durations = (arr), .count = ARRAY_LENGTH(arr)}

// Indexed by StalkerTheme.
static const HapticPattern PULSES[THEME_COUNT] = {
    PAT(CLASSIC_PULSE), PAT(PARANORMAL_PULSE), PAT(ZOMBIE_PULSE),
    PAT(ALIEN_PULSE),   PAT(WEREWOLF_PULSE),
};
static const HapticPattern DANGERS[THEME_COUNT] = {
    PAT(CLASSIC_DANGER), PAT(PARANORMAL_DANGER), PAT(ZOMBIE_DANGER),
    PAT(ALIEN_DANGER),   PAT(WEREWOLF_DANGER),
};
static const HapticPattern SCARES[THEME_COUNT] = {
    PAT(CLASSIC_SCARE), PAT(PARANORMAL_SCARE), PAT(ZOMBIE_SCARE),
    PAT(ALIEN_SCARE),   PAT(WEREWOLF_SCARE),
};

static void play(const HapticPattern *patterns) {
  const WatchInterface *w = watch();
  if (w && w->play) {
    w->play(&patterns[s_current_theme]);
  }
}

void themes_haptic_pulse(void) { play(PULSES); }

void themes_haptic_danger(void) { play(DANGERS); }

void themes_haptic_scare(void) { play(SCARES); }
