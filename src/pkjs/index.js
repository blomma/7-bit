var Clay = require('@rebble/clay');
var clayConfig = require('./config');
var weather = require('./weather');

// Clay opens the settings page and sends the saved values to the watch.
new Clay(clayConfig);

Pebble.addEventListener('ready', weather.subscribe);
