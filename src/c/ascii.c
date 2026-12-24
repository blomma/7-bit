#include <pebble.h>

#define TIME_DIGITS 4

// A style is a data file that says where the characters of each digit go, and
// which characters may go in each place. tools/make_digits.py writes the files
// and describes the format.
#define LAYOUTS_PER_DIGIT 2
#define ENTRIES_PER_DIGIT (1 + LAYOUTS_PER_DIGIT)

// The band's shadow is this part of the height of the band. Most of it falls
// below the band, as if the light comes from above.
#define SHADOW_ABOVE_DIVISOR 24
#define SHADOW_BELOW_DIVISOR 8

#define PERSIST_KEY_STYLE 1

// The values match the options in src/pkjs/config.js.
typedef enum {
    STYLE_MOSAIC   = 0,
    STYLE_EXTRUDED = 1,
    STYLE_PACKED   = 2,
    STYLE_STACKED  = 3,
    STYLE_COUNT,
} Style;

// The values match the inks in tools/make_digits.py.
typedef enum {
    INK_WHITE  = 0,
    INK_SHADOW = 1,
    // White, with a black outline a pixel wide over what is beneath it.
    INK_OUTLINED = 2,
} Ink;

static const uint32_t STYLE_RESOURCES[STYLE_COUNT] = {
    [STYLE_MOSAIC]   = RESOURCE_ID_DIGITS_MOSAIC,
    [STYLE_EXTRUDED] = RESOURCE_ID_DIGITS_EXTRUDED,
    [STYLE_PACKED]   = RESOURCE_ID_DIGITS_PACKED,
    [STYLE_STACKED]  = RESOURCE_ID_DIGITS_STACKED,
};

static Window  *s_window;
static Layer   *s_time_layer;
static uint8_t *s_data;
static Style    s_style = STYLE_PACKED;
static int      s_digits[TIME_DIGITS];
// Decides which characters are picked. It changes with the minute, so drawing
// the same minute again gives the same picture.
static uint32_t s_seed;

static void prv_unload_style(void) {
    free(s_data);
    s_data = NULL;
}

static void prv_load_style(void) {
    prv_unload_style();

    const ResHandle handle = resource_get_handle(STYLE_RESOURCES[s_style]);
    const size_t    size   = resource_size(handle);
    s_data                 = malloc(size);
    if (!s_data || resource_load(handle, s_data, size) != size) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Could not load the digits of style %d",
                s_style);
        prv_unload_style();
    }
}

static GSize prv_slot_size(void) {
    return GSize(s_data[0], s_data[1]);
}

// Entry number index of the offsets: the glyphs, then the sets, then the
// digits.
static const uint8_t *prv_data_at(int index) {
    const uint8_t *offset = s_data + 4 + index * 2;
    return s_data + (offset[0] | offset[1] << 8);
}

// The entries of a digit: its backing, then its layouts.
static const uint8_t *prv_digit_data(int digit, int entry) {
    return prv_data_at(s_data[2] + s_data[3] + digit * ENTRIES_PER_DIGIT +
                       entry);
}

