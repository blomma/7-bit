#include <pebble.h>

#include "characters.h"
#include "forecast.h"
#include "labels.h"
#include "sky.h"
#include "weather.h"

#define TIME_DIGITS 4

// A style is a data file that says where the characters of each digit go, and
// which characters may go in each place. characters.h reads it.
#define LAYOUTS_PER_DIGIT 2
#define ENTRIES_PER_DIGIT (1 + LAYOUTS_PER_DIGIT)

// The band's shadow is this part of the height of the band. Most of it falls
// below the band, as if the light comes from above.
#define SHADOW_ABOVE_DIVISOR 24
#define SHADOW_BELOW_DIVISOR 8

// How long the sky moves when the backlight turns on.
#define SKY_ANIMATION_MS 2000

#define PERSIST_KEY_STYLE 1

// The values match the order of STYLES in src/pkjs/settings.js.
typedef enum {
    STYLE_MOSAIC   = 0,
    STYLE_EXTRUDED = 1,
    STYLE_PACKED   = 2,
    STYLE_STACKED  = 3,
    STYLE_COUNT,
} Style;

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
// Set while the sky moves.
static Animation *s_sky_animation;
// Where the sky was before it started to move, and where it is now.
static int32_t s_sky_start;
static int32_t s_sky_motion;

static void prv_unload_style(void) {
    free(s_data);
    s_data = NULL;
}

static void prv_load_style(void) {
    prv_unload_style();
    s_data = characters_load(STYLE_RESOURCES[s_style]);
}

// The entries of a digit: its backing, then its layouts.
static const uint8_t *prv_digit_data(int digit, int entry) {
    return characters_entry(
        s_data, s_data[2] + s_data[3] + digit * ENTRIES_PER_DIGIT + entry);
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
    const int levels       = 16;
    const int frame_height = gbitmap_get_bounds(frame).size.h;

    for (int i = 0; i < height; i++) {
        const int y = start + i * step;
        if (y < 0 || y >= frame_height) {
            return;
        }
        const int                level = levels * (height - i) / height;
        const GBitmapDataRowInfo row   = gbitmap_get_data_row_info(frame, y);
        for (int x = row.min_x; x <= row.max_x; x++) {
            if (THRESHOLDS[y % 4][x % 4] < level) {
                row.data[x] = GColorBulgarianRose.argb;
            }
        }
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
    const int      choice      = characters_random(random) % LAYOUTS_PER_DIGIT;
    const uint8_t *layout      = prv_digit_data(digit, 1 + choice);
    const int      count       = layout[0];
    const uint8_t *entry       = layout + 1;

    for (int i = 0; i < count; i++, entry += 3) {
        const uint8_t *set = characters_entry(s_data, glyph_count + entry[2]);
        characters_draw_glyph_with_ink(
            frame, characters_pick(s_data, set, random),
            GPoint(origin.x + entry[0], origin.y + entry[1]), (Ink)set[0]);
    }
}

// Draws the weather in what the band leaves free above it.
static void prv_draw_sky(GContext *ctx, GRect area) {
    GBitmap *frame = graphics_capture_frame_buffer(ctx);
    if (!frame) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Could not get the frame buffer");
        return;
    }
    const time_t now = time(NULL);
    const Sky    sky = {
           .condition   = weather_condition(now),
           .temperature = weather_temperature(now),
           .feels_like  = weather_feels_like(now),
           .is_night    = weather_is_night(now),
           .moon_angle  = weather_moon_angle(now),
           .seed        = s_seed,
           .motion      = s_sky_motion,
    };
    sky_draw(frame, area, &sky);
    graphics_release_frame_buffer(ctx, frame);
}

