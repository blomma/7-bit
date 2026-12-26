// Draws what is below the band: a column for today and one for tomorrow, and a
// line with sunrise and sunset under them.
//
// PBL_IF_ROUND_ELSE(a, b) is a on the round watch (gabbro) and b on the other
// (emery).

#include "forecast.h"

#include "astronomy.h"
#include "labels.h"
#include "weather.h"

#define COLUMNS 2

// On a round display the columns stand closer, since it gets narrower
// downwards.
#define ROUND_COLUMN_WIDTH 89

// Sizes and gaps in pixels. These are the ones to change to move things around.
#define LINES 3
#define LINE_GAP 4
#define ICON_GAP PBL_IF_ROUND_ELSE(3, 5)
#define DEGREES_GAP 4

// The text may start a little way into the shadow of the band, where it has
// almost faded out.
#define SHADOW_OVERLAP 3

// The watch could give these in its own language, but the font only has the
// letters of English.
static const char *const WEEKDAYS[] = {"SUN", "MON", "TUE", "WED",
                                       "THU", "FRI", "SAT"};

// Where something has to start on the left to have its middle at the center.
static int prv_center(int center, int width) {
    return center - width / 2;
}

// Writes the degrees as text. In C the caller makes the room for the text, as
// in "char high[8]", and passes its size, so that snprintf() can not write past
// the end. In its format %d stands for a number and %% for a percent sign.
static void prv_format_degrees(char *text, size_t size, int16_t degrees) {
    if (degrees == DEGREES_UNKNOWN) {
        snprintf(text, size, "-");
    } else {
        snprintf(text, size, "%d" DEGREE_SIGN, degrees);
    }
}

// The weekday with the chance of rain, and below it an icon of the weather with
// the high and the low.
static void prv_draw_day(GBitmap *frame, const Day *day, int center, int top) {
    const char *weekday = WEEKDAYS[localtime(&day->noon)->tm_wday];
    char        rain[8] = "";
    if (day->rain != RAIN_UNKNOWN) {
        snprintf(rain, sizeof(rain), " %d%%", day->rain);
    }
    // The first line: measure both texts, center them as if they were one, and
    // draw the rain where the weekday ends. The "false" is for no outline.
    const GSize weekday_size = labels_text_size(weekday);
    const GSize rain_size    = labels_text_size(rain);
    const int   left         = prv_center(center, weekday_size.w + rain_size.w);
    labels_draw_text(frame, weekday, GPoint(left, top), GColorWhite, false);
    labels_draw_text(frame, rain, GPoint(left + weekday_size.w, top),
                     GColorMelon, false);

    // The second line. Everything in it is measured first, as that is what it
    // takes to center it.
    char high[8];
    char low[8];
    prv_format_degrees(high, sizeof(high), day->high);
    prv_format_degrees(low, sizeof(low), day->low);
    const GSize icon_size = LABELS_CONDITION_SIZE;
    const GSize high_size = labels_text_size(high);
    const GSize low_size  = labels_text_size(low);
    const int   icon_left =
        prv_center(center, icon_size.w + ICON_GAP + high_size.w + DEGREES_GAP +
                               low_size.w);
    // From left to right: each one starts where the one before it ends, and a
    // gap after that.
    const int high_left = icon_left + icon_size.w + ICON_GAP;
    const int low_left  = high_left + high_size.w + DEGREES_GAP;
    const int text_top  = top + weekday_size.h + LINE_GAP;
    // The icon and the text differ in height. Half of the difference puts their
    // middles at the same height.
    labels_draw_condition(
        frame, day->condition,
        GPoint(icon_left, text_top + (high_size.h - icon_size.h) / 2));
    labels_draw_text(frame, high, GPoint(high_left, text_top), GColorWhite,
                     false);
    labels_draw_text(frame, low, GPoint(low_left, text_top), GColorMelon,
                     false);
}

static void prv_format_time(char *text, size_t size, time_t time) {
    strftime(text, size, clock_is_24h_style() ? "%H:%M" : "%I:%M",
             localtime(&time));
}

static void prv_draw_sun_times(GBitmap *frame, time_t sunrise, time_t sunset,
                               int center, int top) {
    char rise[8];
    char set[8];
    prv_format_time(rise, sizeof(rise), sunrise);
    prv_format_time(set, sizeof(set), sunset);

    const GSize icon_size = LABELS_SUN_SIZE;
    const GSize rise_size = labels_text_size(rise);
    const int   icon_top  = top + (rise_size.h - icon_size.h) / 2;
    const int   text_left = icon_size.w + ICON_GAP;
    const int   half_gap  = 5;

    // Sunrise goes to the left of the center and sunset to the right, each with
    // its icon in front of the time.
    const int rise_left = center - half_gap - text_left - rise_size.w;
    labels_draw_sunrise(frame, GPoint(rise_left, icon_top));
    labels_draw_text(frame, rise, GPoint(rise_left + text_left, top),
                     GColorWhite, false);

    const int set_left = center + half_gap;
    labels_draw_sunset(frame, GPoint(set_left, icon_top));
    labels_draw_text(frame, set, GPoint(set_left + text_left, top), GColorWhite,
                     false);
}

void forecast_draw(GBitmap *frame, GRect area, time_t now) {
    // The top of the first line and the middle of the display decide the rest.
    const int line   = labels_text_size("0").h;
    const int height = LINES * line + (LINES - 1) * LINE_GAP;
    const int room   = area.size.h + SHADOW_OVERLAP;
    if (line == 0 || room < height) {
        return;
    }

    const int center = area.origin.x + area.size.w / 2;
    // The round display is wider at the top of the area.
    const int top = area.origin.y - SHADOW_OVERLAP +
                    PBL_IF_ROUND_ELSE(0, (room - height) / 2);
    const int column_width =
        PBL_IF_ROUND_ELSE(ROUND_COLUMN_WIDTH, area.size.w / COLUMNS);
    const int first = center - (COLUMNS - 1) * column_width / 2;
    for (int i = 0; i < COLUMNS; i++) {
        // weather_day() fills in the day, and is false if there is no forecast.
        Day day;
        if (weather_day(now, i, &day)) {
            prv_draw_day(frame, &day, first + i * column_width, top);
        }
    }

    time_t sunrise;
    time_t sunset;
    if (astronomy_sun_times(now, &sunrise, &sunset)) {
        prv_draw_sun_times(frame, sunrise, sunset, center,
                           top + (LINES - 1) * (line + LINE_GAP));
    }
}
