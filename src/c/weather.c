// Keeps the last weather that the phone sent, and answers questions about it
// for the drawing code. src/pkjs/weather.js is the other side of this.
//
// Times are in seconds since the start of 1970, as time() gives them.

#include "weather.h"

#define PERSIST_KEY_WEATHER 2

// The phone sends the weather at least every half hour while it can read it.
#define MAX_AGE (3 * SECONDS_PER_HOUR)

#define DEFAULT_SUNRISE_HOUR 6
#define DEFAULT_SUNSET_HOUR 18

// A new moon, 2000-01-06 18:14 UTC, and the average time between two of them.
// The real time varies, so the phase can be off by about half a day.
#define NEW_MOON 947182440
#define SECONDS_PER_LUNATION 2551443

// The phone sends a few days, from today, in this many bytes each: the high and
// the low, 16 bits each, little endian, then the condition and the chance of
// rain. toForecast() in src/pkjs/weather.js writes them.
#define FORECAST_DAYS 3
#define BYTES_PER_DAY 6

// Everything we know about the weather. It is saved in one piece, at most 256
// bytes. After a change to its size, what was saved before is ignored.
typedef struct {
    int32_t received;
    // Both are 0 if they are not known.
    int32_t sunrise;
    int32_t sunset;
    int32_t condition;
    char    temperature[8];
    char    feels_like[8];
    // The start of the first day of the forecast.
    int32_t forecast_start;
    int32_t forecast_days;
    uint8_t forecast[FORECAST_DAYS * BYTES_PER_DAY];
} Weather;

static Weather s_weather;

// Whether the weather is recent enough to show.
static bool prv_is_current(time_t now) {
    // The clock may have been set back since.
    const int32_t age = (int32_t)now - s_weather.received;
    return s_weather.received != 0 && age < MAX_AGE && age > -MAX_AGE;
}

static int32_t prv_max(int32_t a, int32_t b) {
    return a > b ? a : b;
}

// The remainder that is never negative.
static int32_t prv_modulo(int32_t value, int32_t divisor) {
    const int32_t remainder = value % divisor;
    return remainder < 0 ? remainder + divisor : remainder;
}

static Condition prv_condition(int32_t code) {
    return code >= 0 && code < CONDITION_COUNT ? (Condition)code
                                               : CONDITION_UNKNOWN;
}

// Puts two bytes together into one number, the low byte first.
static int16_t prv_read_int16(const uint8_t *bytes) {
    return (int16_t)(bytes[0] | bytes[1] << 8);
}

void weather_init(void) {
    // Another version of the app may have saved it in another shape.
    if (persist_get_size(PERSIST_KEY_WEATHER) == (int)sizeof(s_weather)) {
        persist_read_data(PERSIST_KEY_WEATHER, &s_weather, sizeof(s_weather));
    }
}

bool weather_receive(DictionaryIterator *iterator) {
    const Tuple *condition   = dict_find(iterator, MESSAGE_KEY_CONDITION);
    const Tuple *temperature = dict_find(iterator, MESSAGE_KEY_TEMPERATURE);
    const Tuple *sunrise     = dict_find(iterator, MESSAGE_KEY_SUNRISE);
    const Tuple *sunset      = dict_find(iterator, MESSAGE_KEY_SUNSET);
    const Tuple *feels_like  = dict_find(iterator, MESSAGE_KEY_FEELS_LIKE);
    const Tuple *start       = dict_find(iterator, MESSAGE_KEY_FORECAST_START);
    const Tuple *forecast    = dict_find(iterator, MESSAGE_KEY_FORECAST);
    // A message without these has something else in it, such as the style.
    if (!condition || !temperature || temperature->type != TUPLE_CSTRING ||
        !sunrise || !sunset || !feels_like ||
        feels_like->type != TUPLE_CSTRING) {
        return false;
    }

    // The message is gone after this function, so copy what is in it.
    s_weather.condition = prv_condition(condition->value->int32);
    s_weather.sunrise   = sunrise->value->int32;
    s_weather.sunset    = sunset->value->int32;
    s_weather.received  = (int32_t)time(NULL);
    snprintf(s_weather.temperature, sizeof(s_weather.temperature), "%s",
             temperature->value->cstring);
    snprintf(s_weather.feels_like, sizeof(s_weather.feels_like), "%s",
             feels_like->value->cstring);

    // Without a forecast the phone leaves out both of these.
    s_weather.forecast_days = 0;
    if (start && forecast && forecast->type == TUPLE_BYTE_ARRAY) {
        const int days           = forecast->length / BYTES_PER_DAY;
        s_weather.forecast_start = start->value->int32;
        s_weather.forecast_days  = days < FORECAST_DAYS ? days : FORECAST_DAYS;
        memcpy(s_weather.forecast, forecast->value->data,
               s_weather.forecast_days * BYTES_PER_DAY);
    }
    persist_write_data(PERSIST_KEY_WEATHER, &s_weather, sizeof(s_weather));

    APP_LOG(APP_LOG_LEVEL_INFO,
            "Weather: condition %d, temperature %s, feels like %s, %d days",
            (int)s_weather.condition, s_weather.temperature,
            s_weather.feels_like, (int)s_weather.forecast_days);
    return true;
}

Condition weather_condition(time_t now) {
    return prv_is_current(now) ? (Condition)s_weather.condition
                               : CONDITION_UNKNOWN;
}

const char *weather_temperature(time_t now) {
    return prv_is_current(now) ? s_weather.temperature : "";
}

const char *weather_feels_like(time_t now) {
    return prv_is_current(now) ? s_weather.feels_like : "";
}

bool weather_sun_times(time_t now, time_t *sunrise, time_t *sunset) {
    if (!prv_is_current(now) || !s_weather.sunrise || !s_weather.sunset) {
        return false;
    }
    *sunrise = s_weather.sunrise;
    *sunset  = s_weather.sunset;
    return true;
}

bool weather_day(time_t now, int index, Day *day) {
    if (!prv_is_current(now)) {
        return false;
    }
    // After midnight the first day has passed, until the phone sends new ones.
    const int32_t elapsed = (int32_t)now - s_weather.forecast_start;
    const int     entry   = index + prv_max(0, elapsed / SECONDS_PER_DAY);
    if (entry >= s_weather.forecast_days) {
        return false;
    }
    const uint8_t *bytes = s_weather.forecast + entry * BYTES_PER_DAY;
    day->noon            = s_weather.forecast_start + entry * SECONDS_PER_DAY +
                           SECONDS_PER_DAY / 2;
    day->high            = prv_read_int16(bytes);
    day->low             = prv_read_int16(bytes + 2);
    day->condition       = prv_condition(bytes[4]);
    day->rain            = bytes[5];
    return true;
}

bool weather_is_night(time_t now) {
    if (s_weather.sunrise && s_weather.sunset) {
        // The times may be a few days old, but they change little from day to
        // day.
        const int32_t since_sunrise =
            prv_modulo((int32_t)now - s_weather.sunrise, SECONDS_PER_DAY);
        const int32_t day_length =
            prv_modulo(s_weather.sunset - s_weather.sunrise, SECONDS_PER_DAY);
        return since_sunrise >= day_length;
    }
    const int hour = localtime(&now)->tm_hour;
    return hour < DEFAULT_SUNRISE_HOUR || hour >= DEFAULT_SUNSET_HOUR;
}

int32_t weather_moon_angle(time_t now) {
    const int32_t age =
        prv_modulo((int32_t)now - NEW_MOON, SECONDS_PER_LUNATION);
    return (int32_t)((int64_t)age * TRIG_MAX_ANGLE / SECONDS_PER_LUNATION);
}
