#pragma once

#include <pebble.h>

// Draws the moonrise and moonset, the ascendant, and the rulers of the day and
// the hour, in the area of the frame buffer. Draws nothing if they do not fit.
void almanac_draw(GBitmap *frame, GRect area, time_t now);
