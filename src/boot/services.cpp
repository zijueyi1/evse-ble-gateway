// Start the network-facing services, in an order that matters only where noted.
//
// The HTTP server goes first: it is what a user reaches for when something else
// is wrong, so it should be listening even if the broker never answers.
// The telnet log sink starts last of the four, because it is the least important
// and because its own startup lines are worth logging.

#include <Arduino.h>

#include "boot/boot.h"

#include "diag/log.h"
#include "net/mqtt.h"
#include "ui/web.h"
#include "ui/web_async.h"
#include "ui/ws.h"

namespace boot {

void start_services() {
    webServer.beginSTA();
    mqttBridge.begin();
    wbws::begin();
    // Async server alongside the sync one (port 8081 when enabled). It compiles
    // to a no-op when WB_ASYNC_WEB is 0, which is how a route can be migrated
    // and verified one batch at a time against the live UI.
    web_async::begin();
    Log.begin();
}

}  // namespace boot
