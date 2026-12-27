#pragma once

#include <pebble.h>

// Small text, from the file that tools/make_labels.py writes.

#define DEGREE_SIGN "\xb0"

void labels_init(void);
void labels_deinit(void);

// The values are the sets in the file, in the order that tools/make_labels.py
// writes them.
typedef enum {
    LABEL_SMALL = 0,
    LABEL_LARGE = 1,
} LabelSize;

GSize labels_text_size(const char *text, LabelSize size);

// Draws digits, spaces, "-:", DEGREE_SIGN and most capital letters. A character
// that has no glyph is left blank. To use another one, add it to TEXT in
// labels.c.
void labels_draw_text(GBitmap *frame, const char *text, LabelSize size,
                      GPoint origin, GColor color, bool outlined);
