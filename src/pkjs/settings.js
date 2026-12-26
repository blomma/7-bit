// Backs the settings page, src/pkjs/config.html, which the Pebble app opens
// from the configPage in package.json. While it is open it asks for the settings
// and sends each change. The watch keeps the settings. A copy is kept here
// so that the page can show them, and take changes, while the watch is out of
// reach.

// Pebble.sendAppMessage(message, onSuccess, onFailure) sends to the watch. It
// returns at once, and calls one of the two functions later.

var STORAGE_KEY = "settings";

// In the order of the Style enum in src/main.c. tools/config_previews.py
// checks that, and writes the pictures of them into the page.
var STYLES = [
    {
        name: "Mosaic",
        hint: "Outlines of brackets and slashes, filled with dense symbols",
    },
    { name: "Extruded", hint: "Block digits with a lit top edge and a shadow" },
    {
        name: "Packed",
        hint: "Square digits filled with characters of every size",
    },
    {
        name: "Stacked",
        hint: "Square digits of dense symbols that overlap, each with a thin outline",
    },
];

// How long the page waits for the watch before it gets the copy instead.
var WATCH_TIMEOUT_MS = 900;
var RETRY_MS = 10 * 1000;

// Pages that wait for the watch to tell its settings.
var waiting = [];
var waitTimer = null;
var retryTimer = null;
// Counts the styles that were sent, to tell which one was the last.
var pushes = 0;

function isStyle(value) {
    return typeof value === "number" && STYLES[value] !== undefined;
}

// The style is null until the watch has told which one it has. It is pending
// from when it is saved until the watch has it.
function load() {
    var saved = null;
    try {
        saved = JSON.parse(localStorage.getItem(STORAGE_KEY));
    } catch (error) {
        console.log("Could not read the settings: " + error);
    }
    var known = !!saved && isStyle(saved.style);
    return {
        style: known ? saved.style : null,
        pending: known && !!saved.pending,
    };
}

function store(settings) {
    localStorage.setItem(STORAGE_KEY, JSON.stringify(settings));
}

// What the page shows. It is live if it is what the watch has now.
function toPage(live) {
    var settings = load();
    return {
        live: live,
        pending: settings.pending,
        style: settings.style,
        styles: STYLES,
    };
}

function answerWaiting(live) {
    clearTimeout(waitTimer);
    var responds = waiting;
    waiting = [];
    responds.forEach(function (respond) {
        respond(toPage(live));
    });
}

// Tells the pages that wait, or else one that is already open.
function tellPage() {
    if (waiting.length) {
        answerWaiting(true);
    } else if (typeof Pebble.sendConfigMessage === "function") {
        Pebble.sendConfigMessage({ type: "state", state: toPage(true) });
    }
}

// Sends the saved style until the watch has it. onDone tells whether it took it
// this time.
function push(onDone) {
    clearTimeout(retryTimer);
    var style = load().style;
    var number = ++pushes;
    Pebble.sendAppMessage(
        { STYLE: style },
        function () {
            // Another one may have been sent in the meantime, even of the same style.
            if (number === pushes) {
                store({ style: style, pending: false });
            }
            onDone(true);
        },
        function () {
            console.log("Could not send the style, trying again");
            clearTimeout(retryTimer);
            retryTimer = setTimeout(sync, RETRY_MS);
            onDone(false);
        }
    );
}

// Brings the watch and the copy in step: a style that the watch does not have
// yet goes to the watch, otherwise the watch is asked for the one it has.
function sync() {
    if (load().pending) {
        push(function (sent) {
            if (sent) {
                tellPage();
            } else {
                answerWaiting(false);
            }
        });
        return;
    }
    Pebble.sendAppMessage({ SYNC_REQUEST: 1 }, null, function () {
        answerWaiting(false);
    });
}

// The page was opened. respond() is how to give it an answer.
function onLoad(respond) {
    waiting.push(respond);
    if (waiting.length === 1) {
        waitTimer = setTimeout(answerWaiting, WATCH_TIMEOUT_MS, false);
        sync();
    }
}

// A style was chosen on the page.
function onSave(message, respond) {
    if (!isStyle(message.style)) {
        respond({ error: "unknown style: " + message.style });
        return;
    }
    store({ style: message.style, pending: true });
    push(function (sent) {
        respond({ synced: sent });
    });
}

function onConfigMessage(event) {
    var message = event.data || {};
    if (message.type === "load") {
        onLoad(event.respond);
    } else if (message.type === "save") {
        onSave(message, event.respond);
    } else {
        event.respond({ error: "unknown message type: " + message.type });
    }
}

// The answer of the watch to a SYNC_REQUEST.
function onAppMessage(event) {
    var style = event.payload.STYLE;
    // A saved style that is still on its way to the watch goes first.
    if (!isStyle(style) || load().pending) {
        return;
    }
    store({ style: style, pending: false });
    tellPage();
}

// Only a Pebble app that is too old for bundled settings pages asks for one.
function onShowConfiguration() {
    var html =
        '<!DOCTYPE html><html><head><meta charset="utf-8">' +
        '<meta name="viewport" content="width=device-width,initial-scale=1">' +
        "<title>7-bit</title></head>" +
        '<body style="font-family:sans-serif;background:#222;color:#f2f2f2;' +
        'padding:16px"><h1>7-bit</h1><p>These settings need a newer version of ' +
        "the Pebble app. Update it, then open them again.</p></body></html>";
    Pebble.openURL("data:text/html;charset=utf-8," + encodeURIComponent(html));
}

function listen() {
    Pebble.addEventListener("ready", sync);
    Pebble.addEventListener("appmessage", onAppMessage);
    Pebble.addEventListener("configmessage", onConfigMessage);
    Pebble.addEventListener("showConfiguration", onShowConfiguration);
}

module.exports = { listen: listen };
