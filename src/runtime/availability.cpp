// Tell consumers whether the charger is reachable.
//
// Two different questions, two different cadences:
//
//   * MQTT availability — "is the thing I care about reachable" — must not flap.
//     A link that drops and reconnects within a second is not an outage, so
//     coming back is reported immediately (a recovery is good news and cheap)
//     while going away waits 60 s, which is the grace window a reconnect has to
//     beat.
//   * WebSocket health — "is the link healthy right now" — is a 5 s sample for a
//     human looking at a dashboard, and only while somebody is looking.
//
// The reconnect/disconnect edges also feed the loop-gap exclusion window: a
// synchronous broker reconnect blocks the main task, and that block must not be
// counted as a wedge.

#include <Arduino.h>

#include "runtime/runtime.h"

#include "diag/diag.h"
#include "link/ble.h"
#include "net/mqtt.h"
#include "ui/ws.h"

namespace runtime {
namespace {

bool wasConnected = false;
uint32_t disconnectedAtMs = 0;

uint32_t lastAvailabilityMs = 0;
uint32_t lastHealthPushMs = 0;

constexpr uint32_t kAvailabilityPeriodMs = 30000;
constexpr uint32_t kHealthPushPeriodMs = 5000;
constexpr uint32_t kOfflineGraceMs = 60000;

}  // namespace

void track_availability() {
    const bool connected = evseLink.isConnected();

    if (connected && !wasConnected) {
        disconnectedAtMs = 0;
        mqttBridge.publishAvailability(true);
        diag::reportReconnect(diag::Kind::BLE);
    } else if (!connected && wasConnected) {
        disconnectedAtMs = millis();
        diag::reportDisconnect(diag::Kind::BLE);
    }
    wasConnected = connected;

    const uint32_t now = millis();
    if (mqttBridge.isConnected() && now - lastAvailabilityMs >= kAvailabilityPeriodMs) {
        lastAvailabilityMs = now;
        const bool available = connected
            || (disconnectedAtMs > 0 && now - disconnectedAtMs < kOfflineGraceMs);
        mqttBridge.publishAvailability(available);
    }

    if (now - lastHealthPushMs >= kHealthPushPeriodMs && wbws::clientCount() > 0) {
        lastHealthPushMs = now;
        wbws::broadcastBleHealth(evseLink.stateStr(), evseLink.rssi(),
                                 evseLink.lastActivityAge() / 1000);
    }
}

}  // namespace runtime
