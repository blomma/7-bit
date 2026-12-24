#include "characters.h"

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

const uint8_t *characters_entry(const uint8_t *data, int index) {
    const uint8_t *offset = data + 4 + index * 2;
    return data + (offset[0] | offset[1] << 8);
}

const uint8_t *characters_pick(const uint8_t *data, const uint8_t *set,
                               uint32_t *random) {
    return characters_entry(data, set[2 + characters_random(random) % set[1]]);
}

uint32_t characters_random(uint32_t *state) {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

uint32_t characters_glyph_row(const uint8_t *glyph, int y) {
    const int row_bytes = (glyph[2] + 7) / 8;
    uint32_t  bits      = 0;
    if (y >= 0 && y < glyph[3]) {
        for (int i = 0; i < row_bytes; i++) {
            bits |= (uint32_t)glyph[4 + y * row_bytes + i] << (i * 8);
        }
    }
    return bits;
}

void characters_draw_row(GBitmap *frame, uint32_t bits, int left, int y,
                         GColor color) {
    if (y < 0 || y >= gbitmap_get_bounds(frame).size.h) {
        return;
    }
    // On a round display the rows differ in length.
    const GBitmapDataRowInfo row = gbitmap_get_data_row_info(frame, y);
    for (int x = left; bits; x++, bits >>= 1) {
        if ((bits & 1) && x >= row.min_x && x <= row.max_x) {
            row.data[x] = color.argb;
        }
    }
}

void characters_draw_glyph(GBitmap *frame, const uint8_t *glyph, GPoint origin,
                           GColor color) {
    for (int y = 0; y < glyph[3]; y++) {
        characters_draw_row(frame, characters_glyph_row(glyph, y),
                            origin.x + glyph[0], origin.y + glyph[1] + y,
                            color);
    }
}

void characters_draw_outline(GBitmap *frame, const uint8_t *glyph,
                             GPoint origin) {
    // The outline reaches a pixel further than the glyph on every side.
    for (int y = -1; y <= glyph[3]; y++) {
        const uint32_t near = characters_glyph_row(glyph, y - 1) |
                              characters_glyph_row(glyph, y) |
                              characters_glyph_row(glyph, y + 1);
        characters_draw_row(frame, near | near << 1 | near << 2,
                            origin.x + glyph[0] - 1, origin.y + glyph[1] + y,
                            GColorBlack);
    }
}

void characters_draw_glyph_with_ink(GBitmap *frame, const uint8_t *glyph,
                                    GPoint origin, Ink ink) {
    if (ink == INK_OUTLINED) {
        characters_draw_outline(frame, glyph, origin);
    }
    characters_draw_glyph(frame, glyph, origin,
                          ink == INK_SHADOW ? GColorDarkGray : GColorWhite);
}
