#include "labels.h"

#include "characters.h"

// The characters that have a glyph, in both sizes. tools/make_labels.py reads
// them from here, so run it after a change.
static const char TEXT[] = "0123456789-:" DEGREE_SIGN "ABCEFGIJLMNOPQRSTUVY";

// The data of the file, NULL while it is not loaded.
static uint8_t *s_data;

// The glyph of a character, or NULL if it has none, as a space.
static const uint8_t *prv_text_glyph(char character, LabelSize size) {
    return characters_find(s_data, characters_set(s_data, size), TEXT,
                           character);
}

// How far it is from one character to the next. Narrow ones get more room.
static int prv_advance(const uint8_t *glyph) {
    if (!glyph) {
        return characters_slot_size(s_data).w;
    }
    const int width = characters_glyph_bounds(glyph).size.w;
    return width + (width < 6 ? 2 : 1);
}

void labels_init(void) {
    s_data = characters_load(RESOURCE_ID_LABELS);
}

void labels_deinit(void) {
    free(s_data);
    s_data = NULL;
}

GSize labels_text_size(const char *text, LabelSize size) {
    if (!s_data) {
        return GSizeZero;
    }
    // Text in C is a row of characters that ends in a 0. So *c is false at the
    // end, which stops the loop.
    int width = 0;
    for (const char *c = text; *c; c++) {
        width += prv_advance(prv_text_glyph(*c, size));
    }
    // Every line is as high as a digit. Only the tail of a Q hangs below it.
    const GRect digit = characters_glyph_bounds(prv_text_glyph('0', size));
    return GSize(width, digit.origin.y + digit.size.h);
}

void labels_draw_text(GBitmap *frame, const char *text, LabelSize size,
                      GPoint origin, GColor color, bool outlined) {
    if (!s_data) {
        return;
    }
    // All the outlines go first, so that none covers the character before it.
    for (int pass = outlined ? 0 : 1; pass < 2; pass++) {
        // Where the next character goes. After each one it moves to the right.
        GPoint at = origin;
        for (const char *c = text; *c; c++) {
            const uint8_t *glyph = prv_text_glyph(*c, size);
            if (glyph && pass == 0) {
                characters_draw_outline(frame, glyph, at);
            } else if (glyph) {
                characters_draw_glyph(frame, glyph, at, color);
            }
            at.x += prv_advance(glyph);
        }
    }
}
