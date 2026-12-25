#include "sky.h"

#include "characters.h"
#include "labels.h"

// Lengths are given in parts of the height of the area, so that everything
// shrinks along with it when Timeline Quick View takes a part of the display.
#define UNITS 64

#define OUTLINE 2

// The sets of the file, in the order that tools/make_sky.py writes them.
typedef enum {
    SET_DENSE,
    SET_SLASH,
    SET_BACKSLASH,
    SET_BAR,
    SET_DASH,
    SET_SNOW,
    SET_STARS,
    SET_ZERO,
    SET_MINUS = SET_ZERO + 10,
    SET_DEGREE,
} SkySet;

// A circle, with what is below the bottom cut off.
typedef struct {
    int x;
    int y;
    int radius;
} Circle;

#define MAX_CIRCLES 4

typedef struct {
    int    count;
    Circle circles[MAX_CIRCLES];
    int    bottom;
} Shape;

// The color of the characters at a point of a shape, and of what is behind
// them.
typedef struct {
    GColor ink;
    GColor paper;
} Colors;

typedef Colors (*ColorsAt)(const Shape *shape, int x, int y,
                           const void *context);

// The light that passes over the moon, from the top left to the bottom right.
typedef struct {
    int32_t angle;
    // Where the middle of the light is, as x + y from the middle of the moon.
    int glint;
    // Decides how each character catches the light.
    uint32_t seed;
} MoonLight;

// Draws a character that is spread over the area, at the place that it has
// moved to from its cell. The random number is another one for each of them.
typedef void (*DrawScattered)(GBitmap *frame, GRect area, GPoint cell,
                              const uint8_t *glyph, uint32_t random,
                              int32_t motion);

// A cloud, around its middle. In units.
static const Shape CLOUD = {
    .count   = 4,
    .circles = {{-21, 5, 11}, {-7, -5, 15}, {11, -1, 13}, {23, 7, 9}},
    .bottom  = 14,
};

static uint8_t *s_data;

static int prv_min(int a, int b) {
    return a < b ? a : b;
}

static int prv_max(int a, int b) {
    return a > b ? a : b;
}

static const uint8_t *prv_set(SkySet set) {
    const int glyph_count = s_data[2];
    return characters_entry(s_data, glyph_count + set);
}

// Whether a point is in the shape, or no further than margin from it.
static bool prv_shape_contains(const Shape *shape, int x, int y, int margin) {
    if (y > shape->bottom + margin) {
        return false;
    }
    for (int i = 0; i < shape->count; i++) {
        const Circle *circle = &shape->circles[i];
        const int     dx     = x - circle->x;
        const int     dy     = y - circle->y;
        const int     reach  = circle->radius + margin;
        if (dx * dx + dy * dy <= reach * reach) {
            return true;
        }
    }
    return false;
}

static GRect prv_shape_bounds(const Shape *shape) {
    int left = INT16_MAX, top = INT16_MAX, right = INT16_MIN;
    for (int i = 0; i < shape->count; i++) {
        const Circle *circle = &shape->circles[i];
        left                 = prv_min(left, circle->x - circle->radius);
        top                  = prv_min(top, circle->y - circle->radius);
        right                = prv_max(right, circle->x + circle->radius);
    }
    return GRect(left, top, right - left + 1, shape->bottom - top + 1);
}

static void prv_set_pixel(GBitmap *frame, int x, int y, GColor color) {
    characters_draw_row(frame, 1, x, y, color);
}

// Fills a shape with characters, which are cut off at its edge. It gets a black
// outline.
static void prv_draw_shape(GBitmap *frame, const Shape *shape,
                           ColorsAt colors_at, const void *context,
                           uint32_t *random) {
    const GRect bounds = prv_shape_bounds(shape);
    const GSize cell   = characters_slot_size(s_data);
    const int   right  = bounds.origin.x + bounds.size.w;
    const int   bottom = bounds.origin.y + bounds.size.h;

    for (int y = bounds.origin.y - OUTLINE; y < bottom + OUTLINE; y++) {
        for (int x = bounds.origin.x - OUTLINE; x < right + OUTLINE; x++) {
            if (prv_shape_contains(shape, x, y, 0)) {
                prv_set_pixel(frame, x, y,
                              colors_at(shape, x, y, context).paper);
            } else if (prv_shape_contains(shape, x, y, OUTLINE)) {
                prv_set_pixel(frame, x, y, GColorBlack);
            }
        }
    }

    for (int top = bounds.origin.y; top < bottom; top += cell.h) {
        for (int left = bounds.origin.x; left < right; left += cell.w) {
            const uint8_t *glyph =
                characters_pick(s_data, prv_set(SET_DENSE), random);
            for (int row = 0; row < glyph[3]; row++) {
                const int y    = top + glyph[1] + row;
                uint32_t  bits = characters_glyph_row(glyph, row);
                for (int x = left + glyph[0]; bits; x++, bits >>= 1) {
                    if ((bits & 1) && prv_shape_contains(shape, x, y, 0)) {
                        prv_set_pixel(frame, x, y,
                                      colors_at(shape, x, y, context).ink);
                    }
                }
            }
        }
    }
}

