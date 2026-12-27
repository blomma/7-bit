// Keeps the last weather that the phone sent, and answers questions about it
// for the drawing code. src/pkjs/weather.js is the other side of this.
//
// Times are in seconds since the start of 1970, as time() gives them.

#include "weather.h"

#define PERSIST_KEY_WEATHER 2

// The phone sends the weather at least every half hour while it can read it.
#define MAX_AGE (3 * SECONDS_PER_HOUR)

// Everything we know about the weather. It is saved in one piece, at most 256
// bytes. After a change to its size, what was saved before is ignored.
typedef struct {
    int32_t received;
    int32_t condition;
    int16_t temperature;
    int16_t feels_like;
} Weather;

static Weather s_weather;

// Whether the weather is recent enough to show.
static bool prv_is_current(time_t now) {
    // The clock may have been set back since.
    const int32_t age = (int32_t)now - s_weather.received;
    return s_weather.received != 0 && age < MAX_AGE && age > -MAX_AGE;
}

static Condition prv_condition(int32_t code) {
    return code >= 0 && code < CONDITION_COUNT ? (Condition)code
                                               : CONDITION_UNKNOWN;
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
    const Tuple *feels_like  = dict_find(iterator, MESSAGE_KEY_FEELS_LIKE);
    // A message without these has something else in it, such as the style.
    if (!condition || !temperature || !feels_like) {
        return false;
    }

    // The message is gone after this function, so copy what is in it.
    s_weather.received    = (int32_t)time(NULL);
    s_weather.condition   = prv_condition(condition->value->int32);
    s_weather.temperature = (int16_t)temperature->value->int32;
    s_weather.feels_like  = (int16_t)feels_like->value->int32;

    persist_write_data(PERSIST_KEY_WEATHER, &s_weather, sizeof(s_weather));

    APP_LOG(APP_LOG_LEVEL_INFO,
            "Weather: condition %d, temperature %d, feels like %d",
            (int)s_weather.condition, s_weather.temperature,
            s_weather.feels_like);
    return true;
}

Condition weather_condition(time_t now) {
    return prv_is_current(now) ? (Condition)s_weather.condition
                               : CONDITION_UNKNOWN;
}

int16_t weather_temperature(time_t now) {
    return prv_is_current(now) ? s_weather.temperature : DEGREES_UNKNOWN;
}

int16_t weather_feels_like(time_t now) {
    return prv_is_current(now) ? s_weather.feels_like : DEGREES_UNKNOWN;
}
