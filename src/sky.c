// Draws what is above the band. sky_draw(), at the bottom, is the place to
// start: it looks at the weather and calls the functions above it, from what is
// furthest away to what is closest.
//
// Easy to change: how long the sky moves (ANIMATION_MS), how much rain and snow
// falls (SCENES), how many stars there are (STARS_SHARE), and the colors, which
// all start with GColor.
//
// A full circle is TRIG_MAX_ANGLE, not 360. sin_lookup() and cos_lookup() give
// -TRIG_MAX_RATIO to TRIG_MAX_RATIO, not -1 to 1. So the code divides by it:
// "10 * sin_lookup(a) / TRIG_MAX_RATIO" goes from -10 to 10.

#include "sky.h"

#include "astronomy.h"
#include "characters.h"
#include "labels.h"
#include "weather.h"

// Lengths are given in parts of the height of the area, so that everything
// shrinks along with it when Timeline Quick View takes a part of the display.
// So "16 * size / UNITS" is 16/64, or a quarter, of the height.
#define UNITS 64

// The width of the black outline around the sun, the moon and the clouds.
#define OUTLINE 2

// How long the sky moves.
#define ANIMATION_MS 2000

// How far everything in the sky moves in one run of the animation. Apart from
// snow, the sky looks the same after it as before it.
#define MOTION_RUN TRIG_MAX_ANGLE

// Snow is slower, and takes this long to get back in its place.
#define MOTION_PERIOD (2 * MOTION_RUN)

// The sets of the file, in the order that tools/make_sky.py writes them.
typedef enum {
    SET_DENSE,
    SET_SLASH,
    SET_BACKSLASH,
    SET_BAR,
    SET_DASH,
    SET_SNOW,
    SET_STARS,
    SET_TEMPERATURE,
} SkySet;

// The characters that have a glyph. tools/make_sky.py reads them from here, so
// run it after a change.
static const char TEMPERATURE[] = "0123456789-" DEGREE_SIGN;

// A circle, with what is below the bottom cut off.
typedef struct {
    int x;
    int y;
    int radius;
} Circle;

#define MAX_CIRCLES 4

// One or more circles that together make up the sun, the moon or a cloud.
typedef struct {
    int    count;
    Circle circles[MAX_CIRCLES];
    int    bottom;
} Shape;

// The colors of a side of a shape: what is behind the characters, and the
// characters, without and with a glint on them.
typedef struct {
    GColor paper;
    GColor ink;
    GColor glint;
} Side;

// How a shape is colored. What belongs to a character is decided for all of it,
// the rest for each pixel.
//
// is_lit and is_glint are functions, stored in a variable. This way
// prv_draw_shape() can draw the sun, the moon and the clouds, and each brings
// its own way to tell what is lit. The context is any extra data that such a
// function needs. "void *" is a pointer to something of any type.
typedef struct {
    Side lit;
    Side shaded;
    // Whether a point of the shape is on the lit side. NULL if all of it is.
    bool (*is_lit)(const Shape *shape, int x, int y, const void *context);
    // Whether the character in a cell catches the light. NULL if none does.
    bool (*is_glint)(const Shape *shape, int column, int row,
                     const void *context);
    const void *context;
} Look;

