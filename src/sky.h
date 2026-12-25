#pragma once

#include <pebble.h>

// The layer is the one that the sky is drawn in. It is marked dirty while the
// sky moves.
void sky_init(Layer *layer);

// Goes before the layer is destroyed.
void sky_deinit(void);

// Makes the sky move for a moment, unless it does already.
void sky_animate(void);

// Draws the weather, or the moon, in the area of the frame buffer. The seed
// decides which characters are picked. It can not be zero.
void sky_draw(GBitmap *frame, GRect area, time_t now, uint32_t seed);
