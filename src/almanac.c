// Draws what is below the band: a column for when the moon rises, and one for
// when it sets.
//
// PBL_IF_ROUND_ELSE(a, b) is a on the round watch (gabbro) and b on the other
// (emery).

#include "almanac.h"

#include "astronomy.h"
#include "labels.h"

#define COLUMNS 2

// On a round display the columns and the lines stand closer, since it gets
// narrower downwards. "TOMORROW" in the last line has to stay clear of the
// edge.
#define ROUND_COLUMN_WIDTH 74

// Each column has a title, a time and a day. The gap between them is in pixels.
#define LINES 3
#define LINE_GAP PBL_IF_ROUND_ELSE(2, 4)

// The text may start a little way into the shadow of the band, where it has
// almost faded out.
#define SHADOW_OVERLAP 3

// Whether two times are on the same day of the calendar, where the watch is.
static bool prv_is_same_day(time_t a, time_t b) {
    // localtime() uses the same memory each time, so the * copies what is in it
    // before the next call. tm_yday counts the days of the year.
    const struct tm day_a = *localtime(&a);
    const struct tm day_b = *localtime(&b);
    return day_a.tm_year == day_b.tm_year && day_a.tm_yday == day_b.tm_yday;
}

// The name of the day that a time is on, or NULL if it is neither today nor
// tomorrow.
static const char *prv_day_name(time_t time, time_t now) {
    if (prv_is_same_day(time, now)) {
        return "TODAY";
    }
    // A day after noon is always tomorrow. A day after now may not be, as a day
    // in which the clocks change is an hour shorter or longer.
    const int    hour = localtime(&now)->tm_hour;
    const time_t noon = now + (12 - hour) * SECONDS_PER_HOUR;
    return prv_is_same_day(time, noon + SECONDS_PER_DAY) ? "TOMORROW" : NULL;
}

// Draws a line of text with its middle at the center.
static void prv_draw_centered(GBitmap *frame, const char *text, int center,
                              int top, GColor color) {
    const int  left     = center - labels_text_size(text).w / 2;
    const bool outlined = false;
    labels_draw_text(frame, text, GPoint(left, top), color, outlined);
}

// A column: the title, and below it the time and the day. "line" is how far it
// is from the top of one line to that of the next.
static void prv_draw_column(GBitmap *frame, const char *title, time_t time,
                            time_t now, int center, int top, int line) {
    prv_draw_centered(frame, title, center, top, GColorMelon);

    // Some days have no moonrise or no moonset, and near the poles there can be
    // none for weeks. A time that is not known is 0, which is in 1970.
    const char *day = prv_day_name(time, now);
    if (!day) {
        prv_draw_centered(frame, "-", center, top + line, GColorWhite);
        return;
    }

    // The moon can rise and set at any hour, so on a 12 hour clock the time
    // needs AM or PM. In C the caller makes the room for the text, here 12
    // characters, and passes its size, so that strftime() can not write past
    // the end.
    const struct tm *local  = localtime(&time);
    const char      *format = clock_is_24h_style()  ? "%H:%M"
                              : local->tm_hour < 12 ? "%I:%M AM"
                                                    : "%I:%M PM";
    char             text[12];
    strftime(text, sizeof(text), format, local);
    prv_draw_centered(frame, text, center, top + line, GColorWhite);
    prv_draw_centered(frame, day, center, top + 2 * line, GColorMelon);
}

void almanac_draw(GBitmap *frame, GRect area, time_t now) {
    // The top of the first line and the middle of the display decide the rest.
    const int text_height = labels_text_size("0").h;
    const int line        = text_height + LINE_GAP;
    const int height      = LINES * line - LINE_GAP;
    const int room        = area.size.h + SHADOW_OVERLAP;
    if (text_height == 0 || room < height) {
        return;
    }

    // The round display is wider at the top of the area.
    const int top = area.origin.y - SHADOW_OVERLAP +
                    PBL_IF_ROUND_ELSE(0, (room - height) / 2);
    const int column_width =
        PBL_IF_ROUND_ELSE(ROUND_COLUMN_WIDTH, area.size.w / COLUMNS);
    const int center = area.origin.x + area.size.w / 2;
    const int left   = center - column_width / 2;
    prv_draw_column(frame, "MOONRISE", astronomy_moonrise(), now, left, top,
                    line);
    prv_draw_column(frame, "MOONSET", astronomy_moonset(), now,
                    left + column_width, top, line);
}
