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

static uint8_t *s_data;

static const uint8_t *prv_glyph(LabelSet set, int index) {
    const int glyph_count = s_data[2];
    return characters_entry(
        s_data, characters_entry(s_data, glyph_count + set)[2 + index]);
}

// The glyph of a character, or NULL if it has none, as a space.
static const uint8_t *prv_text_glyph(char character) {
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

void labels_draw_condition(GBitmap *frame, Condition condition, GPoint origin,
                           GColor color) {
    if (s_data) {
        characters_draw_glyph(frame, prv_glyph(SET_CONDITIONS, condition),
                              origin, color);
    }
}

void labels_draw_sunrise(GBitmap *frame, GPoint origin, GColor color) {
    if (s_data) {
        characters_draw_glyph(frame, prv_glyph(SET_SUN, 0), origin, color);
    }
}

void labels_draw_sunset(GBitmap *frame, GPoint origin, GColor color) {
    if (s_data) {
        characters_draw_glyph(frame, prv_glyph(SET_SUN, 1), origin, color);
    }
}
