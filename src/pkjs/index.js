// The start of the code that runs on the phone, in the Pebble app. It talks to
// the watch by sending messages, which src/main.c receives in
// prv_inbox_received(). The keys of those messages are in package.json.

var astronomy = require("./astronomy");
var settings = require("./settings");
var weather = require("./weather");

settings.listen();
// "ready" comes once, when messages can be sent.
Pebble.addEventListener("ready", weather.subscribe);
Pebble.addEventListener("ready", astronomy.subscribe);
