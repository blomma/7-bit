#pragma once

#include <pebble.h>

// Reads the files that tools/make_digits.py and tools/make_sky.py write, and
// draws their characters into the frame buffer. make_digits.py describes the
// format.

// The values match the inks in tools/make_digits.py.
typedef enum {
    INK_WHITE  = 0,
    INK_SHADOW = 1,
    // White, with a black outline a pixel wide over what is beneath it.
    INK_OUTLINED = 2,
} Ink;

// Free the data with free(). NULL if it could not be loaded.
uint8_t *characters_load(uint32_t resource_id);

// The slot size in the header.
GSize characters_slot_size(const uint8_t *data);

const uint8_t *characters_set(const uint8_t *data, int index);

// The backing of a digit: how many rectangles it has, then those.
const uint8_t *characters_backing(const uint8_t *data, int digit);

// One of the layouts of a digit: how many characters it has, then those.
#define LAYOUTS_PER_DIGIT 2
const uint8_t *characters_layout(const uint8_t *data, int digit, int index);

const uint8_t *characters_glyph(const uint8_t *data, const uint8_t *set,
                                int index);

// A random glyph of a set.
const uint8_t *characters_pick(const uint8_t *data, const uint8_t *set,
                               uint32_t *random);

// The next random number. The state can not be zero.
uint32_t characters_random(uint32_t *state);

// One row of a glyph, lowest bit on the left. Rows outside the glyph are empty.
uint32_t characters_glyph_row(const uint8_t *glyph, int y);

// A row of the frame buffer, which has no pixels if it is outside the frame. On
// a round display the rows differ in length.
GBitmapDataRowInfo characters_frame_row(const GBitmap *frame, int y);

void characters_draw_glyph(GBitmap *frame, const uint8_t *glyph, GPoint origin,
                           GColor color);

// Black, a pixel wide, around where the glyph goes.
void characters_draw_outline(GBitmap *frame, const uint8_t *glyph,
                             GPoint origin);

void characters_draw_glyph_with_ink(GBitmap *frame, const uint8_t *glyph,
                                    GPoint origin, Ink ink);
