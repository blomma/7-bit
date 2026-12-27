// Keeps what the phone sent about the ascendant and the planets that rule the
// day and the hour, and works out what they are now for the drawing code.
// src/pkjs/astronomy.js is the other side of this.
//
// A planetary hour is not 60 minutes: the time from sunrise to sunset is
// divided in twelve, and so is the night. So an hour of the day and one of the
// night are two of our hours together.
//
// Times are in seconds since the start of 1970, as time() gives them.

#include "astrology.h"

#include "astronomy.h"

#define PERSIST_KEY_ASTROLOGY 4

// The most signs to keep. A day has 14 at most, the one it starts with
// included. It matches MAX_ASCENDANTS in src/pkjs/astronomy.js.
#define MAX_ASCENDANTS 16

// Without the phone, we go on counting the planetary hours for this long.
#define MAX_HOURS_AGE SECONDS_PER_DAY

#define DAY_AND_NIGHT_HOUR (2 * SECONDS_PER_HOUR)

// These match SIGNS and RULERS in src/pkjs/astronomy.js, which sends the place
// in the list. The first place is for what is not known.
static const char *const SIGNS[] = {
    NULL,        "ARIES",    "TAURUS", "GEMINI",  "CANCER",
    "LEO",       "VIRGO",    "LIBRA",  "SCORPIO", "SAGITTARIUS",
    "CAPRICORN", "AQUARIUS", "PISCES",
};

// The planets rule the hours in this order, over and over.
static const char *const RULERS[] = {
    NULL, "SATURN", "JUPITER", "MARS", "SUN", "VENUS", "MERCURY", "MOON",
};

// How many names a list has, without the first place.
#define SIGN_COUNT ((int)ARRAY_LENGTH(SIGNS) - 1)
#define RULER_COUNT ((int)ARRAY_LENGTH(RULERS) - 1)

// Everything we know. It is saved in one piece. After a change to its size,
// what was saved before is ignored. What is not known is 0.
typedef struct {
    int32_t day_ruler;
    int32_t hour_ruler;
    // The planetary hour that the rulers are for.
    int32_t hour_start;
    int32_t hour_end;
    // The signs that rise in the day after the message, in order, and when each
    // stops doing so. Then the next one starts.
    int32_t ascendant_ends[MAX_ASCENDANTS];
    uint8_t ascendants[MAX_ASCENDANTS];
    int32_t ascendant_count;
} Astrology;

static Astrology s_astrology;

// Two rulers, as places in RULERS.
typedef struct {
    int day;
    int hour;
} Rulers;

// The value for a key, or 0 if the message does not have it or if it is not a
// place in a list of so many names.
static int32_t prv_read_place(DictionaryIterator *iterator, uint32_t key,
                              int count) {
    const Tuple  *tuple = dict_find(iterator, key);
    const int32_t place = tuple ? tuple->value->int32 : 0;
    return place >= 0 && place <= count ? place : 0;
}

static int32_t prv_read_time(DictionaryIterator *iterator, uint32_t key) {
    const Tuple *tuple = dict_find(iterator, key);
    return tuple ? tuple->value->int32 : 0;
}

// Copies the ascendants from a message. They come as two lists of bytes: one
// byte for each sign, and four for each time. That is also how an int32_t is
// kept in memory, so the bytes can be copied as they are.
static void prv_read_ascendants(DictionaryIterator *iterator) {
    const Tuple *signs = dict_find(iterator, MESSAGE_KEY_ASCENDANTS);
    const Tuple *ends  = dict_find(iterator, MESSAGE_KEY_ASCENDANT_ENDS);
    if (!signs || signs->type != TUPLE_BYTE_ARRAY || !ends ||
        ends->type != TUPLE_BYTE_ARRAY) {
        return;
    }
    // Never copy more than there is, or more than there is room for.
    int       count = signs->length;
    const int times = ends->length / (int)sizeof(int32_t);
    count           = count < times ? count : times;
    count           = count < MAX_ASCENDANTS ? count : MAX_ASCENDANTS;
    memcpy(s_astrology.ascendants, signs->value->data, count);
    memcpy(s_astrology.ascendant_ends, ends->value->data,
           count * sizeof(int32_t));
    s_astrology.ascendant_count = count;
}