static uint32_t prv_random(uint32_t *state) {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

static GColor prv_ink_color(Ink ink) {
    switch (ink) {
        case INK_SHADOW:
            return PBL_IF_COLOR_ELSE(GColorDarkGray, GColorWhite);
        default:
            return GColorWhite;
    }
}

// One row of a glyph, lowest bit on the left. Rows outside the glyph are empty.
static uint32_t prv_glyph_row(const uint8_t *glyph, int y) {
    const int row_bytes = (glyph[2] + 7) / 8;
    uint32_t  bits      = 0;
    if (y >= 0 && y < glyph[3]) {
        for (int i = 0; i < row_bytes; i++) {
            bits |= (uint32_t)glyph[4 + y * row_bytes + i] << (i * 8);
        }
    }
    return bits;
}

// The row has to hold x.
static void prv_set_pixel(GBitmapDataRowInfo row, int x, GColor color) {
#if defined(PBL_COLOR)
    row.data[x] = color.argb;
#else
    if (gcolor_equal(color, GColorBlack)) {
        row.data[x / 8] &= ~(1 << (x % 8));
    } else {
        row.data[x / 8] |= 1 << (x % 8);
    }
#endif
}

static void prv_draw_row(GBitmap *frame, uint32_t bits, int left, int y,
                         GColor color) {
    if (y < 0 || y >= gbitmap_get_bounds(frame).size.h) {
        return;
    }
    // On a round display the rows differ in length.
    const GBitmapDataRowInfo row = gbitmap_get_data_row_info(frame, y);
    for (int x = left; bits; x++, bits >>= 1) {
        if ((bits & 1) && x >= row.min_x && x <= row.max_x) {
            prv_set_pixel(row, x, color);
        }
    }
}

// The shadow that the band casts on what is behind it. It is solid in the row
// at start, next to the band, and fades out over the rows after it, by leaving
// out more and more pixels in an even pattern. A step of 1 goes down from
// there, -1 goes up.
static void prv_draw_shadow(GBitmap *frame, int start, int step, int height) {
    static const uint8_t THRESHOLDS[4][4] = {
        {0, 8, 2, 10},
        {12, 4, 14, 6},
        {3, 11, 1, 9},
        {15, 7, 13, 5},
    };
    const int    levels = 16;
    const GColor color  = PBL_IF_COLOR_ELSE(GColorBulgarianRose, GColorBlack);
    const int    frame_height = gbitmap_get_bounds(frame).size.h;

    for (int i = 0; i < height; i++) {
        const int y = start + i * step;
        if (y < 0 || y >= frame_height) {
            return;
        }
        const int                level = levels * (height - i) / height;
        const GBitmapDataRowInfo row   = gbitmap_get_data_row_info(frame, y);
        for (int x = row.min_x; x <= row.max_x; x++) {
            if (THRESHOLDS[y % 4][x % 4] < level) {
                prv_set_pixel(row, x, color);
            }
        }
    }
}

static void prv_draw_glyph(GBitmap *frame, const uint8_t *glyph, GPoint origin,
                           Ink ink) {
    const int left   = origin.x + glyph[0];
    const int top    = origin.y + glyph[1];
    const int height = glyph[3];

    if (ink == INK_OUTLINED) {
        // The outline reaches a pixel further than the glyph on every side.
        for (int y = -1; y <= height; y++) {
            const uint32_t near = prv_glyph_row(glyph, y - 1) |
                                  prv_glyph_row(glyph, y) |
                                  prv_glyph_row(glyph, y + 1);
            prv_draw_row(frame, near | near << 1 | near << 2, left - 1, top + y,
                         GColorBlack);
        }
    }
    for (int y = 0; y < height; y++) {
        prv_draw_row(frame, prv_glyph_row(glyph, y), left, top + y,
                     prv_ink_color(ink));
    }
}

// Fills the shape of a digit, a little larger than its characters. What shows
// around them is the outline of the digit.
static void prv_fill_backing(GContext *ctx, int digit, GPoint origin) {
    const uint8_t *backing = prv_digit_data(digit, 0);
    const int      count   = backing[0];
    const uint8_t *rect    = backing + 1;

    for (int i = 0; i < count; i++, rect += 4) {
        graphics_fill_rect(
            ctx,
            GRect(origin.x + rect[0], origin.y + rect[1], rect[2], rect[3]), 0,
            GCornerNone);
    }
}

// Draws one of the layouts of a digit, with a random pick for each character.
static void prv_draw_digit(GBitmap *frame, int digit, GPoint origin,
                           uint32_t *random) {
    const int      glyph_count = s_data[2];
    const uint8_t *layout =
        prv_digit_data(digit, 1 + prv_random(random) % LAYOUTS_PER_DIGIT);
    const int      count = layout[0];
    const uint8_t *entry = layout + 1;

    for (int i = 0; i < count; i++, entry += 3) {
        const uint8_t *set   = prv_data_at(glyph_count + entry[2]);
        const uint8_t  glyph = set[2 + prv_random(random) % set[1]];
        prv_draw_glyph(frame, prv_data_at(glyph),
                       GPoint(origin.x + entry[0], origin.y + entry[1]),
                       (Ink)set[0]);
    }
}

static void prv_time_layer_update(Layer *layer, GContext *ctx) {
    if (!s_data) {
        return;
    }

    // Stay in the middle of what Timeline Quick View leaves free.
    const GRect bounds = layer_get_unobstructed_bounds(layer);
    const GSize slot   = prv_slot_size();
    const int   left =
        bounds.origin.x + (bounds.size.w - slot.w * TIME_DIGITS) / 2;
    const int top = bounds.origin.y + (bounds.size.h - slot.h) / 2;

    // The band runs from one edge of the display to the other.
    graphics_context_set_fill_color(ctx,
                                    PBL_IF_COLOR_ELSE(GColorRed, GColorWhite));
    graphics_fill_rect(ctx, GRect(bounds.origin.x, top, bounds.size.w, slot.h),
                       0, GCornerNone);

    graphics_context_set_fill_color(ctx, GColorBlack);
    for (int i = 0; i < TIME_DIGITS; i++) {
        prv_fill_backing(ctx, s_digits[i], GPoint(left + i * slot.w, top));
    }

    // The layer covers the whole display, so its points are those of the frame.
    GBitmap *frame = graphics_capture_frame_buffer(ctx);
    if (!frame) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Could not get the frame buffer");
        return;
    }

    prv_draw_shadow(frame, top - 1, -1, slot.h / SHADOW_ABOVE_DIVISOR);
    prv_draw_shadow(frame, top + slot.h, 1, slot.h / SHADOW_BELOW_DIVISOR);

    uint32_t random = s_seed;
    for (int i = 0; i < TIME_DIGITS; i++) {
        prv_draw_digit(frame, s_digits[i], GPoint(left + i * slot.w, top),
                       &random);
    }

    graphics_release_frame_buffer(ctx, frame);
}

