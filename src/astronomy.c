// Keeps what the phone sent about the sun and the moon, and answers questions
// about them for the drawing code. src/pkjs/astronomy.js is the other side of
// this.
//
// Times are in seconds since the start of 1970, as time() gives them.

#include "astronomy.h"

#define PERSIST_KEY_ASTRONOMY 3

// Without the phone, the times of today are shown for this long. By then they
// are a few minutes off.
#define MAX_AGE SECONDS_PER_DAY

// The moon does not move evenly. After this long, what the phone sent about it
// is no better than what we work out ourselves.
#define MAX_MOON_AGE (5 * SECONDS_PER_DAY)

#define DEFAULT_SUNRISE_HOUR 6
#define DEFAULT_SUNSET_HOUR 18

// A new moon, 2000-01-06 18:14 UTC, and the average time between two of them.
// The real time varies, so from this one the phase can be off by almost a day.
// The phone sends a better one if it can.
#define NEW_MOON 947182440
#define SECONDS_PER_LUNATION 2551443

// Everything we know about the sun and the moon. It is saved in one piece.
// After a change to its size, what was saved before is ignored. What is not
// known, or does not happen today, is 0.
typedef struct {
    // When the phone sent the four below.
    int32_t received;
    // Those of today.
    int32_t sunrise;
    int32_t sunset;
    // The first ones after the message was made. Near the poles that can be
    // months later.
    int32_t next_sunrise;
    int32_t next_sunset;
    // When the phone sent the new moon, and the new moon.
    int32_t moon_received;
    int32_t new_moon;
    // 1 if the place is south of the equator.
    int32_t southern;
} Astronomy;

// C sets a static variable to 0 when the app starts, so at first nothing is
// known.
static Astronomy s_astronomy;

// Whether something was received less than so many seconds ago.
static bool prv_is_recent(time_t now, int32_t received, int32_t max_age) {
    // The clock may have been set back since.
    const int32_t age = (int32_t)now - received;
    return received != 0 && age < max_age && age > -max_age;
}

// The remainder that is never negative. In C -1 % 5 is -1, and here it is 4. So
// a time just before the start of a day or a lunation is near the end of one.
static int32_t prv_modulo(int32_t value, int32_t divisor) {
    const int32_t remainder = value % divisor;
    return remainder < 0 ? remainder + divisor : remainder;
}

void astronomy_init(void) {
    // Another version of the app may have saved it in another shape.
    if (persist_get_size(PERSIST_KEY_ASTRONOMY) == (int)sizeof(s_astronomy)) {
        persist_read_data(PERSIST_KEY_ASTRONOMY, &s_astronomy,
                          sizeof(s_astronomy));
    }
}

bool astronomy_receive(DictionaryIterator *iterator) {
    const Tuple *sunrise      = dict_find(iterator, MESSAGE_KEY_SUNRISE);
    const Tuple *sunset       = dict_find(iterator, MESSAGE_KEY_SUNSET);
    const Tuple *next_sunrise = dict_find(iterator, MESSAGE_KEY_NEXT_SUNRISE);
    const Tuple *next_sunset  = dict_find(iterator, MESSAGE_KEY_NEXT_SUNSET);
    const Tuple *new_moon     = dict_find(iterator, MESSAGE_KEY_NEW_MOON);
    const Tuple *southern     = dict_find(iterator, MESSAGE_KEY_SOUTHERN);
    // The phone leaves out what it does not know. Then we keep what we have. A
    // message with neither has something else in it, such as the weather.
    const bool has_sun = sunrise && sunset && next_sunrise && next_sunset;
    if (!has_sun && !new_moon) {
        return false;
    }

    if (has_sun) {
        s_astronomy.received     = (int32_t)time(NULL);
        s_astronomy.sunrise      = sunrise->value->int32;
        s_astronomy.sunset       = sunset->value->int32;
        s_astronomy.next_sunrise = next_sunrise->value->int32;
        s_astronomy.next_sunset  = next_sunset->value->int32;
    }
    if (new_moon) {
        s_astronomy.moon_received = (int32_t)time(NULL);
        s_astronomy.new_moon      = new_moon->value->int32;
    }
    if (southern) {
        s_astronomy.southern = southern->value->int32;
    }
    persist_write_data(PERSIST_KEY_ASTRONOMY, &s_astronomy,
                       sizeof(s_astronomy));

    // Two lines, as the watch cuts off a line that is too long.
    APP_LOG(APP_LOG_LEVEL_INFO, "Sun: today %d to %d, next up %d, next down %d",
            (int)s_astronomy.sunrise, (int)s_astronomy.sunset,
            (int)s_astronomy.next_sunrise, (int)s_astronomy.next_sunset);
    APP_LOG(APP_LOG_LEVEL_INFO, "Moon: new at %d, southern %d",
            (int)s_astronomy.new_moon, (int)s_astronomy.southern);
    return true;
}

bool astronomy_sun_times(time_t now, time_t *sunrise, time_t *sunset) {
    if (!prv_is_recent(now, s_astronomy.received, MAX_AGE) ||
        !s_astronomy.sunrise || !s_astronomy.sunset) {
        return false;
    }
    *sunrise = s_astronomy.sunrise;
    *sunset  = s_astronomy.sunset;
    return true;
}

bool astronomy_is_night(time_t now) {
    // The weather plugin only has the times of today.
    const bool has_next = s_astronomy.next_sunrise && s_astronomy.next_sunset;
    const int32_t sunrise =
        has_next ? s_astronomy.next_sunrise : s_astronomy.sunrise;
    const int32_t sunset =
        has_next ? s_astronomy.next_sunset : s_astronomy.sunset;
    if (!sunrise || !sunset) {
        const int hour = localtime(&now)->tm_hour;
        return hour < DEFAULT_SUNRISE_HOUR || hour >= DEFAULT_SUNSET_HOUR;
    }

    // What the sun does next tells where it is now: it is down if it has yet to
    // rise. This also holds near the poles, where that can take months.
    const bool rises = now < sunrise;
    const bool sets  = now < sunset;
    if (rises && sets) {
        return sunrise < sunset;
    }
    if (rises || sets) {
        return rises;
    }

    // Both have passed, so the phone has been away for a while. The times
    // change little from day to day.
    const int32_t since_sunrise =
        prv_modulo((int32_t)now - sunrise, SECONDS_PER_DAY);
    const int32_t day_length = prv_modulo(sunset - sunrise, SECONDS_PER_DAY);
    return since_sunrise >= day_length;
}

int32_t astronomy_moon_angle(time_t now) {
    const int32_t new_moon =
        prv_is_recent(now, s_astronomy.moon_received, MAX_MOON_AGE)
            ? s_astronomy.new_moon
            : NEW_MOON;
    const int32_t age =
        prv_modulo((int32_t)now - new_moon, SECONDS_PER_LUNATION);
    // The age as a part of a full circle. The product does not fit in 32 bits,
    // so (int64_t) makes C multiply with 64. After the division it fits again.
    const int32_t angle =
        (int32_t)((int64_t)age * TRIG_MAX_ANGLE / SECONDS_PER_LUNATION);
    // Counting backwards swaps the left and the right of the moon.
    return s_astronomy.southern ? TRIG_MAX_ANGLE - angle : angle;
}