// Whether two times are at about the same time of day, on any day.
static bool prv_is_near(int32_t a, int32_t b, int32_t margin) {
    // In C the remainder of a negative number is negative, or 0.
    const int32_t apart = abs((int)(a - b)) % SECONDS_PER_DAY;
    return apart < margin || apart > SECONDS_PER_DAY - margin;
}

// The rulers of now. The phone sends those of one planetary hour. From there we
// count on, so that they stay right while the phone is away.
static Rulers prv_rulers(time_t now) {
    const Rulers  unknown = {0, 0};
    Rulers        rulers  = {s_astrology.day_ruler, s_astrology.hour_ruler};
    int32_t       end     = s_astrology.hour_end;
    int32_t       length  = end - s_astrology.hour_start;
    const int32_t sunrise = (int32_t)astronomy_sunrise();
    const int32_t sunset  = (int32_t)astronomy_sunset();
    if (!rulers.day || !rulers.hour || length <= 0 ||
        length >= DAY_AND_NIGHT_HOUR) {
        return unknown;
    }
    if (now >= end && (!sunrise || !sunset || now - end > MAX_HOURS_AGE)) {
        return unknown;
    }

    // Each turn of the loop goes on to the next hour.
    while (now >= end) {
        rulers.hour = rulers.hour % RULER_COUNT + 1;

        // At sunrise and sunset the hours change from long to short, or back.
        // The sun is a few minutes off from day to day, so near is enough.
        const int32_t other   = DAY_AND_NIGHT_HOUR - length;
        const int32_t margin  = (length < other ? length : other) / 2;
        const bool    is_rise = prv_is_near(end, sunrise, margin);
        if (is_rise) {
            // The day starts here. Its ruler is that of its first hour.
            rulers.day = rulers.hour;
        }
        if (is_rise || prv_is_near(end, sunset, margin)) {
            length = other;
        }
        end += length;
    }
    return rulers;
}

void astrology_init(void) {
    // Another version of the app may have saved it in another shape.
    if (persist_get_size(PERSIST_KEY_ASTROLOGY) == (int)sizeof(s_astrology)) {
        persist_read_data(PERSIST_KEY_ASTROLOGY, &s_astrology,
                          sizeof(s_astrology));
    }
}

bool astrology_receive(DictionaryIterator *iterator) {
    // With any of this, the phone always sends the ruler of the day.
    if (!dict_find(iterator, MESSAGE_KEY_DAY_RULER)) {
        return false;
    }
    // What is not named here becomes 0, so there are no ascendants yet.
    s_astrology = (Astrology){
        .day_ruler =
            prv_read_place(iterator, MESSAGE_KEY_DAY_RULER, RULER_COUNT),
        .hour_ruler =
            prv_read_place(iterator, MESSAGE_KEY_HOUR_RULER, RULER_COUNT),
        .hour_start = prv_read_time(iterator, MESSAGE_KEY_HOUR_START),
        .hour_end   = prv_read_time(iterator, MESSAGE_KEY_HOUR_END),
    };
    prv_read_ascendants(iterator);
    persist_write_data(PERSIST_KEY_ASTROLOGY, &s_astrology,
                       sizeof(s_astrology));

    // Two lines, as the watch cuts off a line that is too long.
    const int count = (int)s_astrology.ascendant_count;
    APP_LOG(APP_LOG_LEVEL_INFO,
            "Ascendants: %d, from %d to the end of %d at %d", count,
            count ? s_astrology.ascendants[0] : 0,
            count ? s_astrology.ascendants[count - 1] : 0,
            count ? (int)s_astrology.ascendant_ends[count - 1] : 0);
    APP_LOG(APP_LOG_LEVEL_INFO, "Rulers: day %d, hour %d from %d to %d",
            (int)s_astrology.day_ruler, (int)s_astrology.hour_ruler,
            (int)s_astrology.hour_start, (int)s_astrology.hour_end);
    return true;
}

const char *astrology_ascendant(time_t now) {
    // They are in order, so the first that has not ended is the one of now.
    for (int i = 0; i < s_astrology.ascendant_count; i++) {
        if (now < s_astrology.ascendant_ends[i]) {
            const int sign = s_astrology.ascendants[i];
            return sign <= SIGN_COUNT ? SIGNS[sign] : NULL;
        }
    }
    return NULL;
}

const char *astrology_day_ruler(time_t now) {
    return RULERS[prv_rulers(now).day];
}

const char *astrology_hour_ruler(time_t now) {
    return RULERS[prv_rulers(now).hour];
}