static int prv_square_root(int value) {
    int root = 0;
    while ((root + 1) * (root + 1) <= value) {
        root++;
    }
    return root;
}

static Colors prv_sun_colors(const Shape *shape, int x, int y,
                             const void *context) {
    return (Colors){.ink = GColorSunsetOrange, .paper = GColorWhite};
}

// How far ahead of the light a character of the moon can catch it, or behind.
static int prv_glint_spread(int radius) {
    return radius / 3;
}

// The longest that a character catches the light, before and after its moment.
static int prv_glint_reach(int radius) {
    return 2 + radius * 2 / 5;
}

// Whether the light is on the character at a point of the moon. The front of
// the light is curved, as on a ball. The characters do not all catch it at the
// same moment or for as long, and some not at all, so that it glitters.
static bool prv_is_glint(const Shape *shape, int x, int y,
                         const MoonLight *light) {
    const GRect   bounds = prv_shape_bounds(shape);
    const GSize   cell   = characters_slot_size(s_data);
    const Circle *moon   = &shape->circles[0];
    const int     column = (x - bounds.origin.x) / cell.w;
    const int     row    = (y - bounds.origin.y) / cell.h;

    // From the middle of the moon to the middle of the character.
    const int dx     = bounds.origin.x + column * cell.w + cell.w / 2 - moon->x;
    const int dy     = bounds.origin.y + row * cell.h + cell.h / 2 - moon->y;
    const int across = dx - dy;
    const int along  = dx + dy + across * across / (3 * moon->radius + 1);

    uint32_t random = light->seed + (row * 64 + column) * 2654435761u;
    random |= 1;
    characters_random(&random);
    if (characters_random(&random) % 5 == 0) {
        return false;
    }
    const int spread = prv_glint_spread(moon->radius);
    const int late =
        (int)(characters_random(&random) % (2 * spread + 1)) - spread;
    const int longest = prv_glint_reach(moon->radius);
    const int reach = longest - characters_random(&random) % (longest * 2 / 3);
    return abs(along + late - light->glint) < reach;
}

// The part of the moon that the sun shines on is white. It grows from the right
// until the moon is full, and then shrinks towards the left.
static Colors prv_moon_colors(const Shape *shape, int x, int y,
                              const void *context) {
    const MoonLight *light = context;
    const int32_t    angle = light->angle;
    const Circle    *moon  = &shape->circles[0];
    const int        dx    = x - moon->x;
    const int        dy    = y - moon->y;
    const int        half_width =
        prv_square_root(prv_max(0, moon->radius * moon->radius - dy * dy));
    const int  edge     = half_width * cos_lookup(angle) / TRIG_MAX_RATIO;
    const bool is_lit   = angle < TRIG_MAX_ANGLE / 2 ? dx > edge : dx < -edge;
    const bool is_glint = prv_is_glint(shape, x, y, light);
    if (is_lit) {
        return (Colors){.ink   = is_glint ? GColorWhite : GColorLightGray,
                        .paper = GColorWhite};
    }
    return (Colors){.ink   = is_glint ? GColorLightGray : GColorDarkGray,
                    .paper = GColorBlack};
}

// The underside of a cloud is in the shade.
static Colors prv_cloud_colors(const Shape *shape, int x, int y,
                               const void *context) {
    const int shade = *(const int *)context;
    return prv_shape_contains(shape, x, y + shade, 0)
               ? (Colors){.ink = GColorLightGray, .paper = GColorWhite}
               : (Colors){.ink = GColorDarkGray, .paper = GColorLightGray};
}

