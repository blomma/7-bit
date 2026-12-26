#include "characters.h"

// The data is a long row of bytes. The functions here find a place in it and
// return a pointer to that place. What is there, by the number in the brackets:
//
//   data      [0] slot width  [1] slot height  [2] number of glyphs
//             [3] number of sets  [4] and on: where each of them is
//   glyph     [0] x  [1] y  [2] width  [3] height  [4] and on: its pixels
//   set       [0] ink  [1] number of glyphs  [2] and on: which glyphs
//   backing   [0] number of rectangles  [1] and on: the rectangles
//   layout    [0] number of characters  [1] and on: the characters
//
// A glyph is the picture of a character. Each of its pixels is a single bit, 1
// if it is drawn. These work on bits:
//
//   a << 3, a >> 3   moves all bits 3 places up, or down
//   a | b            the bits that are in a, in b or in both
//   a & b            the bits that are in both, so "a & 1" is the lowest bit
//   a ^ b            the bits that are in only one of them

// A digit can be drawn in a few ways, its layouts. Its entries are the backing,
// then the layouts.
#define LAYOUTS_PER_DIGIT 2
#define ENTRIES_PER_DIGIT (1 + LAYOUTS_PER_DIGIT)

// Copies a file from the resources into memory. malloc() finds room for it, and
// gives NULL if there is too little left.
uint8_t *characters_load(uint32_t resource_id) {
    const ResHandle handle = resource_get_handle(resource_id);
    const size_t    size   = resource_size(handle);
    uint8_t        *data   = malloc(size);
    if (!data || resource_load(handle, data, size) != size) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Could not load resource %d",
                (int)resource_id);
        free(data);
        return NULL;
    }
    return data;
}

GSize characters_slot_size(const uint8_t *data) {
    return GSize(data[0], data[1]);
}

// Entry number index of the offsets: the glyphs, then the sets, then the
// digits.
static const uint8_t *prv_entry(const uint8_t *data, int index) {
    // An offset takes two bytes, the low one first. This puts them together.
    const uint8_t *offset = data + 4 + index * 2;
    return data + (offset[0] | offset[1] << 8);
}

const uint8_t *characters_set(const uint8_t *data, int index) {
    const int glyph_count = data[2];
    return prv_entry(data, glyph_count + index);
}

static const uint8_t *prv_digit_entry(const uint8_t *data, int digit,
                                      int entry) {
    const int set_count = data[3];
    return characters_set(data, set_count + digit * ENTRIES_PER_DIGIT + entry);
}

const uint8_t *characters_glyph(const uint8_t *data, const uint8_t *set,
                                int index) {
    return prv_entry(data, set[2 + index]);
}

const uint8_t *characters_find(const uint8_t *data, const uint8_t *set,
                               const char *text, char character) {
    // strchr() gives the place of the character in the text, or NULL. Taking
    // away the start of the text leaves its number, which is that of its glyph
    // too.
    const char *found = strchr(text, character);
    return found ? characters_glyph(data, set, found - text) : NULL;
}

const uint8_t *characters_pick(const uint8_t *data, const uint8_t *set,
                               uint32_t *random) {
    return characters_glyph(data, set, characters_random(random) % set[1]);
}

