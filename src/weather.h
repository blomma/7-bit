#pragma once

#include <pebble.h>

// The values match CONDITIONS in src/pkjs/weather.js.
typedef enum {
    CONDITION_UNKNOWN       = 0,
    CONDITION_SUN           = 1,
    CONDITION_PARTLY_CLOUDY = 2,
    CONDITION_CLOUDY        = 3,
    CONDITION_LIGHT_RAIN    = 4,
    CONDITION_HEAVY_RAIN    = 5,
    CONDITION_LIGHT_SNOW    = 6,
    CONDITION_HEAVY_SNOW    = 7,
    CONDITION_RAIN_AND_SNOW = 8,
    CONDITION_COUNT,
} Condition;

// Loads the last weather that the phone sent.
void weather_init(void);

// Takes the weather out of a message from the phone. False if it holds none.
bool weather_receive(DictionaryIterator *iterator);

// CONDITION_UNKNOWN if the phone has not sent any weather for a while.
Condition weather_condition(time_t now);

// Whole degrees, such as "-4", without a unit. Empty if it is not known.
const char *weather_temperature(time_t now);

// What the temperature feels like, in the same way.
const char *weather_feels_like(time_t now);

// The times of today, as far as the phone knows. False if they are not known.
bool weather_sun_times(time_t now, time_t *sunrise, time_t *sunset);

#define DEGREES_UNKNOWN INT16_MAX
#define RAIN_UNKNOWN UINT8_MAX

typedef struct {
    // A moment in the middle of the day.
    time_t noon;
    // In whole degrees, or DEGREES_UNKNOWN.
    int16_t   high;
    int16_t   low;
    Condition condition;
    // The chance of rain in percent, or RAIN_UNKNOWN.
    uint8_t rain;
} Day;

// The forecast for a day, where 0 is today. False if there is none.
bool weather_day(time_t now, int index, Day *day);

// Whether the sun is down. Without the times of sunrise and sunset it goes by
// fixed hours.
bool weather_is_night(time_t now);

// How far the moon is through its phases, as an angle: 0 is a new moon and half
// of TRIG_MAX_ANGLE a full moon.
int32_t weather_moon_angle(time_t now);
