#pragma once

#include <pebble.h>

// Loads what the phone sent last about the ascendant and the rulers.
void astrology_init(void);

// Takes them out of a message from the phone. False if it holds none.
bool astrology_receive(DictionaryIterator *iterator);

// The ascendant: the sign of the zodiac that is rising in the east. These give
// the name in capital letters, or NULL if it is not known.
const char *astrology_ascendant(time_t now);

// The planets that rule the day and the planetary hour, in the same way.
const char *astrology_day_ruler(time_t now);
const char *astrology_hour_ruler(time_t now);
