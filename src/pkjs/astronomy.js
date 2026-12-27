// Reads when the sun and the moon rise and set, and the phase of the moon, and
// passes them on to the watch. They come from a plugin that serves
// "astronomy/sun" and "astronomy/moon", such as Almanac. Without one, the
// weather plugin still has the sunrise and sunset of today, and the watch works
// out the phase itself.

var sender = require("./sender").create("sun and moon");

// The same as SECONDS_PER_LUNATION in src/astronomy.c.
var SECONDS_PER_LUNATION = 2551443;

// If the plugin stops answering, what it said last is good for this long.
var MAX_AGE_MS = 6 * 60 * 60 * 1000;

// The times in a message, as in messageKeys in package.json.
var TIMES = ["SUNRISE", "SUNSET", "MOONRISE", "MOONSET"];

// The last answers about the sun and the moon, and when they came.
var sun = null;
var moon = null;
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

// The properties of the sun or the moon where the weather is, or null if they
// are not known. The plugins use the ids of the locations in the Pebble app. If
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
// src/astronomy.c reads it.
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

// What the watch would show of a message: the times to the minute, which way up
// the moon is, and whether there is one.
function toShown(message) {
    var times = TIMES.map(function (name) {
        return Math.round((message[name] || 0) / 60);
    });
    return times.concat(message.SOUTHERN, "NEW_MOON" in message).join();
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
    read("sun", ["next_sunrise", "next_sunset", "hemisphere"], onSun);
    read("moon", ["next_moonrise", "next_moonset", "phase"], onMoon);
}

module.exports = { subscribe: subscribe, setWeather: setWeather };
