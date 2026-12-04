/**
 * settings.c - User settings with persistent storage
 */

#include "settings.h"
#include <pebble.h>
#include <stdio.h>

// Persisted settings are wrapped with a magic + version so an old or foreign
// blob is detected and ignored instead of being misread as the current struct.
// Bump SETTINGS_VERSION whenever the AppSettings layout changes.
#define SETTINGS_MAGIC 0x4F55u // 'O','U'
#define SETTINGS_VERSION 3u     // v2 added AppSettings.accent, v3 max_hr
// v3 only filled padding (max_hr is the last byte of a struct padded to a
// multiple of 4), so a v2 blob is the same size: it is kept, not dropped.
#define SETTINGS_VERSION_V2 2u

typedef struct {
  uint16_t magic;
  uint16_t version;
  AppSettings settings;
} PersistedSettings;

static AppSettings s_settings;

static void apply_defaults(void) {
  s_settings.units = UNITS_KM;
  s_settings.target_pace_sec_per_km = DEFAULT_TARGET_PACE_SEC;
  s_settings.hr_zone_lo = DEFAULT_HR_ZONE_LO;
  s_settings.hr_zone_hi = DEFAULT_HR_ZONE_HI;
  s_settings.pace_alerts_enabled = true;
  s_settings.hr_alerts_enabled = true;
  s_settings.accent = ACCENT_THEME;
  s_settings.max_hr = DEFAULT_MAX_HR;
}

void settings_init(void) {
  bool loaded = false;

  if (persist_exists(SETTINGS_PERSIST_KEY)) {
    PersistedSettings stored;
    int read = persist_read_data(SETTINGS_PERSIST_KEY, &stored, sizeof(stored));
    if (read == (int)sizeof(stored) && stored.magic == SETTINGS_MAGIC &&
        (stored.version == SETTINGS_VERSION || stored.version == SETTINGS_VERSION_V2)) {
      s_settings = stored.settings;
      loaded = true;
      if (stored.version == SETTINGS_VERSION_V2) {
        s_settings.max_hr = DEFAULT_MAX_HR; // what was padding
        settings_save();
      }
    }
    // Unrecognized/old-format data is intentionally dropped here; we fall back
    // to defaults below and overwrite it in the current versioned format.
  }

  if (!loaded) {
    apply_defaults();
    settings_save();
  }

  if (s_settings.hr_zone_lo >= s_settings.hr_zone_hi) {
    s_settings.hr_zone_lo = DEFAULT_HR_ZONE_LO;
    s_settings.hr_zone_hi = DEFAULT_HR_ZONE_HI;
  }

  if (s_settings.accent >= ACCENT_COUNT) {
    s_settings.accent = ACCENT_THEME;
  }

  if (s_settings.units != UNITS_KM && s_settings.units != UNITS_MI) {
    s_settings.units = UNITS_KM;
  }

  if (s_settings.max_hr < MAX_HR_MIN || s_settings.max_hr > MAX_HR_MAX) {
    s_settings.max_hr = DEFAULT_MAX_HR;
  }
}

const AppSettings *settings_get(void) { return &s_settings; }

void settings_set_units(DistanceUnits units) {
  s_settings.units = units;
  settings_save();
}

void settings_set_target_pace(int32_t pace_sec_per_km) {
  if (pace_sec_per_km < 180) {
    pace_sec_per_km = 180;
  }
  if (pace_sec_per_km > 900) {
    pace_sec_per_km = 900;
  }
  s_settings.target_pace_sec_per_km = pace_sec_per_km;
  settings_save();
}

#if !defined(PBL_PLATFORM_APLITE)
void settings_set_max_hr(uint8_t bpm) {
  if (bpm < MAX_HR_MIN) {
    bpm = MAX_HR_MIN;
  }
  if (bpm > MAX_HR_MAX) {
    bpm = MAX_HR_MAX;
  }
  s_settings.max_hr = bpm;
  settings_save();
}
#endif

void settings_set_hr_zone(uint8_t lo, uint8_t hi) {
  if (hi <= lo) {
    return; // ignore an inverted/empty band
  }

  // Clamp the band into [HR_ZONE_MIN, HR_ZONE_MAX] as a unit, preserving its
  // width, so stepping it past an edge saturates instead of shrinking.
  uint8_t width = (uint8_t)(hi - lo);
  if (width > (HR_ZONE_MAX - HR_ZONE_MIN)) {
    width = (uint8_t)(HR_ZONE_MAX - HR_ZONE_MIN);
  }
  if (hi > HR_ZONE_MAX) {
    hi = HR_ZONE_MAX;
    lo = (uint8_t)(hi - width);
  }
  if (lo < HR_ZONE_MIN) {
    lo = HR_ZONE_MIN;
    hi = (uint8_t)(lo + width);
  }

  s_settings.hr_zone_lo = lo;
  s_settings.hr_zone_hi = hi;
  settings_save();
}

