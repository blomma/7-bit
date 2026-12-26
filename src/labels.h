#pragma once

#include <pebble.h>

#include "weather.h"

// Small text and icons, from the file that tools/make_labels.py writes.

#define DEGREE_SIGN "\xb0"

void labels_init(void);
void labels_deinit(void);

GSize labels_text_size(const char *text);

// Draws digits, spaces, "-%:", DEGREE_SIGN and the capital letters of the
// weekdays and "FEELS".
void labels_draw_text(GBitmap *frame, const char *text, GPoint origin,
                      GColor color, bool outlined);

// Every icon of a condition fits in this size. tools/make_labels.py reads both
// of the sizes from here, and checks the icons against them.
#define LABELS_CONDITION_SIZE GSize(15, 13)
void labels_draw_condition(GBitmap *frame, Condition condition, GPoint origin);

#define LABELS_SUN_SIZE GSize(11, 10)
void labels_draw_sunrise(GBitmap *frame, GPoint origin);
void labels_draw_sunset(GBitmap *frame, GPoint origin);
