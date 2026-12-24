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

// Entry number index of the offsets: the glyphs, then the sets, then the
// digits.
const uint8_t *characters_entry(const uint8_t *data, int index);

// A random glyph of a set.
const uint8_t *characters_pick(const uint8_t *data, const uint8_t *set,
                               uint32_t *random);

// The next random number. The state can not be zero.
uint32_t characters_random(uint32_t *state);

// One row of a glyph, lowest bit on the left. Rows outside the glyph are empty.
uint32_t characters_glyph_row(const uint8_t *glyph, int y);

void characters_draw_row(GBitmap *frame, uint32_t bits, int left, int y,
                         GColor color);

void characters_draw_glyph(GBitmap *frame, const uint8_t *glyph, GPoint origin,
                           GColor color);

// Black, a pixel wide, around where the glyph goes.
void characters_draw_outline(GBitmap *frame, const uint8_t *glyph,
                             GPoint origin);

void characters_draw_glyph_with_ink(GBitmap *frame, const uint8_t *glyph,
                                    GPoint origin, Ink ink);