void settings_set_accent(AccentColor accent) {
  if (accent >= ACCENT_COUNT) {
    return;
  }
  s_settings.accent = (uint8_t)accent;
  settings_save();
}

const char *settings_accent_name(AccentColor accent) {
  switch (accent) {
  case ACCENT_THEME:
    return "Theme";
  case ACCENT_RED:
    return "Red";
  case ACCENT_ORANGE:
    return "Orange";
  case ACCENT_YELLOW:
    return "Yellow";
  case ACCENT_GREEN:
    return "Green";
  case ACCENT_CYAN:
    return "Cyan";
  case ACCENT_BLUE:
    return "Blue";
  case ACCENT_MAGENTA:
    return "Magenta";
  case ACCENT_WHITE:
    return "White";
  default:
    return "Theme";
  }
}

void settings_set_pace_alerts(bool enabled) {
  s_settings.pace_alerts_enabled = enabled;
  settings_save();
}

void settings_set_hr_alerts(bool enabled) {
  s_settings.hr_alerts_enabled = enabled;
  settings_save();
}

void settings_save(void) {
  PersistedSettings stored = {
      .magic = SETTINGS_MAGIC,
      .version = SETTINGS_VERSION,
      .settings = s_settings,
  };
  persist_write_data(SETTINGS_PERSIST_KEY, &stored, sizeof(stored));
}

int32_t settings_display_pace(int32_t pace_sec_per_km) {
  if (s_settings.units == UNITS_MI) {
    return (pace_sec_per_km * METERS_PER_MILE) / 1000;
  }
  return pace_sec_per_km;
}

int32_t settings_pace_from_display(int32_t display_pace) {
  if (s_settings.units == UNITS_MI) {
    return (display_pace * 1000) / METERS_PER_MILE;
  }
  return display_pace;
}

int32_t settings_pace_step_to_sec_per_km(int32_t display_step_sec) {
  // A step is a delta in display units; the display<->km mapping is linear
  // through the origin, so the same conversion applies to deltas. In km mode
  // this is a no-op (15 -> 15); in miles a 15s/mile step is ~9s/km.
  return settings_pace_from_display(display_step_sec);
}

int32_t settings_step_target_pace(int32_t pace_sec_per_km, int direction) {
  // Step the displayed pace, then convert back, so UP/DOWN always moves what
  // the runner sees by exactly one step (15 s/mi doesn't truncate to 14.5).
  int32_t display = settings_display_pace(pace_sec_per_km);
  display += direction * PACE_ADJUST_STEP_SEC;
  if (s_settings.units == UNITS_MI) {
    return (display * 1000 + METERS_PER_MILE / 2) / METERS_PER_MILE;
  }
  return display;
}

void settings_format_pace(char *buffer, size_t size, int32_t pace_sec_per_km) {
  int32_t display = settings_display_pace(pace_sec_per_km);
  int minutes = display / 60;
  int seconds = display % 60;
  snprintf(buffer, size, "%d:%02d", minutes, seconds);
}

void settings_format_distance(char *buffer, size_t size, uint32_t meters) {
  if (s_settings.units == UNITS_MI) {
    uint32_t whole = meters / METERS_PER_MILE;
    uint32_t tenths = ((meters % METERS_PER_MILE) * 10) / METERS_PER_MILE;
    snprintf(buffer, size, "%lu.%lu mi", (unsigned long)whole,
             (unsigned long)tenths);
  } else {
    uint32_t whole = meters / 1000;
    uint32_t tenths = (meters % 1000) / 100;
    snprintf(buffer, size, "%lu.%lu km", (unsigned long)whole,
             (unsigned long)tenths);
  }
}

void settings_format_distance_precise(char *buffer, size_t size, uint32_t meters) {
  // Truncated, like a running watch: 3.10 until you've reached 3.11.
  uint32_t unit = s_settings.units == UNITS_MI ? METERS_PER_MILE : 1000;
  uint32_t whole = meters / unit;
  uint32_t hundredths = ((meters % unit) * 100) / unit;
  snprintf(buffer, size, "%lu.%02lu %s", (unsigned long)whole,
           (unsigned long)hundredths, s_settings.units == UNITS_MI ? "mi" : "km");
}

const char *settings_unit_suffix(void) {
  return s_settings.units == UNITS_MI ? "/mi" : "/km";
}
