// Draws what is below the band. There are no titles: where something is tells
// what it is.
//
//     moonrise          moonset       the moon: it rises on the left, in the
//              ASCENDANT              east, and sets on the right
//     day ruler      hour ruler       the longer time first
//
// A moonrise or moonset is white if it is today, and pink if it is tomorrow.
//
// PBL_IF_ROUND_ELSE(a, b) is a on the round watch (gabbro) and b on the other
// (emery).

#include "almanac.h"

#include "astrology.h"
#include "astronomy.h"
#include "labels.h"

// Sizes and gaps in pixels. These are the ones to change to move things around.
// COLUMN_WIDTH is how far the middle of the left side is from that of the
// right. A round display gets narrower downwards, so there everything stands
// closer. The longest names, such as "MERCURY", have to stay clear of the edge.
#define COLUMN_WIDTH PBL_IF_ROUND_ELSE(70, 100)
#define LINE_GAP PBL_IF_ROUND_ELSE(3, 6)

// The text may start a little way into the shadow of the band, where it has
// almost faded out.
#define SHADOW_OVERLAP 3

// What is drawn for something that is not known.
#define UNKNOWN "-"

// Whether two times are on the same day of the calendar, where the watch is.
static bool prv_is_same_day(time_t a, time_t b) {
    // localtime() uses the same memory each time, so the * copies what is in it
    // before the next call. tm_yday counts the days of the year.
    const struct tm day_a = *localtime(&a);
    const struct tm day_b = *localtime(&b);
    return day_a.tm_year == day_b.tm_year && day_a.tm_yday == day_b.tm_yday;
}

static bool prv_is_tomorrow(time_t time, time_t now) {
    // A day after noon is always tomorrow. A day after now may not be, as a day
    // in which the clocks change is an hour shorter or longer.
    const int    hour = localtime(&now)->tm_hour;
    const time_t noon = now + (12 - hour) * SECONDS_PER_HOUR;
    return prv_is_same_day(time, noon + SECONDS_PER_DAY);
}

// Draws text with the middle of its top at a point. NULL is not known.
static void prv_draw_centered(GBitmap *frame, const char *text, LabelSize size,
                              GPoint top, GColor color) {
    if (!text) {
        text = UNKNOWN;
    }
    const int  left     = top.x - labels_text_size(text, size).w / 2;
    const bool outlined = false;
    labels_draw_text(frame, text, size, GPoint(left, top.y), color, outlined);
}

// Draws when the moon rises or sets.
static void prv_draw_time(GBitmap *frame, time_t time, time_t now, GPoint top) {
    // Some days have no moonrise or no moonset, and near the poles there can be
    // none for weeks. A time that is not known is 0, which is in 1970.
    const bool is_today = prv_is_same_day(time, now);
    if (!is_today && !prv_is_tomorrow(time, now)) {
        prv_draw_centered(frame, NULL, LABEL_SMALL, top, GColorMelon);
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
    prv_draw_centered(frame, text, LABEL_SMALL, top,
                      is_today ? GColorWhite : GColorMelon);
}

void almanac_draw(GBitmap *frame, GRect area, time_t now) {
    // Three lines, of which the one in the middle is larger.
    const int small  = labels_text_size("0", LABEL_SMALL).h;
    const int large  = labels_text_size("0", LABEL_LARGE).h;
    const int height = small + LINE_GAP + large + LINE_GAP + small;
    const int room   = area.size.h + SHADOW_OVERLAP;
    if (small == 0 || room < height) {
        return;
    }

    // The round display is wider at the top of the area.
    const int top    = area.origin.y - SHADOW_OVERLAP +
                       PBL_IF_ROUND_ELSE(0, (room - height) / 2);
    const int middle = top + small + LINE_GAP;
    const int bottom = middle + large + LINE_GAP;
    const int center = area.origin.x + area.size.w / 2;
    const int left   = center - COLUMN_WIDTH / 2;
    const int right  = center + COLUMN_WIDTH / 2;

    prv_draw_time(frame, astronomy_moonrise(), now, GPoint(left, top));
    prv_draw_time(frame, astronomy_moonset(), now, GPoint(right, top));
    prv_draw_centered(frame, astrology_ascendant(now), LABEL_LARGE,
                      GPoint(center, middle), GColorWhite);
    prv_draw_centered(frame, astrology_day_ruler(now), LABEL_SMALL,
                      GPoint(left, bottom), GColorMelon);
    prv_draw_centered(frame, astrology_hour_ruler(now), LABEL_SMALL,
                      GPoint(right, bottom), GColorMelon);
}
