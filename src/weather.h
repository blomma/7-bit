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

#define DEGREES_UNKNOWN INT16_MAX

// The temperature in whole degrees, or DEGREES_UNKNOWN.
int16_t weather_temperature(time_t now);

// What the temperature feels like, in the same way.
int16_t weather_feels_like(time_t now);
