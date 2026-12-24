#pragma once

#include <pebble.h>

#include "weather.h"

typedef struct {
    Condition   condition;
    const char *temperature;
    const char *feels_like;
    bool        is_night;
    // See weather_moon_angle().
    int32_t moon_angle;
    // Decides which characters are picked. It can not be zero.
    uint32_t seed;
} Sky;

void sky_init(void);
void sky_deinit(void);

// Draws the weather, or the moon, in the area of the frame buffer.
void sky_draw(GBitmap *frame, GRect area, const Sky *sky);
