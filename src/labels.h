#pragma once

#include <pebble.h>

// Small text, from the file that tools/make_labels.py writes.

#define DEGREE_SIGN "\xb0"

void labels_init(void);
void labels_deinit(void);

GSize labels_text_size(const char *text);

// Draws digits, spaces, "-:", DEGREE_SIGN and the capital letters of "FEELS",
// "MOONRISE", "MOONSET", "TODAY", "TOMORROW", "AM" and "PM". A character that
// has no glyph is left blank. To use another one, add it to TEXT in labels.c.
void labels_draw_text(GBitmap *frame, const char *text, GPoint origin,
                      GColor color, bool outlined);
