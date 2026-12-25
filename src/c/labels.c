#include "labels.h"

#include "characters.h"

// The sets of the file, in the order that tools/make_labels.py writes them.
typedef enum {
    SET_TEXT,
    SET_CONDITIONS,
    SET_SUN,
} LabelSet;

// The same characters, in the same order, as TEXT in tools/make_labels.py.
static const char TEXT[] =
    "0123456789-%:" DEGREE_SIGN "ADEFHILMNORSTUW";

// The data of the file, NULL while it is not loaded.
static uint8_t *s_data;

static const uint8_t *prv_glyph(LabelSet set, int index) {
    return characters_glyph(s_data, characters_set(s_data, set), index);
}

// The glyph of a character, or NULL if it has none, as a space.
static const uint8_t *prv_text_glyph(char character) {
    // strchr() gives the place of the character in TEXT, or NULL. Taking away
    // the start of TEXT leaves its number, which is that of its glyph too.
    const char *found = strchr(TEXT, character);
    return found ? prv_glyph(SET_TEXT, found - TEXT) : NULL;
}

// How far it is from one character to the next. Narrow ones get more room.
static int prv_advance(const uint8_t *glyph) {
    if (!glyph) {
        return characters_slot_size(s_data).w;
    }
    const int width = glyph[2];
    return width + (width < 6 ? 2 : 1);
}

void labels_init(void) {
    s_data = characters_load(RESOURCE_ID_LABELS);
}

void labels_deinit(void) {
    free(s_data);
    s_data = NULL;
}

GSize labels_text_size(const char *text) {
    if (!s_data) {
        return GSizeZero;
    }
    // Text in C is a row of characters that ends in a 0. So *c is false at the
    // end, which stops the loop.
    int width = 0;
    for (const char *c = text; *c; c++) {
        width += prv_advance(prv_text_glyph(*c));
    }
    return GSize(width, characters_slot_size(s_data).h);
}

void labels_draw_text(GBitmap *frame, const char *text, GPoint origin,
                      GColor color, bool outlined) {
    if (!s_data) {
        return;
    }
    // All the outlines go first, so that none covers the character before it.
    for (int pass = outlined ? 0 : 1; pass < 2; pass++) {
        // Where the next character goes. After each one it moves to the right.
        GPoint at = origin;
        for (const char *c = text; *c; c++) {
            const uint8_t *glyph = prv_text_glyph(*c);
            if (glyph && pass == 0) {
                characters_draw_outline(frame, glyph, at);
            } else if (glyph) {
                characters_draw_glyph(frame, glyph, at, color);
            }
            at.x += prv_advance(glyph);
        }
    }
}

// An icon is drawn just like a character, and always in white.
static void prv_draw_icon(GBitmap *frame, LabelSet set, int index,
                          GPoint origin) {
    if (s_data) {
        characters_draw_glyph(frame, prv_glyph(set, index), origin,
                              GColorWhite);
    }
}

void labels_draw_condition(GBitmap *frame, Condition condition, GPoint origin) {
    prv_draw_icon(frame, SET_CONDITIONS, condition, origin);
}

void labels_draw_sunrise(GBitmap *frame, GPoint origin) {
    prv_draw_icon(frame, SET_SUN, 0, origin);
}

void labels_draw_sunset(GBitmap *frame, GPoint origin) {
    prv_draw_icon(frame, SET_SUN, 1, origin);
}
