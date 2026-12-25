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
    // How far everything in the sky has moved, from 0 up to SKY_MOTION_PERIOD.
    int32_t motion;
} Sky;

// One run of the animation. Apart from snow, the sky looks the same after it as
// before it.
#define SKY_MOTION_RUN TRIG_MAX_ANGLE

// Snow is slower, and takes this long to get back in its place.
#define SKY_MOTION_PERIOD (2 * SKY_MOTION_RUN)

void sky_init(void);
void sky_deinit(void);

// Draws the weather, or the moon, in the area of the frame buffer.
void sky_draw(GBitmap *frame, GRect area, const Sky *sky);
