// The watchface itself. Start reading here. The other files:
//
//   characters.c  reads the character data and draws single characters
//   labels.c      the small text and icons
//   sky.c         everything above the band
//   forecast.c    everything below the band
//   weather.c     keeps the weather that the phone sent
//   astronomy.c   keeps what the phone sent about the sun and the moon
//
// Each .c file has a .h file that lists what the other files may use from it.
// The code in src/pkjs runs on the phone, not on the watch.
//
// How it runs: main(), at the bottom, sets things up and then waits. From there
// on Pebble calls our functions when something happens: a new minute, a message
// from the phone, or the display needs to be drawn. We never draw right away.
// layer_mark_dirty() says that the picture is out of date, and soon after that
// Pebble calls prv_time_layer_update(), which draws all of it again.
//
// Some C to know:
//
//   #define A 4     writes 4 wherever the code says A
//   static          only this file can use it. Such names start with prv_ for
//                   functions and s_ for variables, which keep their value for
//                   as long as the app runs.
//   const           does not change after this
//   int, uint8_t    whole numbers. uint8_t has 8 bits and no minus: 0 to 255.
//                   int16_t has 16 bits and may be negative.
//   7 / 2 is 3      whole numbers drop the fraction, so multiply before you
//                   divide
//   7 % 2 is 1      the remainder
//   a ? b : c       b if a is true, otherwise c
//   Type *p         a pointer: p holds the place in memory where a Type is
//   &x              the place of x, to let a function read or change x itself
//   *p, p->name     what is at that place, and one field of it
//   p[2], p + 2     the third item from p, and the place of that item
//   NULL            points to nothing. "if (!p)" checks for that.
//
// Points are x, y from the top left of the display, so a larger y is lower.

#include <pebble.h>

#include "astronomy.h"
#include "characters.h"
#include "forecast.h"
#include "labels.h"
#include "sky.h"
#include "weather.h"

#define TIME_DIGITS 4

// The band's shadow is this part of the height of the band. Most of it falls
// below the band, as if the light comes from above.
#define SHADOW_ABOVE_DIVISOR 24
#define SHADOW_BELOW_DIVISOR 8

// Values that have to survive a restart are saved on the watch under a number.
// Each needs its own: weather.c uses 2 and astronomy.c 3.
#define PERSIST_KEY_STYLE 1

// An enum gives names to numbers. STYLE_COUNT comes last, so it is how many
// styles there are. A new style also has to go in STYLE_RESOURCES below, the
// resources in package.json, STYLES in src/pkjs/settings.js, and STYLES in
// tools/make_digits.py, which draws it. Then run the scripts as in README.md.
// The values match the order of STYLES in src/pkjs/settings.js.
typedef enum {
    STYLE_MOSAIC   = 0,
    STYLE_EXTRUDED = 1,
    STYLE_PACKED   = 2,
    STYLE_STACKED  = 3,
    STYLE_COUNT,
} Style;

// A style is a data file that says where the characters of each digit go, and
// which characters may go in each place. characters.h reads it.
// The build makes the RESOURCE_ID_ names from the list in package.json.
static const uint32_t STYLE_RESOURCES[STYLE_COUNT] = {
    [STYLE_MOSAIC]   = RESOURCE_ID_DIGITS_MOSAIC,
    [STYLE_EXTRUDED] = RESOURCE_ID_DIGITS_EXTRUDED,
    [STYLE_PACKED]   = RESOURCE_ID_DIGITS_PACKED,
    [STYLE_STACKED]  = RESOURCE_ID_DIGITS_STACKED,
};

// What the watchface remembers: its window, the one layer that everything is
// drawn in, the data of the style, and the four digits of the time.
static Window  *s_window;
static Layer   *s_time_layer;
static uint8_t *s_data;
static Style    s_style = STYLE_PACKED;
static int      s_digits[TIME_DIGITS];
// Decides which characters are picked. It changes with the minute, so drawing
// the same minute again gives the same picture.
static uint32_t s_seed;

static bool prv_is_style(int value) {
    return value >= 0 && value < STYLE_COUNT;
}

// characters_load() takes memory for the data, and nothing gives that back
// until free() is called.
static void prv_unload_style(void) {
    free(s_data);
    s_data = NULL;
}

static void prv_load_style(void) {
    prv_unload_style();
    s_data = characters_load(STYLE_RESOURCES[s_style]);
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
    const int levels = 16;

    // The level goes down with each row. A pixel gets the color if its place in
    // the pattern has a number below the level.
    for (int i = 0; i < height; i++) {
        const int                y     = start + i * step;
        const int                level = levels * (height - i) / height;
        const GBitmapDataRowInfo row   = characters_frame_row(frame, y);
        // The pixels that this row has. On the round display that is fewer near
        // the top and the bottom.
        for (int x = row.min_x; x <= row.max_x; x++) {
            if (THRESHOLDS[y % 4][x % 4] < level) {
                // Drawing by hand: this pixel gets the color. "argb" is the
                // color as a single byte, which is what the frame buffer holds.
                row.data[x] = GColorBulgarianRose.argb;
            }
        }
    }
}

