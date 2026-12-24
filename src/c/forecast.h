#pragma once

#include <pebble.h>

// Draws the next days, and when the sun rises and sets today, in the area of
// the frame buffer. Draws nothing if they do not fit.
void forecast_draw(GBitmap *frame, GRect area, time_t now);