// In a run every ray turns to where the next one was.
static void prv_draw_sun(GBitmap *frame, GPoint center, int radius,
                         int32_t motion, uint32_t *random) {
    // Clockwise from the top.
    static const SkySet RAYS[] = {SET_BAR, SET_SLASH, SET_DASH, SET_BACKSLASH};
    const int           ray_count = 8;
    const GSize         cell      = characters_slot_size(s_data);

    const Shape sun = {
        .count   = 1,
        .circles = {{center.x, center.y, radius}},
        .bottom  = center.y + radius,
    };
    prv_draw_shape(frame, &sun, prv_sun_colors, NULL, random);

    const int distance = radius + OUTLINE + cell.h * 3 / 4;
    for (int i = 0; i < ray_count; i++) {
        const int32_t angle = (TRIG_MAX_ANGLE * i + motion) / ray_count;
        // The character that comes closest to the direction of the ray.
        const int direction =
            (angle * ray_count + TRIG_MAX_ANGLE / 2) / TRIG_MAX_ANGLE;
        const uint8_t *glyph = characters_pick(
            s_data, prv_set(RAYS[direction % ARRAY_LENGTH(RAYS)]), random);
        const GPoint middle =
            GPoint(center.x + distance * sin_lookup(angle) / TRIG_MAX_RATIO,
                   center.y - distance * cos_lookup(angle) / TRIG_MAX_RATIO);
        characters_draw_glyph(frame, glyph,
                              GPoint(middle.x - glyph[0] - glyph[2] / 2,
                                     middle.y - glyph[1] - glyph[3] / 2),
                              GColorWhite);
    }
}

static void prv_draw_moon(GBitmap *frame, GPoint center, int radius,
                          int32_t angle, int32_t motion, uint32_t *random) {
    const Shape moon = {
        .count   = 1,
        .circles = {{center.x, center.y, radius}},
        .bottom  = center.y + radius,
    };
    // The light starts and ends where it reaches none of the characters.
    const GSize     cell  = characters_slot_size(s_data);
    const int       end   = radius * 3 / 2 + prv_glint_spread(radius) +
                            prv_glint_reach(radius) + (cell.w + cell.h) / 2;
    const MoonLight light = {
        .angle = angle,
        .glint = -end + 2 * end * (motion % SKY_MOTION_RUN) / SKY_MOTION_RUN,
        .seed  = *random,
    };
    prv_draw_shape(frame, &moon, prv_moon_colors, &light, random);
}

// The size is the height of the area that the cloud is made for.
static void prv_draw_cloud(GBitmap *frame, GPoint center, int size,
                           uint32_t *random) {
    Shape cloud  = CLOUD;
    cloud.bottom = center.y + CLOUD.bottom * size / UNITS;
    for (int i = 0; i < cloud.count; i++) {
        Circle *circle = &cloud.circles[i];
        circle->x      = center.x + circle->x * size / UNITS;
        circle->y      = center.y + circle->y * size / UNITS;
        circle->radius = circle->radius * size / UNITS;
    }
    const int shade = 6 * size / UNITS;
    prv_draw_shape(frame, &cloud, prv_cloud_colors, &shade, random);
}

// Moves a value on by an offset. Past the end it comes back in at the start.
static int prv_wrap(int value, int offset, int start, int length) {
    const int moved = (value - start + offset) % length;
    return start + (moved < 0 ? moved + length : moved);
}

// How far down something is that falls through the area, and comes back in at
// the top, a number of times. It has a cell of room to go out of view.
static int prv_fall(GRect area, int y, int32_t angle) {
    const int cell   = characters_slot_size(s_data).h;
    const int rows   = (area.size.h + cell - 1) / cell + 1;
    const int length = rows * cell;
    const int offset = length * (angle % TRIG_MAX_ANGLE) / TRIG_MAX_ANGLE;
    return prv_wrap(y, offset, area.origin.y - cell, length);
}

// Some of the drops waver a little to the side as they fall, each in its own
// way, and are back in their path at the end of a run.
static int prv_drop_waver(uint32_t random, int32_t motion) {
    if (random % 3 != 0) {
        return 0;
    }
    const int     reach = 1 + (random >> 4) % 2;
    const int32_t phase = (random >> 8 & 0xff) * TRIG_MAX_ANGLE / 256;
    return reach * (sin_lookup(motion + phase) - sin_lookup(phase)) /
           TRIG_MAX_RATIO;
}

