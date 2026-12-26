#pragma once

#include <pebble.h>

// Loads what the phone sent last about the sun and the moon.
void astronomy_init(void);

// Takes the sun and the moon out of a message from the phone. False if it holds
// neither.
bool astronomy_receive(DictionaryIterator *iterator);

// When the sun rises and sets today. False if that is not known, or if it does
// not do both today, as in polar night.
bool astronomy_sun_times(time_t now, time_t *sunrise, time_t *sunset);

// Whether the sun is down. If the phone never told, it goes by fixed hours.
bool astronomy_is_night(time_t now);

// How far the moon is through its phases, as an angle. A full circle is
// TRIG_MAX_ANGLE, so 0 is a new moon and half of that a full moon. In the first
// half the lit side is on the right. South of the equator the moon is upside
// down, so there it counts backwards.
int32_t astronomy_moon_angle(time_t now);
