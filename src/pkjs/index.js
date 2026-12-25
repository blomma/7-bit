var settings = require('./settings');
var weather = require('./weather');

settings.listen();
Pebble.addEventListener('ready', weather.subscribe);