// Rain falls through the area once in a run, in the direction of its slashes.
static void prv_draw_drop(GBitmap *frame, GRect area, GPoint cell,
                          const uint8_t *glyph, uint32_t random,
                          int32_t motion) {
    const GSize size    = characters_slot_size(s_data);
    const int   columns = (area.size.w + size.w - 1) / size.w + 1;
    const int   y       = prv_fall(area, cell.y, motion);
    const int   offset =
        (cell.y - y) * size.w / size.h + prv_drop_waver(random, motion);
    const int x =
        prv_wrap(cell.x, offset, area.origin.x - size.w, columns * size.w);
    characters_draw_glyph(frame, glyph, GPoint(x, y), GColorMelon);
}

// Snow falls through half of the area in a run. Half of the flakes sway to the
// left first, the others to the right.
static void prv_draw_flake(GBitmap *frame, GRect area, GPoint cell,
                           const uint8_t *glyph, uint32_t random,
                           int32_t motion) {
    const int reach = characters_slot_size(s_data).w * 2 / 3;
    const int sway  = reach * sin_lookup(motion) / TRIG_MAX_RATIO;
    characters_draw_glyph(frame, glyph,
                          GPoint(cell.x + (random & 1 ? sway : -sway),
                                 prv_fall(area, cell.y, motion / 2)),
                          GColorWhite);
}

// Every star goes out for a moment in a run, each at a time of its own.
static void prv_draw_star(GBitmap *frame, GRect area, GPoint cell,
                          const uint8_t *glyph, uint32_t random,
                          int32_t motion) {
    const int steps = 16;
    const int dim   = 5;
    const int start = 1 + random % (steps - dim);
    const int step  = motion % SKY_MOTION_RUN * steps / SKY_MOTION_RUN;
    const int since = step - start;
    if (since < 0 || since >= dim) {
        characters_draw_glyph(frame, glyph, cell, GColorMelon);
    } else if (since == 0 || since == dim - 1) {
        characters_draw_glyph(frame, glyph, cell, GColorSunsetOrange);
    }
}

// Spreads characters over the area. Of every 256 cells, about share get one.
static void prv_scatter(GBitmap *frame, GRect area, SkySet set, int share,
                        DrawScattered draw, int32_t motion, uint32_t *random) {
    const GSize cell   = characters_slot_size(s_data);
    const int   right  = area.origin.x + area.size.w;
    const int   bottom = area.origin.y + area.size.h;
    for (int y = area.origin.y; y < bottom; y += cell.h) {
        for (int x = area.origin.x; x < right; x += cell.w) {
            const uint32_t number = characters_random(random);
            const int      chance = number >> 24;
            if (chance < share) {
                draw(frame, area, GPoint(x, y),
                     characters_pick(s_data, prv_set(set), random), number,
                     motion);
            }
        }
    }
}

static const uint8_t *prv_temperature_glyph(char character) {
    const SkySet set =
        character == '-' ? SET_MINUS : SET_ZERO + character - '0';
    return characters_entry(s_data, prv_set(set)[2]);
}

// Draws the degrees, and below them what they feel like if that is known, with
// the middle at the center. The degree sign does not count, or the digits would
// seem to be off to the left. What it feels like is left out when both would
// take up most of the room, as next to Quick View on a round display. Its text
// is the wider one, and starts no further left than left.
static void prv_draw_temperature(GBitmap *frame, GPoint center, int left,
                                 int room, const char *temperature,
                                 const char *feels_like) {
    const int gap    = 2;
    int       width  = -gap;
    int       height = 0;
    for (const char *c = temperature; *c; c++) {
        if (*c != '-' && (*c < '0' || *c > '9')) {
            APP_LOG(APP_LOG_LEVEL_ERROR, "Bad temperature %s", temperature);
            return;
        }
        const uint8_t *glyph = prv_temperature_glyph(*c);
        width += glyph[2] + gap;
        height = prv_max(height, glyph[1] + glyph[3]);
    }
    if (height == 0) {
        return;
    }

    char text[16];
    snprintf(text, sizeof(text), "FEELS %s" DEGREE_SIGN, feels_like);
    const GSize size     = labels_text_size(text);
    const int   line_gap = 3;
    if (feels_like[0] != '\0' &&
        height + line_gap + size.h <= room * 2 / 3) {
        center.y -= (size.h + line_gap) / 2;
        labels_draw_text(frame, text,
                         GPoint(prv_max(left, center.x - size.w / 2),
                                center.y - height / 2 + height + line_gap),
                         GColorWhite, true);
    }

    GPoint origin = GPoint(center.x - width / 2, center.y - height / 2);
    for (const char *c = temperature; *c; c++) {
        const uint8_t *glyph = prv_temperature_glyph(*c);
        characters_draw_glyph_with_ink(frame, glyph, origin, INK_OUTLINED);
        origin.x += glyph[2] + gap;
    }
    characters_draw_glyph_with_ink(
        frame, characters_entry(s_data, prv_set(SET_DEGREE)[2]), origin,
        INK_OUTLINED);
}