// The light on the moon, and the glint that passes over it, from the top left
// to the bottom right.
typedef struct {
    bool is_waxing;
    // Where the lit part begins in each row, from the middle of the moon.
    const int16_t *edges;
    // Where the middle of the glint is, as x + y from the middle of the moon.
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

typedef enum {
    CLOUDS_NONE,
    CLOUDS_SOME,
    CLOUDS_ALL,
} Clouds;

// What a condition looks like. Of every 256 cells, about this many get a
// character of the rain and of the snow.
typedef struct {
    Clouds  clouds;
    uint8_t rain;
    uint8_t snow;
} Scene;

static const Scene SCENES[CONDITION_COUNT] = {
    [CONDITION_UNKNOWN]       = {CLOUDS_NONE, 0, 0},
    [CONDITION_SUN]           = {CLOUDS_NONE, 0, 0},
    [CONDITION_PARTLY_CLOUDY] = {CLOUDS_SOME, 0, 0},
    [CONDITION_CLOUDY]        = {CLOUDS_ALL, 0, 0},
    [CONDITION_LIGHT_RAIN]    = {CLOUDS_ALL, 48, 0},
    [CONDITION_HEAVY_RAIN]    = {CLOUDS_ALL, 144, 0},
    [CONDITION_LIGHT_SNOW]    = {CLOUDS_ALL, 0, 40},
    [CONDITION_HEAVY_SNOW]    = {CLOUDS_ALL, 0, 120},
    [CONDITION_RAIN_AND_SNOW] = {CLOUDS_ALL, 48, 40},
};

// The same for the stars: out of 256 cells, how many get one.
#define STARS_SHARE 24

// Where a cloud is, in units: how far to the side of the sun or the moon, and
// how far down. Its size is a part of the height of the area.
typedef struct {
    int side;
    int down;
    int size;
    int size_divisor;
} CloudPlace;

static const CloudPlace CLOUD_SOME      = {12, 47, 3, 4};
static const CloudPlace CLOUD_ALL_DAY   = {5, 34, 6, 5};
static const CloudPlace CLOUD_ALL_NIGHT = {14, 44, 15, 16};

static uint8_t *s_data;
static Layer   *s_layer;
// Set while the sky moves.
static Animation *s_animation;
// Where the sky was before it started to move, and where it is now: from 0 up
// to MOTION_PERIOD.
static int32_t s_motion_start;
static int32_t s_motion;

static int prv_min(int a, int b) {
    return a < b ? a : b;
}

static int prv_max(int a, int b) {
    return a > b ? a : b;
}

static const uint8_t *prv_set(SkySet set) {
    return characters_set(s_data, set);
}

// Whether a point is in the shape, or no further than margin from it.
static bool prv_shape_contains(const Shape *shape, int x, int y, int margin) {
    if (y > shape->bottom + margin) {
        return false;
    }
    for (int i = 0; i < shape->count; i++) {
        // Pythagoras: a point is in a circle if dx * dx + dy * dy is at most
        // the radius times itself.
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

// The smallest rectangle around the shape.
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

// A shape of only one circle, for the sun and the moon.
static Shape prv_disc(GPoint center, int radius) {
    return (Shape){
        .count   = 1,
        .circles = {{center.x, center.y, radius}},
        .bottom  = center.y + radius,
    };
}

static const Side *prv_side(const Shape *shape, const Look *look, int x,
                            int y) {
    const bool is_lit =
        !look->is_lit || look->is_lit(shape, x, y, look->context);
    return is_lit ? &look->lit : &look->shaded;
}

// Fills a shape with characters, which are cut off at its edge. It gets a black
// outline.
static void prv_draw_shape(GBitmap *frame, const Shape *shape, const Look *look,
                           uint32_t *random) {
    const GRect bounds = prv_shape_bounds(shape);
    const GSize cell   = characters_slot_size(s_data);
    const int   right  = bounds.origin.x + bounds.size.w;
    const int   bottom = bounds.origin.y + bounds.size.h;

    // First the background and the outline, pixel by pixel.
    for (int y = bounds.origin.y - OUTLINE; y < bottom + OUTLINE; y++) {
        const GBitmapDataRowInfo pixels = characters_frame_row(frame, y);
        const int first = prv_max(bounds.origin.x - OUTLINE, pixels.min_x);
        const int last  = prv_min(right + OUTLINE - 1, pixels.max_x);
        for (int x = first; x <= last; x++) {
            // In the shape goes its background, and just outside it the
            // outline. Further out nothing is drawn, so what is behind it
            // stays.
            if (prv_shape_contains(shape, x, y, 0)) {
                pixels.data[x] = prv_side(shape, look, x, y)->paper.argb;
            } else if (prv_shape_contains(shape, x, y, OUTLINE)) {
                pixels.data[x] = GColorBlack.argb;
            }
        }
    }

    // Then the characters on top, in a grid of cells. Only the pixels that are
    // in the shape are drawn.
    const int rows    = (bounds.size.h + cell.h - 1) / cell.h;
    const int columns = (bounds.size.w + cell.w - 1) / cell.w;
    for (int i = 0; i < rows * columns; i++) {
        // Cell number i, counting from the top left, row by row.
        const int      row    = i / columns;
        const int      column = i % columns;
        const uint8_t *glyph =
            characters_pick(s_data, prv_set(SET_DENSE), random);
        const bool is_glint =
            look->is_glint && look->is_glint(shape, column, row, look->context);
        const GRect drawn = characters_glyph_bounds(glyph);
        const int   left  = bounds.origin.x + column * cell.w + drawn.origin.x;
        const int   top   = bounds.origin.y + row * cell.h + drawn.origin.y;
        // Like characters_draw_glyph(), but each pixel gets the color of the
        // side that it is on, and those outside the shape are left out.
        for (int glyph_row = 0; glyph_row < drawn.size.h; glyph_row++) {
            const int                y      = top + glyph_row;
            const GBitmapDataRowInfo pixels = characters_frame_row(frame, y);
            uint32_t bits = characters_glyph_row(glyph, glyph_row);
            for (int x = left; bits; x++, bits >>= 1) {
                if ((bits & 1) && x >= pixels.min_x && x <= pixels.max_x &&
                    prv_shape_contains(shape, x, y, 0)) {
                    const Side *side = prv_side(shape, look, x, y);
                    pixels.data[x] = (is_glint ? side->glint : side->ink).argb;
                }
            }
        }
    }
}

// The SDK has no square root. This counts up to it, which is fast enough for
// numbers this small.
static int prv_square_root(int value) {
    int root = 0;
    while ((root + 1) * (root + 1) <= value) {
        root++;
    }
    return root;
}

// How far ahead of the light a character of the moon can catch it, or behind.
static int prv_glint_spread(int radius) {
    return radius / 3;
}

// The longest that a character catches the light, before and after its moment.
static int prv_glint_reach(int radius) {
    return 2 + radius * 2 / 5;
}

// Whether the light is on the character in a cell of the moon. The front of the
// light is curved, as on a ball. The characters do not all catch it at the same
// moment or for as long, and some not at all, so that it glitters.
static bool prv_is_moon_glint(const Shape *shape, int column, int row,
                              const void *context) {
    const MoonLight *light  = context;
    const GSize      cell   = characters_slot_size(s_data);
    const int        radius = shape->circles[0].radius;

    // From the middle of the moon to the middle of the character.
    const int dx     = column * cell.w + cell.w / 2 - radius;
    const int dy     = row * cell.h + cell.h / 2 - radius;
    const int across = dx - dy;
    const int along  = dx + dy + across * across / (3 * radius + 1);

    uint32_t random = light->seed + (row * 64 + column) * 2654435761u;
    random |= 1;
    characters_random(&random);
    if (characters_random(&random) % 5 == 0) {
        return false;
    }
    const int spread = prv_glint_spread(radius);
    const int late =
        (int)(characters_random(&random) % (2 * spread + 1)) - spread;
    const int longest = prv_glint_reach(radius);
    const int reach = longest - characters_random(&random) % (longest * 2 / 3);
    return abs(along + late - light->glint) < reach;
}

// The part of the moon that the sun shines on is white. It grows from the right
// until the moon is full, and then shrinks towards the left. South of the
// equator it is the other way round: there astronomy_moon_angle() counts
// backwards, so nothing has to change here.
static bool prv_is_moon_lit(const Shape *shape, int x, int y,
                            const void *context) {
    const MoonLight *light = context;
    const Circle    *moon  = &shape->circles[0];
    const int        dx    = x - moon->x;
    const int        edge  = light->edges[y - moon->y + moon->radius];
    return light->is_waxing ? dx > edge : dx < -edge;
}

// The underside of a cloud is in the shade.
static bool prv_is_cloud_lit(const Shape *shape, int x, int y,
                             const void *context) {
    const int shade = *(const int *)context;
    return prv_shape_contains(shape, x, y + shade, 0);
}

static bool prv_is_waxing(int32_t moon_angle) {
    return moon_angle < TRIG_MAX_ANGLE / 2;
}

// In a run every ray turns to where the next one was.
static void prv_draw_sun(GBitmap *frame, GPoint center, int radius,
                         int32_t motion, uint32_t *random) {
    // Clockwise from the top.
    static const SkySet RAYS[] = {SET_BAR, SET_SLASH, SET_DASH, SET_BACKSLASH};
    const int           ray_count = 8;
    const GSize         cell      = characters_slot_size(s_data);

    // The disc. "paper" is the color behind the characters and "ink" the color
    // of the characters.
    const Shape sun  = prv_disc(center, radius);
    const Look  look = {
        .lit = {.paper = GColorWhite, .ink = GColorSunsetOrange},
    };
    prv_draw_shape(frame, &sun, &look, random);

    // The rays: characters in a circle around the disc. The sine of an angle
    // says how far to the right a ray is, and the cosine how far up.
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
        // A glyph is placed by its top left. Going back by half of its size
        // puts its middle there instead.
        const GRect ray = characters_glyph_bounds(glyph);
        characters_draw_glyph(frame, glyph,
                              GPoint(middle.x - ray.origin.x - ray.size.w / 2,
                                     middle.y - ray.origin.y - ray.size.h / 2),
                              GColorWhite);
    }
}

static void prv_draw_moon(GBitmap *frame, GPoint center, int radius,
                          int32_t angle, int32_t motion, uint32_t *random) {
    // The line between light and dark, for each row of the moon. It is half of
    // an ellipse, wide at new and full moon and straight at half moon.
    int16_t       edges[2 * radius + 1];
    const int32_t cosine = cos_lookup(angle);
    for (int dy = -radius; dy <= radius; dy++) {
        const int half_width = prv_square_root(radius * radius - dy * dy);
        edges[dy + radius]   = half_width * cosine / TRIG_MAX_RATIO;
    }
    // The glint starts and ends where it reaches none of the characters.
    const GSize     cell  = characters_slot_size(s_data);
    const int       end   = radius * 3 / 2 + prv_glint_spread(radius) +
                            prv_glint_reach(radius) + (cell.w + cell.h) / 2;
    const MoonLight light = {
        .is_waxing = prv_is_waxing(angle),
        .edges     = edges,
        .glint     = -end + 2 * end * (motion % MOTION_RUN) / MOTION_RUN,
        .seed      = *random,
    };
    // The colors of the lit side and of the dark side.
    const Shape moon = prv_disc(center, radius);
    const Look  look = {
        .lit      = {.paper = GColorWhite,
                     .ink   = GColorLightGray,
                     .glint = GColorWhite},
        .shaded   = {.paper = GColorBlack,
                     .ink   = GColorDarkGray,
                     .glint = GColorLightGray},
        .is_lit   = prv_is_moon_lit,
        .is_glint = prv_is_moon_glint,
        .context  = &light,
    };
    prv_draw_shape(frame, &moon, &look, random);
}

// The size is the height of the area that the cloud is made for.
static void prv_draw_cloud(GBitmap *frame, GPoint center, int size,
                           uint32_t *random) {
    // A copy of CLOUD, turned from units into pixels at the right place.
    Shape cloud  = CLOUD;
    cloud.bottom = center.y + CLOUD.bottom * size / UNITS;
    for (int i = 0; i < cloud.count; i++) {
        Circle *circle = &cloud.circles[i];
        circle->x      = center.x + circle->x * size / UNITS;
        circle->y      = center.y + circle->y * size / UNITS;
        circle->radius = circle->radius * size / UNITS;
    }
    // How far up the shade at the bottom of the cloud reaches.
    const int  shade = 6 * size / UNITS;
    const Look look  = {
        .lit     = {.paper = GColorWhite, .ink = GColorLightGray},
        .shaded  = {.paper = GColorLightGray, .ink = GColorDarkGray},
        .is_lit  = prv_is_cloud_lit,
        .context = &shade,
    };
    prv_draw_shape(frame, &cloud, &look, random);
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
    // First how far down the drop is. A "/" leans to the left on its way down,
    // so for each cell that it falls it also goes a cell to the left. Past the
    // edge it comes back in on the other side.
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
    // It sways by at most this many pixels, while prv_fall() moves it down.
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
    const int step  = motion % MOTION_RUN * steps / MOTION_RUN;
    const int since = step - start;
    // Mostly it has its normal color. It is darker just before and after it is
    // out, and while it is out nothing is drawn.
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
    // Goes past every cell, and a random number decides whether it gets a
    // character. "draw" is one of the three functions above.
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

// The glyph of a character of the temperature: a digit, "-" or DEGREE_SIGN.
static const uint8_t *prv_temperature_glyph(char character) {
    return characters_find(s_data, prv_set(SET_TEMPERATURE), TEMPERATURE,
                           character);
}

// Draws the degrees, and below them what they feel like if that is known, with
// the middle at the center. The degree sign does not count, or the digits would
// seem to be off to the left. What it feels like is left out when both would
// take up most of the room, as next to Quick View on a round display. Its text
// is the wider one, and starts no further left than left.
static void prv_draw_temperature(GBitmap *frame, GPoint center, int left,
                                 int room, int16_t temperature,
                                 int16_t feels_like) {
    // The degrees as text, such as "-4".
    char digits[8];
    snprintf(digits, sizeof(digits), "%d", temperature);

    // Measure the digits, to be able to center them.
    const int gap    = 2;
    int       width  = -gap;
    int       height = 0;
    for (const char *c = digits; *c; c++) {
        const GRect glyph = characters_glyph_bounds(prv_temperature_glyph(*c));
        width += glyph.size.w + gap;
        height = prv_max(height, glyph.origin.y + glyph.size.h);
    }

    // The small text goes below the digits, if there is room for it. The center
    // moves up a little, so that the two together are in the middle.
    char text[16];
    snprintf(text, sizeof(text), "FEELS %d" DEGREE_SIGN, feels_like);
    const GSize size     = labels_text_size(text, LABEL_SMALL);
    const int   line_gap = 3;
    if (feels_like != DEGREES_UNKNOWN &&
        height + line_gap + size.h <= room * 2 / 3) {
        center.y -= (size.h + line_gap) / 2;
        labels_draw_text(frame, text, LABEL_SMALL,
                         GPoint(prv_max(left, center.x - size.w / 2),
                                center.y - height / 2 + height + line_gap),
                         GColorWhite, true);
    }

    // The digits, from left to right, and then the degree sign.
    GPoint origin = GPoint(center.x - width / 2, center.y - height / 2);
    for (const char *c = digits; *c; c++) {
        const uint8_t *glyph = prv_temperature_glyph(*c);
        characters_draw_glyph_with_ink(frame, glyph, origin, INK_OUTLINED);
        origin.x += characters_glyph_bounds(glyph).size.w + gap;
    }
    characters_draw_glyph_with_ink(frame, prv_temperature_glyph(DEGREE_SIGN[0]),
                                   origin, INK_OUTLINED);
}

// The animation. Pebble calls prv_animation_update() many times in a row, with
// a progress that goes from 0 to ANIMATION_NORMALIZED_MAX. Each time s_motion
// gets a new value and the display is drawn again. Nothing else changes: every
// part of the sky works out its own place from s_motion.

static void prv_move(int32_t distance) {
    s_motion = (s_motion_start + distance) % MOTION_PERIOD;
    layer_mark_dirty(s_layer);
}

static void prv_animation_update(Animation              *animation,
                                 const AnimationProgress progress) {
    prv_move((int64_t)MOTION_RUN * progress / ANIMATION_NORMALIZED_MAX);
}

// Also puts the sky in its place when the animation did not get to its end.
static void prv_animation_stopped(Animation *animation, bool finished,
                                  void *context) {
    prv_move(MOTION_RUN);
    s_animation = NULL;
}

void sky_init(Layer *layer) {
    s_layer = layer;
    s_data  = characters_load(RESOURCE_ID_SKY);
}

void sky_deinit(void) {
    if (s_animation) {
        animation_unschedule(s_animation);
    }
    free(s_data);
    s_data = NULL;
}

void sky_animate(void) {
    if (s_animation) {
        return;
    }
    static const AnimationImplementation IMPLEMENTATION = {
        .update = prv_animation_update,
    };
    s_animation = animation_create();
    if (!s_animation) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Could not create the animation");
        return;
    }
    s_motion_start = s_motion;
    animation_set_implementation(s_animation, &IMPLEMENTATION);
    animation_set_duration(s_animation, ANIMATION_MS);
    animation_set_curve(s_animation, AnimationCurveEaseInOut);
    animation_set_handlers(s_animation,
                           (AnimationHandlers){
                               .stopped = prv_animation_stopped,
                           },
                           NULL);
    animation_schedule(s_animation);
}

void sky_draw(GBitmap *frame, GRect area, time_t now, uint32_t seed) {
    if (!s_data || area.size.h <= 0) {
        return;
    }

    // Collect all that decides how the sky looks.
    const Condition condition   = weather_condition(now);
    const Scene    *scene       = &SCENES[condition];
    const int16_t   temperature = weather_temperature(now);
    const bool      is_night    = astronomy_is_night(now);
    const int32_t   moon_angle  = astronomy_moon_angle(now);
    const int32_t   motion      = s_motion;
    const int       size        = area.size.h;
    const int       middle      = area.origin.x + area.size.w / 2;
    uint32_t        random      = seed;

    // Without any weather there is only the moon, which is right by day too.
    // The sun would claim that the sky is clear.
    const bool is_known    = condition != CONDITION_UNKNOWN;
    const bool is_overcast = scene->clouds == CLOUDS_ALL;

    // What falls, or shines, behind everything else.
    if (is_night && is_known && !is_overcast) {
        prv_scatter(frame, area, SET_STARS, STARS_SHARE, prv_draw_star, motion,
                    &random);
    }
    if (scene->rain) {
        prv_scatter(frame, area, SET_SLASH, scene->rain, prv_draw_drop, motion,
                    &random);
    }
    if (scene->snow) {
        prv_scatter(frame, area, SET_SNOW, scene->snow, prv_draw_flake, motion,
                    &random);
    }

    // The sun or the moon, with the temperature to the right of it.
    // Without a temperature it goes in the middle. The numbers are in units: 38
    // to the left, 34 down.
    const bool   has_temperature = temperature != DEGREES_UNKNOWN;
    const GPoint body =
        GPoint(middle - (has_temperature ? 38 * size / UNITS : 0),
               area.origin.y + 34 * size / UNITS);
    // The third value is the radius. The sun is smaller, as it needs room for
    // its rays.
    if (is_night || !is_known) {
        prv_draw_moon(frame, body, 23 * size / UNITS, moon_angle, motion,
                      &random);
    } else if (!is_overcast) {
        prv_draw_sun(frame, body, 16 * size / UNITS, motion, &random);
    }

    if (scene->clouds != CLOUDS_NONE) {
        const CloudPlace *place = !is_overcast ? &CLOUD_SOME
                                  : is_night   ? &CLOUD_ALL_NIGHT
                                               : &CLOUD_ALL_DAY;
        // At night the cloud lies over the darker side of the moon, and leaves
        // most of the lit side in view.
        const int side = is_night && !prv_is_waxing(moon_angle) ? 1 : -1;
        // Clouds bob up and then down, while they drift to the right and back.
        const int bob = -2 * size * sin_lookup(motion) / TRIG_MAX_RATIO / UNITS;
        const int drift = size * (TRIG_MAX_RATIO - cos_lookup(motion)) /
                          TRIG_MAX_RATIO / UNITS;
        prv_draw_cloud(
            frame,
            GPoint(body.x + side * place->side * size / UNITS + drift,
                   area.origin.y + place->down * size / UNITS + bob),
            size * place->size / place->size_divisor, &random);
    }

    // Last, so that it is in front of everything.
    if (has_temperature) {
        prv_draw_temperature(frame, GPoint(middle + 34 * size / UNITS, body.y),
                             middle + 8 * size / UNITS, size, temperature,
                             weather_feels_like(now));
    }
}
