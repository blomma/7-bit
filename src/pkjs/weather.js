// Reads the weather from the weather plugin that the user has chosen in the
// Pebble app, and passes it on to the watch.

// From start to end: subscribe() asks for the weather, toMessage() turns what
// comes in into a message, and src/pkjs/sender.js sends it, again and again.

var astronomy = require("./astronomy");
var sender = require("./sender").create("weather");

// The values match the Condition enum in src/weather.h.
var CONDITIONS = {
    unknown: 0,
    sun: 1,
    partly_cloudy: 2,
    cloudy: 3,
    light_rain: 4,
    heavy_rain: 5,
    light_snow: 6,
    heavy_snow: 7,
    rain_and_snow: 8,
};

// The value matches DEGREES_UNKNOWN in src/weather.h.
var DEGREES_UNKNOWN = 0x7fff;

// What to ask the plugin for. The sunrise and sunset are for
// src/pkjs/astronomy.js.
var PROPERTIES = [
    "temperature",
    "feels_like",
    "condition_code",
    "sunrise",
    "sunset",
];

// Any property, and any shape of it, can be missing.
function read(properties, name, shape, field) {
    var property = properties[name];
    return property && property[shape] ? property[shape][field] : undefined;
}

// The temperature in whole degrees.
function toDegrees(properties, name) {
    var value = read(properties, name, "numericValue", "value");
    return typeof value === "number" ? Math.round(value) : DEGREES_UNKNOWN;
}

// The message for the watch. weather_receive() in src/weather.c reads it.
function toMessage(properties) {
    var code =
        read(properties, "condition_code", "longText", "text") ||
        read(properties, "condition_code", "shortText", "text");
    return {
        CONDITION: CONDITIONS[code] || CONDITIONS.unknown,
        TEMPERATURE: toDegrees(properties, "temperature"),
        FEELS_LIKE: toDegrees(properties, "feels_like"),
    };
}

function subscribe() {
    Pebble.subscribeToSource({
        category: "weather",
        item: "location",
        properties: PROPERTIES,
        onData: function (update) {
            // The first is the one that the user has put first in the Pebble app.
            var here = update.instances[0];
            sender.send(here ? toMessage(here.properties) : null);
            astronomy.setWeather(here || null);
        },
        onError: function (error) {
            // The subscription goes on. Until it works again the watch keeps what it
            // has, for as long as that is recent enough.
            console.log("No weather: " + error.code + " " + error.message);
            sender.send(null);
            astronomy.setWeather(null);
        },
    });
}

module.exports = { subscribe: subscribe };