void sky_init(void) {
    s_data = characters_load(RESOURCE_ID_SKY);
}

void sky_deinit(void) {
    free(s_data);
    s_data = NULL;
}

void sky_draw(GBitmap *frame, GRect area, const Sky *sky) {
    if (!s_data || area.size.h <= 0) {
        return;
    }

    uint32_t      random    = sky->seed;
    const int32_t motion    = sky->motion;
    const int     size      = area.size.h;
    const int     middle    = area.origin.x + area.size.w / 2;
    const int     moon_size = 23 * size / UNITS;
    const int     sun_size  = 16 * size / UNITS;

    const bool has_temperature = sky->temperature[0] != '\0';
    // The sun or the moon, with the temperature to the right of it.
    const GPoint body =
        GPoint(middle - (has_temperature ? 38 * size / UNITS : 0),
               area.origin.y + 34 * size / UNITS);

    // What falls, or shines, behind everything else.
    switch (sky->condition) {
        case CONDITION_SUN:
        case CONDITION_PARTLY_CLOUDY:
            if (sky->is_night) {
                prv_scatter(frame, area, SET_STARS, 24, prv_draw_star, motion,
                            &random);
            }
            break;
        case CONDITION_LIGHT_RAIN:
            prv_scatter(frame, area, SET_SLASH, 48, prv_draw_drop, motion,
                        &random);
            break;
        case CONDITION_HEAVY_RAIN:
            prv_scatter(frame, area, SET_SLASH, 144, prv_draw_drop, motion,
                        &random);
            break;
        case CONDITION_LIGHT_SNOW:
            prv_scatter(frame, area, SET_SNOW, 40, prv_draw_flake, motion,
                        &random);
            break;
        case CONDITION_HEAVY_SNOW:
            prv_scatter(frame, area, SET_SNOW, 120, prv_draw_flake, motion,
                        &random);
            break;
        case CONDITION_RAIN_AND_SNOW:
            prv_scatter(frame, area, SET_SLASH, 48, prv_draw_drop, motion,
                        &random);
            prv_scatter(frame, area, SET_SNOW, 40, prv_draw_flake, motion,
                        &random);
            break;
        default:
            break;
    }

    // Without any weather there is only the moon, which is right by day too.
    // The sun would claim that the sky is clear.
    const bool is_overcast = sky->condition >= CONDITION_CLOUDY;
    if (sky->is_night || sky->condition == CONDITION_UNKNOWN) {
        prv_draw_moon(frame, body, moon_size, sky->moon_angle, motion, &random);
    } else if (!is_overcast) {
        prv_draw_sun(frame, body, sun_size, motion, &random);
    }

    // At night the cloud lies over the darker side of the moon, and leaves most
    // of the lit side in view.
    const bool is_waxing = sky->moon_angle < TRIG_MAX_ANGLE / 2;
    const int  side      = sky->is_night && !is_waxing ? 1 : -1;
    // Clouds bob up and then down, while they drift to the right and back.
    const int bob = -2 * size * sin_lookup(motion) / TRIG_MAX_RATIO / UNITS;
    const int drift =
        size * (TRIG_MAX_RATIO - cos_lookup(motion)) / TRIG_MAX_RATIO / UNITS;
    if (is_overcast && !sky->is_night) {
        prv_draw_cloud(frame,
                       GPoint(body.x - 5 * size / UNITS + drift, body.y + bob),
                       size * 6 / 5, &random);
    } else if (is_overcast) {
        prv_draw_cloud(frame,
                       GPoint(body.x + side * 14 * size / UNITS + drift,
                              area.origin.y + 44 * size / UNITS + bob),
                       size * 15 / 16, &random);
    } else if (sky->condition == CONDITION_PARTLY_CLOUDY) {
        prv_draw_cloud(frame,
                       GPoint(body.x + side * 12 * size / UNITS + drift,
                              area.origin.y + 47 * size / UNITS + bob),
                       size * 3 / 4, &random);
    }

    prv_draw_temperature(frame, GPoint(middle + 34 * size / UNITS, body.y),
                         middle + 8 * size / UNITS, size, sky->temperature,
                         sky->feels_like);
}
