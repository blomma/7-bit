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

var SECONDS_PER_DAY = 24 * 60 * 60;

// The watch shows two days. The third is for after midnight, until the phone
// sends the weather again.
var FORECAST_DAYS = 3;

// The values match DEGREES_UNKNOWN and RAIN_UNKNOWN in src/weather.h.
var DEGREES_UNKNOWN = 0x7fff;
var RAIN_UNKNOWN = 0xff;

// What to ask the plugin for. The sunrise and sunset are for
// src/pkjs/astronomy.js.
var PROPERTIES = [
    "temperature",
    "feels_like",
    "condition_code",
    "sunrise",
    "sunset",
    "daily_high",
    "daily_low",
    "daily_condition_code",
    "daily_precipitation",
];

// Any property, and any shape of it, can be missing.
function read(properties, name, shape, field) {
    var property = properties[name];
    return property && property[shape] ? property[shape][field] : undefined;
}

// The value as a whole number, or "unknown" if there is no value.
function round(value, unknown) {
    return typeof value === "number" ? Math.round(value) : unknown;
}

// The values of a series, one for each day from the one that starts at start.
// A value that is missing is undefined or null.
function readDays(properties, name, shape, start) {
    var series = properties[name] && properties[name].series;
    if (!series || !series[shape] || typeof series.start !== "number") {
        return [];
    }
    // A day in which the clocks change is an hour shorter or longer.
    var skipped = Math.round((start - series.start) / SECONDS_PER_DAY);
    return skipped >= 0 ? series[shape].values.slice(skipped) : [];
}

// The start of today where the weather is, by the first series that has it.
function findToday(properties) {
    var now = Date.now() / 1000;
    for (var i = 0; i < PROPERTIES.length; i++) {
        var property = properties[PROPERTIES[i]];
        var start = property && property.series && property.series.start;
        if (typeof start === "number" && start <= now) {
            var days = Math.floor((now - start) / SECONDS_PER_DAY);
            return start + days * SECONDS_PER_DAY;
        }
    }
    return null;
}

// The bytes that src/weather.c describes, or none if there is no forecast.
function toForecast(properties, today) {
    var highs = readDays(properties, "daily_high", "numericValue", today);
    var lows = readDays(properties, "daily_low", "numericValue", today);
    var codes = readDays(properties, "daily_condition_code", "longText", today);
    var rain = readDays(
        properties,
        "daily_precipitation",
        "numericValue",
        today
    );
    var count = Math.min(FORECAST_DAYS, Math.max(highs.length, lows.length));

    var bytes = [];
    // A byte is too small for degrees below zero and "unknown", so they take two,
    // the low one first.
    function pushDegrees(value) {
        var degrees = round(value, DEGREES_UNKNOWN);
        bytes.push(degrees & 0xff, (degrees >> 8) & 0xff);
    }
    for (var i = 0; i < count; i++) {
        pushDegrees(highs[i]);
        pushDegrees(lows[i]);
        bytes.push(CONDITIONS[codes[i]] || CONDITIONS.unknown);
        bytes.push(round(rain[i], RAIN_UNKNOWN));
    }
    return bytes;
}

// The message for the watch. weather_receive() in src/weather.c reads it.
function toMessage(properties) {
    var code =
        read(properties, "condition_code", "longText", "text") ||
        read(properties, "condition_code", "shortText", "text");
    var degrees = read(properties, "temperature", "numericValue", "value");
    var feelsLike = read(properties, "feels_like", "numericValue", "value");
    var message = {
        CONDITION: CONDITIONS[code] || CONDITIONS.unknown,
        TEMPERATURE: String(round(degrees, "")),
        FEELS_LIKE: String(round(feelsLike, "")),
    };
    var today = findToday(properties);
    var forecast = today === null ? [] : toForecast(properties, today);
    if (forecast.length) {
        message.FORECAST_START = today;
        message.FORECAST = forecast;
    }
    return message;
}

function subscribe() {
    // An older Pebble app has no plugins.
    if (typeof Pebble.subscribeToSource !== "function") {
        console.log("This Pebble app has no plugins, so there is no weather");
        return;
    }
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