// Fills the shape of a digit, a little larger than its characters. What shows
// around them is the outline of the digit.
static void prv_fill_backing(GContext *ctx, int digit, GPoint origin) {
    // The first byte is the number of rectangles. Then come four bytes for
    // each: x, y, width and height. "rect += 4" goes on to the next one.
    const uint8_t *backing = characters_backing(s_data, digit);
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

// Draws one of the layouts of a digit, with a random pick for each character.
static void prv_draw_digit(GBitmap *frame, int digit, GPoint origin,
                           uint32_t *random) {
    // As above, but with three bytes for each character: x, y and the number of
    // the set to pick from. "random" is a pointer, so that each pick changes
    // the number of the caller and the next pick is another one.
    const int      choice = characters_random(random) % LAYOUTS_PER_DIGIT;
    const uint8_t *layout = characters_layout(s_data, digit, choice);
    const int      count  = layout[0];
    const uint8_t *entry  = layout + 1;

    for (int i = 0; i < count; i++, entry += 3) {
        // Pick one character from the set and draw it at its place in the slot.
        // set[0] says how: white, gray, or white with an outline.
        const uint8_t *set = characters_set(s_data, entry[2]);
        characters_draw_glyph_with_ink(
            frame, characters_pick(s_data, set, random),
            GPoint(origin.x + entry[0], origin.y + entry[1]), (Ink)set[0]);
    }
}

// Draws the weather in what the band leaves free above it.
static void prv_draw_sky(GContext *ctx, GRect area, time_t now) {
    // The frame buffer is the picture in memory, with a byte for each pixel.
    // Having it lets us set the pixels ourselves. The graphics_ functions do
    // nothing until it is released again.
    GBitmap *frame = graphics_capture_frame_buffer(ctx);
    if (!frame) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Could not get the frame buffer");
        return;
    }
    sky_draw(frame, area, now, s_seed);
    graphics_release_frame_buffer(ctx, frame);
}

// Draws the whole watchface. What comes later covers what came before. "ctx" is
// what the graphics_ functions draw with, and remembers the color to use.
//
// There are two ways to draw, and this uses both:
//
//   graphics_fill_rect(ctx, ...)   ask Pebble to draw, here a rectangle
//   row.data[x] = color.argb       set a single pixel in the frame buffer
//
// All characters are drawn in the second way, by characters.c.
static void prv_time_layer_update(Layer *layer, GContext *ctx) {
    if (!s_data) {
        return;
    }

    // First work out where everything goes. A slot is the room for one digit,
    // and the band is as high as a slot. "visible" is where Quick View starts,
    // or the bottom of the display.
    // The layer covers the whole display, so its points are those of the frame.
    const GSize  size         = layer_get_bounds(layer).size;
    const GRect  unobstructed = layer_get_unobstructed_bounds(layer);
    const int    visible      = unobstructed.origin.y + unobstructed.size.h;
    const GSize  slot         = characters_slot_size(s_data);
    const int    left         = (size.w - slot.w * TIME_DIGITS) / 2;
    const time_t now          = time(NULL);
    // The band is in the middle, but makes way for Timeline Quick View. It goes
    // up no further than it has to: a round display gets narrower there, and
    // the sky needs the room.
    const int middle = (size.h - slot.h) / 2;
    const int lowest = visible - slot.h;
    const int top    = middle < lowest ? middle : lowest;

    // 1. The sky, from the top of the display down to the shadow.
    const int shadow_above = slot.h / SHADOW_ABOVE_DIVISOR;
    prv_draw_sky(ctx, GRect(0, 0, size.w, top - shadow_above), now);

    // 2. The band, a filled rectangle.
    // The band runs from one edge of the display to the other.
    // To change its color, change GColorRed.
    graphics_context_set_fill_color(ctx, GColorRed);
    graphics_fill_rect(ctx, GRect(0, top, size.w, slot.h), 0, GCornerNone);

    // 3. The black shapes of the digits, each a slot further to the right. The
    // fill color stays black until it is set again.
    graphics_context_set_fill_color(ctx, GColorBlack);
    for (int i = 0; i < TIME_DIGITS; i++) {
        prv_fill_backing(ctx, s_digits[i], GPoint(left + i * slot.w, top));
    }

    // From here on we set the pixels ourselves, which takes the frame buffer.
    GBitmap *frame = graphics_capture_frame_buffer(ctx);
    if (!frame) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Could not get the frame buffer");
        return;
    }

    // 4. The shadows: up from the row above the band, down from the row below.
    prv_draw_shadow(frame, top - 1, -1, shadow_above);
    const int shadow_below = slot.h / SHADOW_BELOW_DIVISOR;
    prv_draw_shadow(frame, top + slot.h, 1, shadow_below);

    // 5. The forecast.
    // The forecast gets what is left, which is nothing next to Quick View.
    const int below = top + slot.h + shadow_below;
    forecast_draw(frame, GRect(0, below, size.w, visible - below), now);

    // 6. The characters of the digits, on top of their black shapes.
    uint32_t random = s_seed;
    for (int i = 0; i < TIME_DIGITS; i++) {
        prv_draw_digit(frame, s_digits[i], GPoint(left + i * slot.w, top),
                       &random);
    }

    // Give the frame buffer back, so that Pebble can use it again.
    graphics_release_frame_buffer(ctx, frame);
}

