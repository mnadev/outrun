#pragma once

#include <pebble.h>

void menu_window_push(void);

/** Redraw the home screen (e.g. when plans arrive from the phone). */
void menu_window_refresh(void);