// A well-known recipe, xorshift, that stirs the bits of a number around. The
// result only looks random: the same start always gives the same numbers.
uint32_t characters_random(uint32_t *state) {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

GRect characters_glyph_bounds(const uint8_t *glyph) {
    return GRect(glyph[0], glyph[1], glyph[2], glyph[3]);
}

uint32_t characters_glyph_row(const uint8_t *glyph, int y) {
    // A byte has 8 pixels. The + 7 rounds the number of bytes up.
    const int row_bytes = (glyph[2] + 7) / 8;
    uint32_t  bits      = 0;
    if (y >= 0 && y < glyph[3]) {
        for (int i = 0; i < row_bytes; i++) {
            bits |= (uint32_t)glyph[4 + y * row_bytes + i] << (i * 8);
        }
    }
    return bits;
}

GBitmapDataRowInfo characters_frame_row(const GBitmap *frame, int y) {
    if (y < 0 || y >= gbitmap_get_bounds(frame).size.h) {
        return (GBitmapDataRowInfo){.data = NULL, .min_x = 0, .max_x = -1};
    }
    return gbitmap_get_data_row_info(frame, y);
}

// Draws one row of a glyph. Each time around it looks at the lowest bit, then
// moves the others down, until none is left. The checks against min_x and max_x
// matter: writing past the end of a row would damage other memory.
static void prv_draw_row(GBitmap *frame, uint32_t bits, int left, int y,
                         GColor color) {
    const GBitmapDataRowInfo row = characters_frame_row(frame, y);
    for (int x = left; bits; x++, bits >>= 1) {
        // A 1 colors the pixel. A 0 leaves what was there, so what is behind a
        // character shows through.
        if ((bits & 1) && x >= row.min_x && x <= row.max_x) {
            row.data[x] = color.argb;
        }
    }
}

void characters_draw_glyph(GBitmap *frame, const uint8_t *glyph, GPoint origin,
                           GColor color) {
    // Row by row, from the top. glyph[0] and glyph[1] are how far the pixels
    // start from the origin, which puts a "-" halfway up the line, for example.
    for (int y = 0; y < glyph[3]; y++) {
        prv_draw_row(frame, characters_glyph_row(glyph, y), origin.x + glyph[0],
                     origin.y + glyph[1] + y, color);
    }
}

void characters_draw_outline(GBitmap *frame, const uint8_t *glyph,
                             GPoint origin) {
    // The outline reaches a pixel further than the glyph on every side.
    for (int y = -1; y <= glyph[3]; y++) {
        // The rows above, at and below this one, together, and then moved to
        // the side by 0, 1 and 2 pixels. That is the glyph grown by a pixel all
        // around.
        const uint32_t near = characters_glyph_row(glyph, y - 1) |
                              characters_glyph_row(glyph, y) |
                              characters_glyph_row(glyph, y + 1);
        prv_draw_row(frame, near | near << 1 | near << 2,
                     origin.x + glyph[0] - 1, origin.y + glyph[1] + y,
                     GColorBlack);
    }
}

void characters_draw_glyph_with_ink(GBitmap *frame, const uint8_t *glyph,
                                    GPoint origin, Ink ink) {
    // The outline goes first, so that the character covers the middle of it.
    if (ink == INK_OUTLINED) {
        characters_draw_outline(frame, glyph, origin);
    }
    characters_draw_glyph(frame, glyph, origin,
                          ink == INK_SHADOW ? GColorDarkGray : GColorWhite);
}

void characters_fill_backing(GContext *ctx, const uint8_t *data, int digit,
                             GPoint origin) {
    // The first byte is the number of rectangles. Then come four bytes for
    // each: x, y, width and height. "rect += 4" goes on to the next one.
    const uint8_t *backing = prv_digit_entry(data, digit, 0);
    const int      count   = backing[0];
    const uint8_t *rect    = backing + 1;

    for (int i = 0; i < count; i++, rect += 4) {
        // GRect is x, y, width, height. The data counts from the corner of the
        // slot, and origin is where that corner is on the display. The last two
        // values are for rounded corners, which we do not want.
        graphics_fill_rect(
            ctx,
            GRect(origin.x + rect[0], origin.y + rect[1], rect[2], rect[3]), 0,
            GCornerNone);
    }
}

void characters_draw_digit(GBitmap *frame, const uint8_t *data, int digit,
                           GPoint origin, uint32_t *random) {
    // As above, but with three bytes for each character: x, y and the number of
    // the set to pick from. "random" is a pointer, so that each pick changes
    // the number of the caller and the next pick is another one.
    const int      choice = characters_random(random) % LAYOUTS_PER_DIGIT;
    const uint8_t *layout = prv_digit_entry(data, digit, 1 + choice);
    const int      count  = layout[0];
    const uint8_t *entry  = layout + 1;

    for (int i = 0; i < count; i++, entry += 3) {
        // Pick one character from the set and draw it at its place in the slot.
        // set[0] says how: white, gray, or white with an outline.
        const uint8_t *set = characters_set(data, entry[2]);
        characters_draw_glyph_with_ink(
            frame, characters_pick(data, set, random),
            GPoint(origin.x + entry[0], origin.y + entry[1]), (Ink)set[0]);
    }
}