static void prv_update_time(const struct tm *time) {
    int hour = time->tm_hour;
    if (!clock_is_24h_style()) {
        hour = hour % 12 ? hour % 12 : 12;
    }
    s_digits[0] = hour / 10;
    s_digits[1] = hour % 10;
    s_digits[2] = time->tm_min / 10;
    s_digits[3] = time->tm_min % 10;

    // Spread the minute over all the bits. The generator can not start from
    // zero.
    s_seed = ((uint32_t)time_start_of_today() / SECONDS_PER_MINUTE +
              time->tm_hour * MINUTES_PER_HOUR + time->tm_min) *
                 2654435761u |
             1;
    layer_mark_dirty(s_time_layer);
}

static void prv_tick_handler(struct tm *tick_time, TimeUnits units_changed) {
    prv_update_time(tick_time);
}

// aplite has no Quick View, and its SDK drops the subscription that uses this.
__attribute__((unused)) static void prv_unobstructed_change(
    AnimationProgress progress, void *context) {
    layer_mark_dirty(s_time_layer);
}

static void prv_inbox_received(DictionaryIterator *iterator, void *context) {
    const Tuple *tuple = dict_find(iterator, MESSAGE_KEY_STYLE);
    if (!tuple) {
        return;
    }

    // Clay sends the value of a radio button as text.
    const int style = tuple->type == TUPLE_CSTRING ? atoi(tuple->value->cstring)
                                                   : (int)tuple->value->int32;
    if (style < 0 || style >= STYLE_COUNT) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Unknown style %d", style);
        return;
    }

    APP_LOG(APP_LOG_LEVEL_INFO, "Style set to %d", style);
    persist_write_int(PERSIST_KEY_STYLE, style);
    if ((Style)style != s_style) {
        s_style = (Style)style;
        prv_load_style();
        layer_mark_dirty(s_time_layer);
    }
}

static void prv_inbox_dropped(AppMessageResult reason, void *context) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Settings message dropped: %d", reason);
}

static void prv_load_settings(void) {
    if (persist_exists(PERSIST_KEY_STYLE)) {
        const int style = persist_read_int(PERSIST_KEY_STYLE);
        if (style >= 0 && style < STYLE_COUNT) {
            s_style = (Style)style;
        }
    }
}

static void prv_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);

    s_time_layer = layer_create(layer_get_bounds(window_layer));
    layer_set_update_proc(s_time_layer, prv_time_layer_update);
    layer_add_child(window_layer, s_time_layer);
    prv_load_style();

    const time_t now = time(NULL);
    prv_update_time(localtime(&now));

    tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_handler);
    unobstructed_area_service_subscribe(
        (UnobstructedAreaHandlers){
            .change = prv_unobstructed_change,
        },
        NULL);
}

static void prv_window_unload(Window *window) {
    unobstructed_area_service_unsubscribe();
    tick_timer_service_unsubscribe();
    layer_destroy(s_time_layer);
    prv_unload_style();
}

static void prv_init(void) {
    prv_load_settings();

    s_window = window_create();
    window_set_background_color(
        s_window, PBL_IF_COLOR_ELSE(GColorDarkCandyAppleRed, GColorLightGray));
    window_set_window_handlers(s_window, (WindowHandlers){
                                             .load   = prv_window_load,
                                             .unload = prv_window_unload,
                                         });
    const bool animated = true;
    window_stack_push(s_window, animated);

    app_message_register_inbox_received(prv_inbox_received);
    app_message_register_inbox_dropped(prv_inbox_dropped);
    const int inbox_size  = 128;
    const int outbox_size = 64;
    app_message_open(inbox_size, outbox_size);
}

static void prv_deinit(void) {
    window_destroy(s_window);
}

int main(void) {
    prv_init();
    app_event_loop();
    prv_deinit();
}