// Takes the time apart into the four digits, and asks for a new picture.
static void prv_update_time(const struct tm *time) {
    int hour = time->tm_hour;
    if (!clock_is_24h_style()) {
        // 13 becomes 1, and both 0 and 12 become 12.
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

// The handlers: Pebble calls these when something happens. prv_window_load()
// and prv_init() tell it which one to call for what.

// Every minute.
static void prv_tick_handler(struct tm *tick_time, TimeUnits units_changed) {
    prv_update_time(tick_time);
}

// While Timeline Quick View slides in or out.
static void prv_unobstructed_change(AnimationProgress progress, void *context) {
    layer_mark_dirty(s_time_layer);
}

// When the backlight turns on or off.
static void prv_backlight_handler(bool on) {
    if (on) {
        sky_animate();
    }
}

// The phone sent a style, because it was chosen on the settings page. A tuple
// is one value of a message, with its key and its type.
static void prv_receive_style(const Tuple *tuple) {
    const int style = (int)tuple->value->int32;
    if (!prv_is_style(style)) {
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

// A message from the phone: a list of values, each under a key. The build makes
// the MESSAGE_KEY_ names from messageKeys in package.json. dict_find() gives
// NULL if the message has no value for a key.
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
    if (astronomy_receive(iterator)) {
        layer_mark_dirty(s_time_layer);
    }
}

static void prv_inbox_dropped(AppMessageResult reason, void *context) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Message dropped: %d", reason);
}

// The style that was saved last. Without one it stays what s_style starts as.
static void prv_load_settings(void) {
    if (persist_exists(PERSIST_KEY_STYLE)) {
        const int style = persist_read_int(PERSIST_KEY_STYLE);
        if (prv_is_style(style)) {
            s_style = (Style)style;
        }
    }
}

// Pebble calls this when the window opens. It makes what the window needs, and
// says which events we want to hear about.
static void prv_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);

    s_time_layer = layer_create(layer_get_bounds(window_layer));
    layer_set_update_proc(s_time_layer, prv_time_layer_update);
    layer_add_child(window_layer, s_time_layer);
    prv_load_style();
    sky_init(s_time_layer);
    labels_init();

    const time_t now = time(NULL);
    prv_update_time(localtime(&now));

    tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_handler);
    // "(Type){.name = value}" makes a struct, a group of named values, on the
    // spot. The fields that are not named are 0 or NULL.
    unobstructed_area_service_subscribe(
        (UnobstructedAreaHandlers){
            .change = prv_unobstructed_change,
        },
        NULL);
    backlight_service_subscribe(prv_backlight_handler);
}

// The opposite, when the window closes. Whatever load makes or subscribes to
// has to be undone here.
static void prv_window_unload(Window *window) {
    backlight_service_unsubscribe();
    unobstructed_area_service_unsubscribe();
    tick_timer_service_unsubscribe();
    sky_deinit();
    labels_deinit();
    layer_destroy(s_time_layer);
    prv_unload_style();
}

static void prv_init(void) {
    prv_load_settings();
    weather_init();
    astronomy_init();

    s_window = window_create();
    // The color behind everything else.
    window_set_background_color(s_window, GColorDarkCandyAppleRed);
    window_set_window_handlers(s_window, (WindowHandlers){
                                             .load   = prv_window_load,
                                             .unload = prv_window_unload,
                                         });
    const bool animated = true;
    window_stack_push(s_window, animated);

    app_message_register_inbox_received(prv_inbox_received);
    app_message_register_inbox_dropped(prv_inbox_dropped);
    // The largest messages that fit, in bytes. A message from the phone that
    // is larger is dropped, so raise this when it has to send more.
    const int inbox_size  = 256;
    const int outbox_size = 64;
    app_message_open(inbox_size, outbox_size);
}

static void prv_deinit(void) {
    window_destroy(s_window);
}

// The app starts here. app_event_loop() waits for events and calls the
// handlers, and only returns when the app closes.
int main(void) {
    prv_init();
    app_event_loop();
    prv_deinit();
}
