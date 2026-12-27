// Reads when the sun and the moon rise and set, the phase of the moon, the
// ascendant, and the rulers of the day and the hour, and passes them on to the
// watch. They come from a plugin that serves "astronomy/sun", "astronomy/moon"
// and "astrology/location", such as Almanac. Without one, the weather plugin
// still has the sunrise and sunset of today, and the watch works out the phase
// itself.

var sender = require("./sender").create("sun, moon and signs");

// The same as SECONDS_PER_LUNATION in src/astronomy.c.
var SECONDS_PER_LUNATION = 2551443;

// If the plugin stops answering, what it said last is good for this long.
var MAX_AGE_MS = 6 * 60 * 60 * 1000;

// The most signs to send, so that they fit in the message. It matches
// MAX_ASCENDANTS in src/astrology.c.
var MAX_ASCENDANTS = 16;

// The times in a message, as in messageKeys in package.json.
var TIMES = [
    "SUNRISE",
    "SUNSET",
    "MOONRISE",
    "MOONSET",
    "HOUR_START",
    "HOUR_END",
];

// The names that the plugin gives. The watch gets the place in the list, from 1.
// They match SIGNS and RULERS in src/astrology.c.
var SIGNS = [
    "Aries",
    "Taurus",
    "Gemini",
    "Cancer",
    "Leo",
    "Virgo",
    "Libra",
    "Scorpio",
    "Sagittarius",
    "Capricorn",
    "Aquarius",
    "Pisces",
];
var RULERS = ["Saturn", "Jupiter", "Mars", "Sun", "Venus", "Mercury", "Moon"];

// The last answers about the sun, the moon and the signs, and when they came.
var sun = null;
var moon = null;
var signs = null;
// When the moon was new, or 0 if no plugin has told its phase.
var newMoon = 0;
// The place that the weather is for: its id, and its sunrise and sunset. It is
// null without any weather.
var weather = null;

// Whole seconds since 1970. It is 0 if the property is missing.
function readTime(properties, name) {
    var property = properties[name];
    var value = property && property.timestamp && property.timestamp.value;
    return typeof value === "number" ? Math.round(value) : 0;
}

// The place of a name in a list, from 1. It is 0 if the property is missing.
function readPlace(properties, name, names) {
    var property = properties[name];
    var text = property && property.longText && property.longText.text;
    return names.indexOf(text) + 1;
}

// The values of a series, which is a property with many readings. It is empty if
// the property is missing.
function readSeries(properties, name, shape) {
    var series = properties[name] && properties[name].series;
    return (series && series[shape] && series[shape].values) || [];
}

// Adds the signs that rise in the next day to a message, so that the watch knows
// them while the phone is away. The plugin tells when each sign starts, and that
// is when the one before it ends. The end of the last one is not known, so it is
// left out.
function addAscendants(message, properties) {
    var names = readSeries(properties, "upcoming_ascendants", "longText");
    var ends = readSeries(
        properties,
        "upcoming_ascendant_changes",
        "timestamp"
    ).slice(0, MAX_ASCENDANTS);
    if (!ends.length) {
        return;
    }
    var signs = [readPlace(properties, "ascendant", SIGNS)].concat(
        names.map(function (name) {
            return SIGNS.indexOf(name) + 1;
        })
    );
    // A list in a message is sent as bytes. A sign fits in one. A time takes
    // four, the low one first.
    message.ASCENDANTS = signs.slice(0, ends.length);
    message.ASCENDANT_ENDS = [];
    ends.forEach(function (end) {
        for (var shift = 0; shift < 32; shift += 8) {
            message.ASCENDANT_ENDS.push((end >> shift) & 0xff);
        }
    });
}

// The properties of an answer where the weather is, or null if they are not
// known. The plugins use the ids of the locations in the Pebble app. If
// the ids do not match, it is the first location, as for the weather. A place
// that the plugin could not find has nothing but a name, so it lacks the
// property that every other place has.
function findHere(answer, property) {
    if (!answer || Date.now() - answer.received > MAX_AGE_MS) {
        return null;
    }
    var here =
        answer.instances.filter(function (instance) {
            return weather && instance.instanceId === weather.id;
        })[0] || answer.instances[0];
    return here && here.properties[property] ? here.properties : null;
}

