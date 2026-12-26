// Reads when the sun rises and sets, and the phase of the moon, and passes them
// on to the watch. They come from a plugin that serves "astronomy/sun" and
// "astronomy/moon", such as Almanac. Without one, the weather plugin still has
// the sunrise and sunset of today, and the watch works out the moon itself.

var sender = require("./sender").create("sun and moon");

// The same as SECONDS_PER_LUNATION in src/astronomy.c.
var SECONDS_PER_LUNATION = 2551443;

// If the plugin stops answering, what it said last is good for this long.
var MAX_AGE_MS = 6 * 60 * 60 * 1000;

var SUN_TIMES = ["sunrise", "sunset", "next_sunrise", "next_sunset"];

// The last answer about the sun, and when it came.
var sun = null;
// When the moon was new, or 0 if no plugin has told its phase.
var newMoon = 0;
// The place that the weather is for: its id, and its sunrise and sunset. It is
// null without any weather.
var weather = null;
// What the watch would show of the last message that was sent.
var shown = null;

// Whole seconds since 1970. It is 0 if the property is missing: in polar night,
// for one, there is no sunrise.
function readTime(properties, name) {
    var property = properties[name];
    var value = property && property.timestamp && property.timestamp.value;
    return typeof value === "number" ? Math.round(value) : 0;
}

// The sun where the weather is, or null if it is not known. Both plugins use
// the ids of the locations in the Pebble app. If the ids do not match, it is
// the first location, as for the weather.
function findSun() {
    if (!sun || Date.now() - sun.received > MAX_AGE_MS) {
        return null;
    }
    var here =
        sun.instances.filter(function (instance) {
            return weather && instance.instanceId === weather.id;
        })[0] || sun.instances[0];
    // A place that the plugin could not find has nothing but a name.
    return here && readTime(here.properties, "next_sunrise")
        ? here.properties
        : null;
}

// The message for the watch, or null if nothing is known yet. What is not known
// is left out, so that the watch keeps what it has. astronomy_receive() in
// src/astronomy.c reads it.
function toMessage() {
    var message = {};
    var here = findSun();
    if (here) {
        // A 0 here means that it does not happen today.
        message.SUNRISE = readTime(here, "sunrise");
        message.SUNSET = readTime(here, "sunset");
        message.NEXT_SUNRISE = readTime(here, "next_sunrise");
        message.NEXT_SUNSET = readTime(here, "next_sunset");
    } else if (weather && weather.sunrise && weather.sunset) {
        message.SUNRISE = weather.sunrise;
        message.SUNSET = weather.sunset;
        message.NEXT_SUNRISE = 0;
        message.NEXT_SUNSET = 0;
    }
    var hemisphere = here && here.hemisphere && here.hemisphere.shortText;
    if (hemisphere) {
        message.SOUTHERN = hemisphere.text === "S" ? 1 : 0;
    }
    if (newMoon) {
        message.NEW_MOON = newMoon;
    }
    return Object.keys(message).length ? message : null;
}

// What the watch would show of a message: the times to the minute, which way up
// the moon is, and whether there is one.
function toShown(message) {
    var times = SUN_TIMES.map(function (name) {
        return Math.round((message[name.toUpperCase()] || 0) / 60);
    });
    return times.concat(message.SOUTHERN, "NEW_MOON" in message).join();
}

// The plugin answers every few minutes, mostly with the same. To save the
// batteries the watch only hears at once about a change that it would show.
function update() {
    var message = toMessage();
    var next = message && toShown(message);
    if (next === shown) {
        sender.replace(message);
    } else {
        shown = next;
        sender.send(message);
    }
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
    // The phase is the same everywhere: 0 is new, 0.5 is full, and so on to 1.
    var here = answer.instances.filter(function (instance) {
        return (
            instance.properties.phase && instance.properties.phase.numericValue
        );
    })[0];
    if (!here) {
        return;
    }
    // The watch has to know the phase at any time, not only now. So it gets the
    // moment from which a moon that always takes equally long would have come to
    // this phase, which is close to when it was new.
    var phase = here.properties.phase.numericValue.value;
    newMoon = Math.round(Date.now() / 1000 - phase * SECONDS_PER_LUNATION);
    update();
}

function read(item, properties, onData) {
    Pebble.subscribeToSource({
        category: "astronomy",
        item: item,
        properties: properties,
        onData: onData,
        onError: function (error) {
            // The subscription goes on, and an answer may come later.
            console.log("No " + item + ": " + error.code + " " + error.message);
            update();
        },
    });
}

function subscribe() {
    // An older Pebble app has no plugins. src/pkjs/weather.js logs that.
    if (typeof Pebble.subscribeToSource !== "function") {
        return;
    }
    read("sun", SUN_TIMES.concat("hemisphere"), onSun);
    read("moon", ["phase"], onMoon);
}

module.exports = { subscribe: subscribe, setWeather: setWeather };
