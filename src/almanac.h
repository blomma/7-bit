#pragma once

#include <pebble.h>

// Draws when the moon rises and sets next, in the area of the frame buffer.
// Draws nothing if that does not fit.
void almanac_draw(GBitmap *frame, GRect area, time_t now);
