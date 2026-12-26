// Sends a message to the watch, and keeps doing so.

// The watch drops what is too old, so a message is sent again to say that it
// still holds.
var RESEND_MS = 30 * 60 * 1000;
var RETRY_MS = 10 * 1000;

// Changes often come a few at a time. Waiting a moment makes them one message.
var SETTLE_MS = 200;

// Makes a sender for one kind of message. The name is only for the log.
function create(name) {
    var latest = null;
    // The summary of the last message that was sent at once.
    var shown = null;
    var timer = null;

    // Calls send() after a delay, instead of any earlier plan to do so.
    function schedule(delay) {
        clearTimeout(timer);
        timer = setTimeout(send, delay);
    }

    function send() {
        if (!latest) {
            return;
        }
        schedule(RESEND_MS);
        Pebble.sendAppMessage(latest, null, function () {
            console.log("Could not send the " + name + ", trying again");
            schedule(RETRY_MS);
        });
    }

    return {
        // Sends this message from now on, or nothing if it is null. A plugin may
        // give the same answer again and again. To save the batteries, a message
        // with the same summary as the last one waits until it is time to send
        // again. The summary is a text of what the watch would show of the
        // message. Without one, any difference in the message counts.
        send: function (message, summary) {
            var next = summary || JSON.stringify(message);
            latest = message;
            if (next !== shown) {
                shown = next;
                schedule(SETTLE_MS);
            }
        },
    };
}

module.exports = { create: create };