// The message for the watch, or null if nothing is known yet. What is not known
// is left out, so that the watch keeps what it has. astronomy_receive() in
// src/astronomy.c and astrology_receive() in src/astrology.c read it.
function toMessage() {
    var message = {};
    var sunHere = findHere(sun, "next_sunrise");
    if (sunHere) {
        message.SUNRISE = readTime(sunHere, "next_sunrise");
        message.SUNSET = readTime(sunHere, "next_sunset");
    } else if (weather && weather.sunrise && weather.sunset) {
        message.SUNRISE = weather.sunrise;
        message.SUNSET = weather.sunset;
    }
    var moonHere = findHere(moon, "phase");
    if (moonHere) {
        message.MOONRISE = readTime(moonHere, "next_moonrise");
        message.MOONSET = readTime(moonHere, "next_moonset");
    }
    var signsHere = findHere(signs, "ascendant");
    if (signsHere) {
        addAscendants(message, signsHere);
        // In polar day and night there are no planetary hours.
        message.DAY_RULER = readPlace(signsHere, "day_ruler", RULERS);
        message.HOUR_RULER = readPlace(signsHere, "hour_ruler", RULERS);
        message.HOUR_START = readTime(signsHere, "hour_start");
        message.HOUR_END = readTime(signsHere, "hour_end");
    }
    var hemisphere =
        sunHere && sunHere.hemisphere && sunHere.hemisphere.shortText;
    if (hemisphere) {
        message.SOUTHERN = hemisphere.text === "S" ? 1 : 0;
    }
    if (newMoon) {
        message.NEW_MOON = newMoon;
    }
    return Object.keys(message).length ? message : null;
}

// What the watch would show of a message: the times to the minute, the sign that
// rises now and the rulers, which way up the moon is, and whether there is one.
function toShown(message) {
    var times = TIMES.map(function (name) {
        return Math.round((message[name] || 0) / 60);
    });
    return times
        .concat(
            message.ASCENDANTS && message.ASCENDANTS[0],
            message.DAY_RULER,
            message.HOUR_RULER,
            message.SOUTHERN,
            "NEW_MOON" in message
        )
        .join();
}

// The plugin answers every few minutes, each time with a new moon that is a few
// seconds off. The watch only hears at once about a change that it would show.
function update() {
    var message = toMessage();
    sender.send(message, message && toShown(message));
}

// src/pkjs/weather.js calls this with each new weather, or with null if there
// is none any more.
function setWeather(instance) {
    weather = instance && {
        id: instance.instanceId,
        sunrise: readTime(instance.properties, "sunrise"),
        sunset: readTime(instance.properties, "sunset"),
    };
    update();
}

function onSun(answer) {
    sun = { instances: answer.instances, received: Date.now() };
    update();
}

function onMoon(answer) {
    moon = { instances: answer.instances, received: Date.now() };
    // The phase is the same everywhere: 0 is new, 0.5 is full, and so on to 1.
    var here = answer.instances.filter(function (instance) {
        return (
            instance.properties.phase && instance.properties.phase.numericValue
        );
    })[0];
    if (!here) {
        update();
        return;
    }
    // The watch has to know the phase at any time, not only now. So it gets the
    // moment from which a moon that always takes equally long would have come to
    // this phase, which is close to when it was new.
    var phase = here.properties.phase.numericValue.value;
    newMoon = Math.round(Date.now() / 1000 - phase * SECONDS_PER_LUNATION);
    update();
}

function onSigns(answer) {
    signs = { instances: answer.instances, received: Date.now() };
    update();
}

function read(category, item, properties, onData) {
    Pebble.subscribeToSource({
        category: category,
        item: item,
        properties: properties,
        onData: onData,
        onError: function (error) {
            // The subscription goes on, and an answer may come later.
            console.log(
                "No " +
                    category +
                    "/" +
                    item +
                    ": " +
                    error.code +
                    " " +
                    error.message
            );
            update();
        },
    });
}

function subscribe() {
    read(
        "astronomy",
        "sun",
        ["next_sunrise", "next_sunset", "hemisphere"],
        onSun
    );
    read(
        "astronomy",
        "moon",
        ["next_moonrise", "next_moonset", "phase"],
        onMoon
    );
    read(
        "astrology",
        "location",
        [
            "ascendant",
            "upcoming_ascendants",
            "upcoming_ascendant_changes",
            "day_ruler",
            "hour_ruler",
            "hour_start",
            "hour_end",
        ],
        onSigns
    );
}

module.exports = { subscribe: subscribe, setWeather: setWeather };