static void prv_time_layer_update(Layer *layer, GContext *ctx) {
    if (!s_data) {
        return;
    }

    const GRect bounds       = layer_get_bounds(layer);
    const GRect unobstructed = layer_get_unobstructed_bounds(layer);
    const GSize slot         = characters_slot_size(s_data);
    const int   left =
        bounds.origin.x + (bounds.size.w - slot.w * TIME_DIGITS) / 2;
    // The band is in the middle, but makes way for Timeline Quick View. It goes
    // up no further than it has to: a round display gets narrower there, and
    // the sky needs the room.
    const int middle = bounds.origin.y + (bounds.size.h - slot.h) / 2;
    const int lowest = unobstructed.origin.y + unobstructed.size.h - slot.h;
    const int top    = middle < lowest ? middle : lowest;

    const int shadow_above = slot.h / SHADOW_ABOVE_DIVISOR;
    prv_draw_sky(ctx, GRect(bounds.origin.x, bounds.origin.y, bounds.size.w,
                            top - shadow_above - bounds.origin.y));

    // The band runs from one edge of the display to the other.
    graphics_context_set_fill_color(ctx, GColorRed);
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

    prv_draw_shadow(frame, top - 1, -1, shadow_above);
    const int shadow_below = slot.h / SHADOW_BELOW_DIVISOR;
    prv_draw_shadow(frame, top + slot.h, 1, shadow_below);

    // The forecast gets what is left, which is nothing next to Quick View.
    const int below = top + slot.h + shadow_below;
    forecast_draw(frame,
                  GRect(bounds.origin.x, below, bounds.size.w,
                        unobstructed.origin.y + unobstructed.size.h - below),
                  time(NULL));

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

static void prv_unobstructed_change(AnimationProgress progress,
                                    void             *context) {
    layer_mark_dirty(s_time_layer);
}

static void prv_move_sky(int32_t distance) {
    s_sky_motion = (s_sky_start + distance) % SKY_MOTION_PERIOD;
    layer_mark_dirty(s_time_layer);
}

static void prv_sky_animation_update(Animation              *animation,
                                     const AnimationProgress progress) {
    prv_move_sky((int64_t)SKY_MOTION_RUN * progress / ANIMATION_NORMALIZED_MAX);
}

// Also puts the sky in its place when the animation did not get to its end.
static void prv_sky_animation_stopped(Animation *animation, bool finished,
                                      void *context) {
    prv_move_sky(SKY_MOTION_RUN);
    s_sky_animation = NULL;
}

static void prv_animate_sky(void) {
    if (s_sky_animation) {
        return;
    }
    static const AnimationImplementation IMPLEMENTATION = {
        .update = prv_sky_animation_update,
    };
    s_sky_animation = animation_create();
    if (!s_sky_animation) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Could not create the animation");
        return;
    }
    s_sky_start = s_sky_motion;
    animation_set_implementation(s_sky_animation, &IMPLEMENTATION);
    animation_set_duration(s_sky_animation, SKY_ANIMATION_MS);
    animation_set_curve(s_sky_animation, AnimationCurveEaseInOut);
    animation_set_handlers(s_sky_animation,
                           (AnimationHandlers){
                               .stopped = prv_sky_animation_stopped,
                           },
                           NULL);
    animation_schedule(s_sky_animation);
}

static void prv_backlight_handler(bool on) {
    if (on) {
        prv_animate_sky();
    }
}

static void prv_receive_style(const Tuple *tuple) {
    const int style = (int)tuple->value->int32;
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

// Answers the phone, which asks for the settings to show them.
static void prv_send_settings(void) {
    DictionaryIterator *iterator;
    AppMessageResult    result = app_message_outbox_begin(&iterator);
    if (result == APP_MSG_OK) {
        dict_write_int32(iterator, MESSAGE_KEY_STYLE, s_style);
        result = app_message_outbox_send();
    }
    if (result != APP_MSG_OK) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Could not send the settings: %d", result);
    }
}

static void prv_inbox_received(DictionaryIterator *iterator, void *context) {
    const Tuple *style = dict_find(iterator, MESSAGE_KEY_STYLE);
    if (style) {
        prv_receive_style(style);
    }
    if (dict_find(iterator, MESSAGE_KEY_SYNC_REQUEST)) {
        prv_send_settings();
    }
    if (weather_receive(iterator)) {
        layer_mark_dirty(s_time_layer);
    }
}

static void prv_inbox_dropped(AppMessageResult reason, void *context) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Message dropped: %d", reason);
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
    sky_init();
    labels_init();

    const time_t now = time(NULL);
    prv_update_time(localtime(&now));

    tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_handler);
    unobstructed_area_service_subscribe(
        (UnobstructedAreaHandlers){
            .change = prv_unobstructed_change,
        },
        NULL);
    backlight_service_subscribe(prv_backlight_handler);
}

static void prv_window_unload(Window *window) {
    backlight_service_unsubscribe();
    if (s_sky_animation) {
        animation_unschedule(s_sky_animation);
    }
    unobstructed_area_service_unsubscribe();
    tick_timer_service_unsubscribe();
    layer_destroy(s_time_layer);
    labels_deinit();
    sky_deinit();
    prv_unload_style();
}

static void prv_init(void) {
    prv_load_settings();
    weather_init();

    s_window = window_create();
    window_set_background_color(s_window, GColorDarkCandyAppleRed);
    window_set_window_handlers(s_window, (WindowHandlers){
                                             .load   = prv_window_load,
                                             .unload = prv_window_unload,
                                         });
    const bool animated = true;
    window_stack_push(s_window, animated);

    app_message_register_inbox_received(prv_inbox_received);
    app_message_register_inbox_dropped(prv_inbox_dropped);
    const int inbox_size  = 256;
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
